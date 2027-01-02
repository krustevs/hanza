#include "preflight.h"

#define MAP_LIMIT (256u * 1024)

// The system table and service interfaces are the EFI trust boundary.
// Validate the array, then the header, then the entire blob before parsing.
static enum fdt_status inspect_tree(const struct loader_state *p, const struct efi_memory_map *map,
                                    struct audit *a)
{
    const EFI_GUID guid = FDT_GUID;
    EFI_SYSTEM_TABLE *system = p->system;
    if (system->Hdr.HeaderSize < sizeof(*system))
        return FDT_UNREADABLE;
    const EFI_CONFIGURATION_TABLE *entries = system->ConfigurationTable;
    size_t count = system->NumberOfTableEntries;
    if (!count)
        return FDT_ABSENT;
    if (count > 256 || (uintptr_t)entries % 8 ||
        !smoke_readable(map, p->el, entries, count * sizeof(*entries), false))
        return FDT_UNREADABLE;
    for (size_t i = 0; i < count; i++) {
        const uint8_t *id = (const void *)&entries[i].VendorGuid;
        size_t n = 0;
        while (n < sizeof(guid) && id[n] == ((const uint8_t *)&guid)[n])
            n++;
        if (n == sizeof(guid)) {
            if (a->dtb || !entries[i].VendorTable)
                return FDT_INVALID;
            a->dtb = entries[i].VendorTable;
        }
    }
    if (!a->dtb)
        return FDT_ABSENT;
    if ((uintptr_t)a->dtb % 8 || !smoke_readable(map, p->el, a->dtb, FDT_HEADER, false))
        return FDT_UNREADABLE;
    a->dtb_size = fdt_size(a->dtb);
    if (!a->dtb_size)
        return FDT_INVALID;
    if (!smoke_readable(map, p->el, a->dtb, a->dtb_size, false))
        return FDT_UNREADABLE;
    return parse_fdt(a->dtb, a->dtb_size, &a->tree);
}

static bool inspect_gop(const struct loader_state *p, const struct efi_memory_map *map, struct audit *a)
{
    if ((uintptr_t)p->gop % 8 || !smoke_readable(map, p->el, p->gop, sizeof(*p->gop), true))
        return false;
    const EFI_GRAPHICS_OUTPUT_PROTOCOL_MODE *mode = p->gop->Mode;
    if ((uintptr_t)mode % 8 || !smoke_readable(map, p->el, mode, sizeof(*mode), true))
        return false;
    const EFI_GRAPHICS_OUTPUT_MODE_INFORMATION *i = mode->Info;
    if (mode->SizeOfInfo < sizeof(*i) || (uintptr_t)i % 4 ||
        !smoke_readable(map, p->el, i, sizeof(*i), true))
        return false;
    a->gop_read = true;
    a->fb = (struct framebuffer){(void *)mode->FrameBufferBase, mode->FrameBufferSize,
        i->HorizontalResolution, i->VerticalResolution, i->PixelsPerScanLine, i->PixelFormat};
    __builtin_memcpy(a->masks, i->PixelInformation, sizeof(a->masks));
    return mode->Mode < mode->MaxMode && !i->Version && smoke_bounds(&a->fb) &&
           valid_framebuffer(&a->fb);
}

static bool inspect(const struct loader_state *p, struct audit *a, const struct efi_memory_map *map)
{
    a->gop_read = a->mode_ok = a->layout = a->ownership = a->mappings = false;
    a->dtb = NULL;
    a->dtb_size = 0;
    a->fdt = FDT_UNREADABLE;
    a->cpu = smoke_cpu_state();
    if (!a->map_ok || !a->cpu.ok || a->cpu.el != p->el)
        return false;
    a->fdt = inspect_tree(p, map, a);
    a->mode_ok = inspect_gop(p, map, a);
    if (!a->mode_ok)
        return false;
    a->layout = a->fdt == FDT_OK && smoke_layout(&a->tree, &a->fb);
    struct boot_info *info = p->info;
    if (!info)
        return false;
    const struct framebuffer *previous = &info->display;
    if (previous->pixels && (previous->pixels != a->fb.pixels || previous->bytes != a->fb.bytes ||
        previous->width != a->fb.width || previous->height != a->fb.height ||
        previous->stride != a->fb.stride || previous->bgr != a->fb.bgr))
        return false;
    info->display = a->fb;
    a->ownership = smoke_map(map, info);
    a->mappings = a->ownership && smoke_mappings(info, p->el);
    return a->layout && a->mappings;
}

// Called only after translate_map and boot_owns on each final snapshot.
// No console, allocation or protocol calls in this interval.
bool apple_final(const struct loader_state *p, const struct efi_memory_map *map)
{
    struct audit a;
    a.map_ok = true;
    return inspect(p, &a, map);
}

static EFI_STATUS snapshot(EFI_BOOT_SERVICES *boot, struct efi_memory_map *map)
{
    size_t key, capacity = 0;
    void *buf = NULL;
    for (;;) {
        map->size = capacity;
        EFI_STATUS status = boot->GetMemoryMap(&map->size, buf, &key, &map->stride, &map->version);
        if (!status && buf && map->size <= capacity) {
            map->data = buf;
            return 0;
        }
        if (buf && boot->FreePool(buf))
            return EFI_LOAD_ERROR;
        if (status != EFI_BUFFER_TOO_SMALL || map->size <= capacity ||
            map->size > MAP_LIMIT - EFI_PAGE_SIZE)
            return EFI_LOAD_ERROR;
        capacity = (map->size + EFI_PAGE_SIZE + 7) & ~(size_t)7;
        // Room for a translated range per descriptor, even at minimum stride.
        status = boot->AllocatePool(EfiLoaderData, 2 * capacity, &buf);
        if (status)
            return status;
    }
}

static bool check_map(const struct loader_state *p, const struct efi_memory_map *map)
{
    if (!map->data || (uintptr_t)map->data % 8 || map->size % 8 ||
        map->size > (UINTPTR_MAX - (uintptr_t)map->data) / 2)
        return false;
    struct memory_range *ranges = (void *)((uintptr_t)map->data + map->size);
    struct framebuffer empty = {0};
    size_t blocks;
    if (!translate_map(map, ranges, map->size / sizeof(*ranges), &empty, &blocks) || !blocks)
        return false;
    size_t count = map->size / map->stride;
    return boot_owns(ranges, count, (uintptr_t)map->data, 2 * map->size) &&
           (!p->info || (boot_owns(ranges, count, p->kernel.base, p->kernel.pages * EFI_PAGE_SIZE) &&
                         boot_owns(ranges, count, (uintptr_t)p->info, DATA_PAGES * EFI_PAGE_SIZE)));
}

static EFI_GRAPHICS_OUTPUT_PROTOCOL *locate(EFI_BOOT_SERVICES *boot)
{
    EFI_GUID graphics = GOP_GUID;
    void *interface = NULL;
    return boot->LocateProtocol(&graphics, NULL, &interface) ? NULL : interface;
}

EFI_STATUS apple_prepare(EFI_HANDLE image, EFI_SYSTEM_TABLE *system, struct loader_state *p, bool diagnostic)
{
    EFI_BOOT_SERVICES *boot = system->BootServices;
    p->system = system;
    p->info = NULL;
    p->kernel.entry = 0;
    if (!system->ConOut || !system->ConOut->OutputString || !system->ConIn ||
        !system->ConIn->Reset || !system->ConIn->ReadKeyStroke || !system->ConIn->WaitForKey ||
        !boot->SetWatchdogTimer || boot->SetWatchdogTimer(0, 0, 0, NULL))
        return EFI_UNSUPPORTED;
    p->el = smoke_level();
    // Keep gathering independent evidence after ELF or allocation failure.
    prepare_image(boot, image, p);
    p->gop = locate(boot);
    struct efi_memory_map map = {0};
    struct audit a;
    a.map_ok = !snapshot(boot, &map) && check_map(p, &map);
    bool pass = inspect(p, &a, &map);
    EFI_STATUS status = apple_report(p, &a, &map, diagnostic, pass);
    if (map.data && boot->FreePool((void *)map.data))
        return EFI_LOAD_ERROR;
    if (status)
        return status;
    if (!pass || (!diagnostic && locate(boot) != p->gop))
        return EFI_UNSUPPORTED;
    return 0;
}
