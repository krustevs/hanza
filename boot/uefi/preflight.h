#ifndef HANZA_PREFLIGHT_H
#define HANZA_PREFLIGHT_H

#include "apple.h"
#include "loader.h"

struct audit {
    struct cpu_state cpu;
    struct framebuffer fb;
    uint32_t masks[4];
    struct tree tree;
    enum fdt_status fdt;
    const uint8_t *dtb;
    uint32_t dtb_size;
    bool map_ok, gop_read, mode_ok, layout, ownership, mappings;
};

EFI_STATUS apple_prepare(EFI_HANDLE image, EFI_SYSTEM_TABLE *system, struct loader_state *p, bool diagnostic);
bool apple_final(const struct loader_state *p, const struct efi_memory_map *map);
EFI_STATUS apple_report(const struct loader_state *p, const struct audit *a,
                        const struct efi_memory_map *map, bool diagnostic, bool pass);

#endif
