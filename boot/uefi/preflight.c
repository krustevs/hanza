#include "preflight.h"

#define MAP_LIMIT (256u * 1024)

// The system table and service interfaces are the EFI trust boundary.
// Validate the array, then the header, then the entire blob before parsing.
static enum fdt_status inspect_tree(const struct loader_state *p, const struct efi_memory_map *map,
                                    struct audit *a, bool diagnostic)
{
    const EFI_GUID guid = FDT_GUID;
    EFI_SYSTEM_TABLE *system = p->system;
    a->dt_stage = "system.size";
    if (system->Hdr.HeaderSize < sizeof(*system))
        return FDT_UNREADABLE;
    const EFI_CONFIGURATION_TABLE *entries = system->ConfigurationTable;
    size_t count = system->NumberOfTableEntries;
    a->dt_stage = "config.count";
    if (!count)
        return FDT_ABSENT;
    if (count > 256)
        return FDT_UNREADABLE;
    a->dt_stage = "config.array";
    a->dt_access = smoke_access(map, p->el, entries, count * sizeof(*entries), 8, false);
    if (a->dt_access)
        return FDT_UNREADABLE;
    for (size_t i = 0; i < count; i++) {
        const uint8_t *id = (const void *)&entries[i].VendorGuid;
        size_t n = 0;
        while (n < sizeof(guid) && id[n] == ((const uint8_t *)&guid)[n])
            n++;
        if (n == sizeof(guid)) {
            a->dt_stage = a->dtb ? "config.duplicate" : "config.null";
            if (a->dtb || !entries[i].VendorTable)
                return FDT_INVALID;
            a->dtb = entries[i].VendorTable;
        }
    }
    a->dt_stage = "config.missing";
    if (!a->dtb)
        return FDT_ABSENT;
    a->dt_stage = "header";
    a->dt_access = smoke_access(map, p->el, a->dtb, FDT_HEADER, 8, false);
    if (a->dt_access)
        return FDT_UNREADABLE;
    a->header_read = true;
    enum fdt_status status = read_fdt_header(a->dtb, FDT_HEADER, &a->tree);
    if (status != FDT_OK)
        return status;
    a->dt_stage = "blob";
    size_t total = a->tree.header.total;
    a->dt_access = smoke_access(map, p->el, a->dtb, total, 8, false);
    if (a->dt_access)
        return FDT_UNREADABLE;
    if (diagnostic)
        return diagnose_fdt(a->dtb, total, &a->tree);
    return parse_fdt(a->dtb, total, &a->tree);
}

static const char *inspect_gop(const struct loader_state *p, const struct efi_memory_map *map,
                               struct audit *a)
{
    if (!p->gop)
        return "absent";
    if (smoke_access(map, p->el, p->gop, sizeof(*p->gop), 8, true))
        return "protocol.access";
    const EFI_GRAPHICS_OUTPUT_PROTOCOL_MODE *mode = p->gop->Mode;
    if (smoke_access(map, p->el, mode, sizeof(*mode), 8, true))
        return "mode.access";
    const EFI_GRAPHICS_OUTPUT_MODE_INFORMATION *i = mode->Info;
    if (mode->SizeOfInfo < sizeof(*i))
        return "info.size";
    if (smoke_access(map, p->el, i, sizeof(*i), 4, true))
        return "info.access";
    a->gop_read = true;
    a->fb = (struct framebuffer){(void *)mode->FrameBufferBase, mode->FrameBufferSize,
        i->HorizontalResolution, i->VerticalResolution, i->PixelsPerScanLine, i->PixelFormat};
    __builtin_memcpy(a->masks, i->PixelInformation, sizeof(a->masks));
    if (mode->Mode >= mode->MaxMode)
        return "mode.index";
    if (i->Version)
        return "info.version";
    if (!smoke_bounds(&a->fb))
        return "bounds";
    if (!valid_framebuffer(&a->fb))
        return i->PixelFormat == 2 ? "bitmask" : i->PixelFormat == 3 ? "BltOnly" : "format";
    return NULL;
}

static bool inspect(const struct loader_state *p, struct audit *a, const struct efi_memory_map *map,
                    bool diagnostic)
{
    a->gop_read = a->header_read = false;
    a->mode = a->layout = a->reserved = a->loader = a->mappings = SKIPPED;
    a->dtb = NULL;
    a->dt_access = NULL;
    a->fdt = FDT_SKIPPED;
    a->cpu = smoke_cpu_state();
    a->dt_stage = a->mode_reason = a->mapping_reason = a->map_ok ? "CPU/EL" : "map";
    if (!a->map_ok || !a->cpu.ok || a->cpu.el != p->el)
        return false;
    a->fdt = inspect_tree(p, map, a, diagnostic);
    a->mode_reason = inspect_gop(p, map, a);
    a->mode = a->mode_reason ? FAILED : PASSED;
    // Coverage is arithmetic on a snapshot, independent of renderer support.
    if (a->gop_read && a->fb.pixels && a->fb.bytes &&
        a->fb.bytes <= UINT64_MAX - (uintptr_t)a->fb.pixels)
        a->reserved = smoke_coverage(map, &a->fb, &a->coverage) ? PASSED : FAILED;
    a->mapping_reason = "mode";
    if (a->mode != PASSED)
        return false;
    if (a->fdt == FDT_OK)
        a->layout = smoke_layout(&a->tree, &a->fb) ? PASSED : FAILED;
    struct boot_info *info = p->info;
    a->mapping_reason = "image/data";
    if (!info)
        return false;
    const struct framebuffer *previous = &info->display;
    a->mapping_reason = "GOP-changed";
    if (previous->pixels && (previous->pixels != a->fb.pixels || previous->bytes != a->fb.bytes ||
        previous->width != a->fb.width || previous->height != a->fb.height ||
        previous->stride != a->fb.stride || previous->bgr != a->fb.bgr))
        return false;
    info->display = a->fb;
    a->loader = smoke_loader_map(map, info) ? PASSED : FAILED;
    a->mapping_reason = a->loader == PASSED ? "EFI-coverage" : "loader-map";
    if (a->loader != PASSED || a->reserved != PASSED)
        return false;
    // A diagnostic-only tree never warrants a video translation probe.
    if (diagnostic && a->layout != PASSED) {
        a->mapping_reason = "virtual-profile";
        return false;
    }
    a->mapping_reason = smoke_mapping_error(info, p->el);
    a->mappings = a->mapping_reason ? FAILED : PASSED;
    return a->layout == PASSED && a->mappings == PASSED;
}

// Called only after translate_map and boot_owns on each final snapshot.
// No console, allocation or protocol calls in this interval.
bool apple_final(const struct loader_state *p, const struct efi_memory_map *map)
{
    struct audit a;
    a.map_ok = true;
    return inspect(p, &a, map, false);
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
    bool pass = inspect(p, &a, &map, diagnostic);
    EFI_STATUS status = apple_report(p, &a, &map, diagnostic, pass);
    if (map.data && boot->FreePool((void *)map.data))
        return EFI_LOAD_ERROR;
    if (status)
        return status;
    if (!pass || (!diagnostic && locate(boot) != p->gop))
        return EFI_UNSUPPORTED;
    return 0;
}
