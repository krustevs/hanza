#ifndef HANZA_FDT_H
#define HANZA_FDT_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define FDT_HEADER 40u
#define FDT_LIMIT (2u * 1024 * 1024)
#define FDT_RANGES 64

enum fdt_status { FDT_ABSENT, FDT_UNREADABLE, FDT_INVALID, FDT_UNSUPPORTED, FDT_OK };
enum region_kind { RAM, MEMRESERVE, RESERVED, SCANOUT };
enum pixel_layout { UNKNOWN_PIXEL, BGRX, RGBX, RGB10 };

struct region {
    enum region_kind kind;
    uint64_t base, bytes;
};

struct tree {
    struct region ranges[FDT_RANGES];
    size_t count;
    uint32_t width, height, stride; // Bytes per row in simple-framebuffer.
    enum pixel_layout layout;
    bool virt, ambiguous;
};

// Call only on readable spans. Never interpret an address in a node as a pointer.
uint32_t fdt_size(const uint8_t *header);
enum fdt_status parse_fdt(const uint8_t *data, size_t available, struct tree *tree);

#endif
