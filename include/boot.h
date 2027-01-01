#ifndef HANZA_BOOT_H
#define HANZA_BOOT_H

#include "physical.h"

// Private to a matching loader/kernel build. No firmware callbacks.
struct framebuffer {
    volatile uint32_t *pixels;
    size_t bytes;
    uint32_t width, height, stride;
};

struct boot_info {
    const struct memory_range *ranges;
    size_t range_count;
    uint8_t *bitmap;
    size_t bitmap_bytes;
    struct framebuffer display;
};

#endif
