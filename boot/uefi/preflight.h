#ifndef HANZA_PREFLIGHT_H
#define HANZA_PREFLIGHT_H

#include "apple.h"
#include "loader.h"

enum check { SKIPPED, FAILED, PASSED };

struct audit {
    struct cpu_state cpu;
    struct framebuffer fb;
    uint32_t masks[4];
    struct tree tree;
    enum fdt_status fdt;
    const uint8_t *dtb;
    const char *dt_stage, *dt_access, *mode_reason, *mapping_reason;
    struct coverage coverage;
    enum check mode, layout, reserved, loader, mappings;
    bool map_ok, gop_read, header_read;
};

EFI_STATUS apple_prepare(EFI_HANDLE image, EFI_SYSTEM_TABLE *system, struct loader_state *p, bool diagnostic);
bool apple_final(const struct loader_state *p, const struct efi_memory_map *map);
EFI_STATUS apple_report(const struct loader_state *p, const struct audit *a,
                        const struct efi_memory_map *map, bool diagnostic, bool pass);

#endif
