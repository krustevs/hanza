#ifndef HANZA_PMM_H
#define HANZA_PMM_H

#include <stdbool.h>
#include "physical.h"

// Single CPU, interrupts masked. Addresses are physical numbers, not pointers.
struct pmm {
    const struct memory_range *ranges;
    size_t count;
    uint8_t *bitmap;
    size_t total, free, next;
};

bool pmm_init(struct pmm *p, const struct memory_range *ranges, size_t count,
              uint8_t *bitmap, size_t bytes);
bool pmm_alloc(struct pmm *p, uint64_t *address);
bool pmm_free(struct pmm *p, uint64_t address);

#endif
