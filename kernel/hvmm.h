#ifndef HANZA_HVMM_H
#define HANZA_HVMM_H

#include "boot.h"
#include "pmm.h"

struct hvmm_report {
    uint64_t previous, root, active;
    uintptr_t va, alias;
    uint64_t first, second, observed, remapped;
};

bool hvmm_start(const struct boot_info *info, struct pmm *p, struct hvmm_report *report);

#endif
