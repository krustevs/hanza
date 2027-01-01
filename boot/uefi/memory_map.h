#ifndef HANZA_EFI_MEMORY_MAP_H
#define HANZA_EFI_MEMORY_MAP_H

#include <stdbool.h>
#include "boot.h"

#define EFI_PAGE_SIZE 4096u
enum { EfiReservedMemoryType = 0, EfiLoaderCode = 1, EfiLoaderData = 2, EfiConventionalMemory = 7 };

struct efi_memory_map {
    const void *data;
    size_t size, stride;
    uint32_t version;
};

bool translate_map(const struct efi_memory_map *map, struct memory_range *ranges,
                   size_t capacity, const struct framebuffer *display, size_t *blocks);
bool boot_owns(const struct memory_range *ranges, size_t count, uint64_t start, size_t bytes);

#endif
