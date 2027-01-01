#include "memory_map.h"

// Version 1 prefix. GetMemoryMap may return a larger stride.
struct descriptor {
    uint32_t type, padding;
    uint64_t physical, virtual_address, pages, attributes;
};
_Static_assert(sizeof(struct descriptor) == 40, "UEFI descriptor prefix");

#define EFI_MEMORY_NV      0x8000ULL
#define EFI_MEMORY_SP      0x40000ULL
#define EFI_MEMORY_RUNTIME (1ULL << 63)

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
