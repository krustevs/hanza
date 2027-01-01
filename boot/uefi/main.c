#include "loader.h"

#define STACK_PAGES 4
#define DATA_PAGES (1 + STACK_PAGES)
_Static_assert(sizeof(struct boot_info) <= EFI_PAGE_SIZE, "Boot info needs its own page");

// Console and file services must already be finished before the first exit attempt.
static EFI_STATUS exit_boot_services(EFI_BOOT_SERVICES *boot, EFI_HANDLE image,
                                     struct boot_info *info)
{
    void *map = NULL;
    size_t capacity = 0, key;
    int attempted = 0;
    EFI_STATUS status;
    for (;;) {
        info->map_size = capacity;
        status = boot->GetMemoryMap(&info->map_size, map, &key, &info->descriptor_size,
                                    &info->descriptor_version);
        if (status == EFI_BUFFER_TOO_SMALL) {
            // The allocation itself can split descriptors. Grow again if needed.
            if (info->map_size > SIZE_MAX - EFI_PAGE_SIZE) {
                status = EFI_OUT_OF_RESOURCES;
                break;
            }
            capacity = info->map_size + EFI_PAGE_SIZE;
            if (map)
                boot->FreePool(map);
            map = NULL;
            status = boot->AllocatePool(EfiLoaderData, capacity, &map);
            if (status)
                break;
            info->memory_map = map;
            continue;
        }
        if (status)
            break;

        attempted = 1;
        status = boot->ExitBootServices(image, key);
        if (!status)
            return 0;
        if (status != EFI_INVALID_PARAMETER)
            break;
        // Stale key. Only memory services and another exit attempt are safe now.
    }

    if (attempted) {
        // Firmware may already be partially shut down. Never return to it.
        for (;;)
            __asm__ volatile("");
    }
    if (map)
        boot->FreePool(map);
    return status;
}

EFI_STATUS efi_main(EFI_HANDLE image, EFI_SYSTEM_TABLE *system_table)
{
    EFI_BOOT_SERVICES *boot = system_table->BootServices;
    EFI_SIMPLE_TEXT_OUTPUT_PROTOCOL *console = system_table->ConOut;
    EFI_STATUS status = boot->SetWatchdogTimer(0, 0, 0, NULL);
    if (status)
        return status;
    console->ClearScreen(console);
    console->OutputString(console, u"Hanza load.efi (" HANZA_ARCH u")\r\n");

    struct kernel_image kernel;
    status = load_kernel(boot, image, &kernel);
    if (status) {
        console->OutputString(console, u"Cannot load hanza.kernel\r\n");
        return status;
    }

    // One page of boot data followed by a private, downward-growing stack.
    uint64_t data;
    status = boot->AllocatePages(AllocateAnyPages, EfiLoaderData, DATA_PAGES, &data);
    if (!status) {
        struct boot_info *info = (void *)data;
        console->OutputString(console, u"hanza.kernel loaded\r\n");
        status = prepare_display(system_table, &info->display);
        if (!status)
            status = exit_boot_services(boot, image, info);
        if (!status)
            enter_kernel(info, data + DATA_PAGES * EFI_PAGE_SIZE, kernel.entry,
                         kernel.base, kernel.base + kernel.pages * EFI_PAGE_SIZE);
        boot->FreePages(data, DATA_PAGES);
    }
    boot->FreePages(kernel.base, kernel.pages);
    console->OutputString(console, u"Cannot prepare kernel handoff\r\n");
    return status;
}
