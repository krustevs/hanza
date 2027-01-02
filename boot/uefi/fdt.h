#ifndef HANZA_FDT_H
#define HANZA_FDT_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define FDT_HEADER 40u
#define FDT_LIMIT (2u * 1024 * 1024)
#define FDT_RANGES 64

enum fdt_status { FDT_ABSENT, FDT_UNREADABLE, FDT_INVALID, FDT_UNSUPPORTED, FDT_OK, FDT_SKIPPED };
enum region_kind { RAM, MEMRESERVE, RESERVED, SCANOUT };
enum pixel_layout { UNKNOWN_PIXEL, BGRX, RGBX, RGB10 };

struct region {
    enum region_kind kind;
    uint64_t base, bytes;
};

struct fdt_header {
    uint32_t total, version, compatible, reserve, structure, bytes, names, strings;
};

struct tree {
    struct fdt_header header;
    const char *error; // Fixed code only. Offset relative to the start of the blob.
    uint32_t offset, depth;
    struct region ranges[FDT_RANGES];
    size_t count;
    uint32_t width, height, stride; // Bytes per row in simple-framebuffer.
    enum pixel_layout layout;
    bool virt, ambiguous, canonical, j615, t8122;
    unsigned frames;
    bool chosen, simple, active, single_reg, fb_list;
};

// Call only on readable spans. Never interpret an address in a node as a pointer.
enum fdt_status read_fdt_header(const uint8_t *p, size_t available, struct tree *t);
enum fdt_status parse_fdt(const uint8_t *data, size_t available, struct tree *tree);

#endif
