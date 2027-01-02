#ifndef HANZA_HVMM_H
#define HANZA_HVMM_H

#include "boot.h"
#include "pmm.h"

struct hvmm_report {
    uint64_t previous, root, active;
    uintptr_t va, alias, stacks;
    uint64_t first, second, observed, remapped;
};

const struct framebuffer *hvmm_display(uintptr_t root);
bool hvmm_start(const struct boot_info *info, struct pmm *p, struct hvmm_report *report);

#endif
