#include "loader.h"
#ifdef HANZA_APPLE_SMOKE
#include "apple.h"
#endif

#define DATA_PAGES (1 + STACK_PAGES + POOL_PAGES)
_Static_assert(sizeof(struct boot_info) <= EFI_PAGE_SIZE, "Boot info needs its own page");

// Console and file services must already be finished before the first exit attempt.
static EFI_STATUS exit_boot_services(EFI_BOOT_SERVICES *boot, EFI_HANDLE image,
                                     struct boot_info *info, const struct kernel_image *kernel)
{
    // One loader allocation: raw map | equal space for ranges | mutable bitmap.
    void *storage = NULL;
    size_t capacity = 0, bitmap_bytes = 0, key;
    int attempted = 0;
    EFI_STATUS status;
    for (;;) {
        struct efi_memory_map map = {.data = storage, .size = capacity};
        status = boot->GetMemoryMap(&map.size, storage, &key, &map.stride, &map.version);
        if (status == EFI_BUFFER_TOO_SMALL) {
            // Leave room for descriptors split by the allocation itself.
            if (map.size <= capacity || map.size > SIZE_MAX - EFI_PAGE_SIZE - 7) {
                status = EFI_OUT_OF_RESOURCES;
                break;
            }
            capacity = (map.size + EFI_PAGE_SIZE + 7) & ~(size_t)7;
        } else if (status) {
            break;
        } else {
            status = EFI_LOAD_ERROR;
            if (!storage || map.size > capacity)
                break;
            struct memory_range *ranges = (void *)((uint8_t *)storage + capacity);
            size_t blocks;
            if (!translate_map(&map, ranges, capacity / sizeof(*ranges), &info->display,
                               &blocks) || !blocks)
                break;
            size_t count = map.size / map.stride;
            if (!boot_owns(ranges, count, kernel->base, kernel->pages * EFI_PAGE_SIZE) ||
                !boot_owns(ranges, count, (uintptr_t)info, DATA_PAGES * EFI_PAGE_SIZE) ||
                !boot_owns(ranges, count, (uintptr_t)storage, 2 * capacity + bitmap_bytes))
                break;

            if (bitmap_size(blocks) <= bitmap_bytes) {
                info->ranges = ranges;
                info->range_count = count;
                info->bitmap = (uint8_t *)storage + 2 * capacity;
                info->bitmap_bytes = bitmap_bytes;
#ifdef HANZA_APPLE_SMOKE
                unsigned el = smoke_level();
                if (!smoke_map(&map, info) || !smoke_mappings(info, el)) {
                    status = EFI_UNSUPPORTED;
                    break;
                }
#endif
                attempted = 1;
                status = boot->ExitBootServices(image, key);
                if (!status) {
#ifdef HANZA_APPLE_SMOKE
                    smoke_vectors();
                    if (!smoke_mappings(info, el))
                        smoke_stop();
#endif
                    return 0;
                }
                if (status != EFI_INVALID_PARAMETER)
                    break;
                // Stale key. Rebuild everything from the next snapshot.
                continue;
            }
            bitmap_bytes = bitmap_size(blocks);
        }

        if (capacity > (SIZE_MAX - bitmap_bytes) / 2) {
            status = EFI_OUT_OF_RESOURCES;
            break;
        }
        if (storage)
            boot->FreePool(storage);
        size_t bytes = 2 * capacity + bitmap_bytes;
        status = boot->AllocatePool(EfiLoaderData, bytes, &storage);
        if (status) {
            storage = NULL;
            break;
        }
        if (!storage || (uintptr_t)storage % 8 || bytes > UINTPTR_MAX - (uintptr_t)storage) {
            status = EFI_LOAD_ERROR;
            break;
        }
        // Allocating invalidates the key. Always get a fresh map.
    }

    if (attempted) {
        // Firmware may already be partially shut down. Never return to it.
#ifdef HANZA_APPLE_SMOKE
        smoke_stop();
#else
        for (;;)
            __asm__ volatile("");
#endif
    }
    if (storage)
        boot->FreePool(storage);
    return status;
}

EFI_STATUS efi_main(EFI_HANDLE image, EFI_SYSTEM_TABLE *system_table)
{
    EFI_BOOT_SERVICES *boot = system_table->BootServices;
    EFI_SIMPLE_TEXT_OUTPUT_PROTOCOL *console = system_table->ConOut;
    if (!console || !console->ClearScreen || !console->OutputString)
        return EFI_LOAD_ERROR;
    EFI_STATUS status = boot->SetWatchdogTimer(0, 0, 0, NULL);
    if (status)
        return status;
    console->ClearScreen(console);
    console->OutputString(console, u"Hanza load.efi (" HANZA_ARCH u")\r\n");
#ifdef HANZA_APPLE_SMOKE
    unsigned el = smoke_level();
    if (!el) {
        console->OutputString(console, u"Unsupported ARM64 EL, MMU, caches or granule\r\n");
        return EFI_LOAD_ERROR;
    }
    status = console->OutputString(console, el == 1 ? u"Apple Silicon EFI preflight - EL1, 4 KiB\r\n" :
                                                     u"Apple Silicon EFI preflight - EL2, 4 KiB\r\n");
    if (status)
        return status;
#endif

    struct kernel_image kernel;
    status = load_kernel(boot, image, &kernel);
    if (status) {
        console->OutputString(console, u"Cannot load hanza.kernel\r\n");
        return status;
    }

    // Boot info | downward-growing stack | reserved MMU workspace.
    uint64_t data;
    status = boot->AllocatePages(AllocateAnyPages, EfiLoaderData, DATA_PAGES, &data);
    if (!status) {
        status = EFI_LOAD_ERROR;
        if (valid_pages(data, DATA_PAGES)) {
            struct boot_info *info = (void *)data;
            info->image_base = kernel.base;
            info->image_bytes = kernel.pages * EFI_PAGE_SIZE;
            info->stack_bytes = STACK_PAGES * EFI_PAGE_SIZE;
            info->table_pool = (void *)(data + (1 + STACK_PAGES) * EFI_PAGE_SIZE);
            info->pool_bytes = POOL_PAGES * EFI_PAGE_SIZE;
            console->OutputString(console, u"hanza.kernel loaded\r\n");
            status = prepare_display(system_table, &info->display);
            if (!status) {
                status = exit_boot_services(boot, image, info, &kernel);
#ifdef HANZA_APPLE_SMOKE
                if (status == EFI_UNSUPPORTED)
                    console->OutputString(console, u"Unsupported EFI memory map or ARM64 mappings\r\n");
#endif
            }
            if (!status)
                enter_kernel(info, (uintptr_t)info->table_pool, kernel.entry,
                             kernel.base, kernel.base + kernel.pages * EFI_PAGE_SIZE);
        }
        boot->FreePages(data, DATA_PAGES);
    }
    boot->FreePages(kernel.base, kernel.pages);
    console->OutputString(console, u"Cannot prepare kernel handoff\r\n");
    return status;
}
