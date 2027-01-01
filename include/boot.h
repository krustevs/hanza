#ifndef HANZA_BOOT_H
#define HANZA_BOOT_H

#include <stddef.h>
#include <stdint.h>

// Private to a matching loader/kernel build. No firmware callbacks.
struct framebuffer {
    volatile uint32_t *pixels;
    uint32_t width, height, stride;
};

struct boot_info {
    const void *memory_map;
    size_t map_size;
    size_t descriptor_size;
    uint32_t descriptor_version;
    struct framebuffer display;
};

#endif
