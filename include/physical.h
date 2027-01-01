#ifndef HANZA_PHYSICAL_H
#define HANZA_PHYSICAL_H

#include <stddef.h>
#include <stdint.h>

// Experimental physical allocation unit, independent of CPU translation.
#define PMM_BLOCK_SIZE 4096u

enum memory_kind { MEMORY_RESERVED, MEMORY_BOOT, MEMORY_USABLE };

struct memory_range {
    uint64_t start, end; // Physical byte addresses, end excluded.
    enum memory_kind kind;
};

// Pack bits across ranges, omitting holes and reserved memory.
static inline size_t bitmap_size(size_t blocks)
{
    return blocks / 8 + (blocks % 8 != 0);
}

#endif
