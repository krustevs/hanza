#include "memory_map.h"
#ifdef HANZA_APPLE_SMOKE
#include "apple.h"
#endif

bool translate_map(const struct efi_memory_map *map, struct memory_range *ranges,
                   size_t capacity, const struct framebuffer *display, size_t *blocks)
{
    uint64_t fb = (uintptr_t)display->pixels;
    if (!map->data || !ranges || map->version != 1 || !map->size ||
        map->stride < sizeof(struct descriptor) || map->stride % 8 ||
        map->size % map->stride || map->size / map->stride > capacity ||
        map->size > UINTPTR_MAX - (uintptr_t)map->data || display->bytes > UINT64_MAX - fb)
        return false;

    size_t usable = 0;
    for (size_t i = 0; i < map->size / map->stride; i++) {
        struct descriptor d;
        __builtin_memcpy(&d, (const uint8_t *)map->data + i * map->stride, sizeof(d));
        if (!d.pages || d.physical % EFI_PAGE_SIZE || d.virtual_address % EFI_PAGE_SIZE ||
            d.pages > (UINT64_MAX - d.physical) / EFI_PAGE_SIZE ||
            d.pages > (UINT64_MAX - d.virtual_address) / EFI_PAGE_SIZE)
            return false;
        uint64_t end = d.physical + d.pages * EFI_PAGE_SIZE;

        // Firmware order is unspecified. Reject ambiguous ownership, even
        // for duplicates or overlaps between two supposedly free regions.
        size_t pos = i;
        while (pos && ranges[pos - 1].start > d.physical) {
            if (end > ranges[pos - 1].start)
                return false;
            ranges[pos] = ranges[pos - 1];
            pos--;
        }
        if (pos && ranges[pos - 1].end > d.physical)
            return false;

        enum memory_kind kind = MEMORY_RESERVED;
        bool video = display->bytes && d.physical < fb + display->bytes && fb < end;
        if (d.type == EfiLoaderCode || d.type == EfiLoaderData)
            kind = MEMORY_BOOT;
        else if (d.type == EfiConventionalMemory && !video &&
                 !(d.attributes & (EFI_MEMORY_RUNTIME | EFI_MEMORY_NV | EFI_MEMORY_SP))) {
            kind = MEMORY_USABLE;
            usable += (end - d.physical) / PMM_BLOCK_SIZE;
        }
        ranges[pos] = (struct memory_range){d.physical, end, kind};
    }
    *blocks = usable;
    return true;
}

// These addresses come from AllocatePages/AllocatePool in the inherited
// identity mapping. Require complete loader coverage across adjacent entries.
bool boot_owns(const struct memory_range *ranges, size_t count, uint64_t start, size_t bytes)
{
    if (!bytes || bytes > UINT64_MAX - start)
        return false;
    uint64_t end = start + bytes;
    for (size_t i = 0; i < count; i++) {
        if (ranges[i].end <= start)
            continue;
        if (ranges[i].start > start || ranges[i].kind != MEMORY_BOOT)
            return false;
        if (ranges[i].end >= end)
            return true;
        start = ranges[i].end;
    }
    return false;
}

#ifdef HANZA_APPLE_SMOKE
// Only after translate_map has checked descriptor bounds, sizes and disjointness
// and boot_owns has proved complete loader coverage. No PMM use on this path.
bool smoke_map(const struct efi_memory_map *map, const struct boot_info *info)
{
    uintptr_t fb = (uintptr_t)info->display.pixels;
    size_t covered = 0;
    for (size_t i = 0; i < map->size; i += map->stride) {
        struct descriptor d;
        __builtin_memcpy(&d, (const uint8_t *)map->data + i, sizeof(d));
        uint64_t end = d.physical + d.pages * EFI_PAGE_SIZE;
        uint64_t unsafe = EFI_MEMORY_RUNTIME | EFI_MEMORY_NV | EFI_MEMORY_SP | EFI_MEMORY_RP;
        if (d.physical < info->image_base + info->image_bytes && info->image_base < end &&
            (d.type != EfiLoaderCode || (d.attributes & (unsafe | EFI_MEMORY_XP))))
            return false;
        if (d.physical < (uintptr_t)info + EFI_PAGE_SIZE + info->stack_bytes &&
            (uintptr_t)info < end &&
            (d.type != EfiLoaderData || (d.attributes & (unsafe | EFI_MEMORY_RO | EFI_MEMORY_WP))))
            return false;
        uint64_t first = d.physical > fb ? d.physical : fb;
        uint64_t last = end < fb + info->display.bytes ? end : fb + info->display.bytes;
        if (first < last) {
            if (d.type != EfiReservedMemoryType || (d.attributes & (unsafe | EFI_MEMORY_RO | EFI_MEMORY_WP)))
                return false;
            covered += last - first;
        }
    }
    return covered && covered == info->display.bytes;
}

// A validated, disjoint map is a prerequisite. Never follow a table pointer
// into a hole, reserved memory, device space, free pages or read-protected RAM.
bool smoke_ram(const struct efi_memory_map *map, uintptr_t start, size_t bytes, bool protocol)
{
    if (!start || !bytes || bytes > UINTPTR_MAX - start)
        return false;
    for (size_t i = 0; i < map->size; i += map->stride) {
        struct descriptor d;
        __builtin_memcpy(&d, (const uint8_t *)map->data + i, sizeof(d));
        if (d.physical <= start && start + bytes <= d.physical + d.pages * EFI_PAGE_SIZE)
            return ((protocol && d.type == EfiBootServicesCode) ||
                    d.type == EfiBootServicesData || d.type == EfiLoaderData ||
                    d.type == EfiACPIReclaimMemory || d.type == EfiRuntimeServicesData) &&
                   !(d.attributes & (EFI_MEMORY_NV | EFI_MEMORY_SP | EFI_MEMORY_RP));
    }
    return false;
}
#endif
