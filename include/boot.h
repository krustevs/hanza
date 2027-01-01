#ifndef HANZA_BOOT_H
#define HANZA_BOOT_H

#include "physical.h"
#include <stdbool.h>

// Private to a matching loader/kernel build. No firmware callbacks.
#define STACK_PAGES 4
#define POOL_PAGES 32

struct framebuffer {
    volatile uint32_t *pixels;
    size_t bytes;
    uint32_t width, height, stride, bgr;
};

static inline bool valid_framebuffer(const struct framebuffer *fb)
{
    uintptr_t base = (uintptr_t)fb->pixels;
    return base && !(base % sizeof(uint32_t)) && fb->bytes <= UINTPTR_MAX - base &&
           fb->width >= 320 && fb->height >= 200 && fb->stride >= fb->width &&
           (uint64_t)fb->stride * fb->height <= fb->bytes / sizeof(uint32_t) && fb->bgr <= 1;
}

struct boot_info {
    // Loader allocations accessible at the same addresses during handoff.
    uint64_t image_base;
    size_t image_bytes, stack_bytes;
    void *table_pool;
    size_t pool_bytes;
    const struct memory_range *ranges;
    size_t range_count;
    uint8_t *bitmap;
    size_t bitmap_bytes;
    struct framebuffer display;
};

#endif
