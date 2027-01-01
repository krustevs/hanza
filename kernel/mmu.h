#ifndef HANZA_MMU_H
#define HANZA_MMU_H

#include <stdbool.h>
#include <stdint.h>

// Temporary common geometry for these two experiments only.
#define PAGE_BYTES 4096u
#define VA_LIMIT (1ULL << 47)
enum access { IMAGE_RX, DATA_RW, DATA_RO, DEVICE_RW };

// Probe before touching the workspace. The physical limit is exclusive.
uint64_t mmu_physical_limit(void);
bool mmu_handoff_page(uintptr_t va, enum access access);
uint64_t mmu_root(void);
uint64_t mmu_table(uint64_t pa);
uint64_t mmu_leaf(uint64_t pa, enum access access);
uint64_t mmu_address(uint64_t descriptor);
void mmu_activate(uint64_t root, void *scratch);
void mmu_invalidate(uintptr_t va);
bool mmu_absent(uintptr_t va);
bool mmu_readonly(uintptr_t va);
_Noreturn void mmu_fault(uint64_t reason, uintptr_t address);

#endif
