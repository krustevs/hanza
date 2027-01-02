#ifndef HANZA_EFI_MEMORY_MAP_H
#define HANZA_EFI_MEMORY_MAP_H

#include <stdbool.h>
#include "boot.h"

#define EFI_PAGE_SIZE 4096u
enum { EfiReservedMemoryType = 0, EfiLoaderCode = 1, EfiLoaderData = 2,
       EfiBootServicesCode = 3, EfiBootServicesData = 4, EfiRuntimeServicesData = 6,
       EfiConventionalMemory = 7, EfiACPIReclaimMemory = 9 };

// Version 1 prefix. GetMemoryMap may return a larger stride.
struct descriptor {
    uint32_t type, padding;
    uint64_t physical, virtual_address, pages, attributes;
};
_Static_assert(sizeof(struct descriptor) == 40, "UEFI descriptor prefix");

#define EFI_MEMORY_NV      0x8000ULL
#define EFI_MEMORY_SP      0x40000ULL
#define EFI_MEMORY_RUNTIME (1ULL << 63)
#define EFI_MEMORY_WP      0x1000ULL
#define EFI_MEMORY_RP      0x2000ULL
#define EFI_MEMORY_XP      0x4000ULL
#define EFI_MEMORY_RO      0x20000ULL

struct efi_memory_map {
    const void *data;
    size_t size, stride;
    uint32_t version;
};

bool translate_map(const struct efi_memory_map *map, struct memory_range *ranges,
                   size_t capacity, const struct framebuffer *display, size_t *blocks);
bool boot_owns(const struct memory_range *ranges, size_t count, uint64_t start, size_t bytes);

#endif
