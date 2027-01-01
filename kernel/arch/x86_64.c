#include "mmu.h"

#define PRESENT 1ULL
#define WRITABLE (1ULL << 1)
#define PAT_UC ((1ULL << 4) | (1ULL << 3))
#define NX (1ULL << 63)
#define EFER 0xc0000080
#define NXE (1ULL << 11)
#define WP (1ULL << 16)
#define PGE (1ULL << 7)

static uint64_t msr(uint32_t reg)
{
    uint32_t low, high;
    __asm__ volatile("rdmsr" : "=a"(low), "=d"(high) : "c"(reg));
    return low | ((uint64_t)high << 32);
}

static uint32_t features(uint32_t leaf, bool eax)
{
    uint32_t a, d, subleaf = 0;
    __asm__ volatile("cpuid" : "=a"(a), "=d"(d), "+c"(subleaf) : "a"(leaf) : "rbx");
    return eax ? a : d;
}

uint64_t mmu_physical_limit(void)
{
    uint64_t cr0, cr4;
    __asm__ volatile("mov %%cr0, %0; mov %%cr4, %1" : "=r"(cr0), "=r"(cr4));
    // Long mode, four levels, no PCID. Keep the firmware's PAT and MTRRs.
    if (!(cr0 & (1ULL << 31)) || !(cr4 & (1 << 5)) || (cr4 & ((1 << 12) | (1 << 17))) ||
        !(msr(EFER) & (1 << 10)) || features(0x80000000, true) < 0x80000008 ||
        !(features(0x80000001, false) & (1 << 20)) ||
        !(features(1, false) & (1 << 16)) || (msr(0x277) & 0xff0000ff) != 6)
        return 0;
    unsigned bits = features(0x80000008, true) & 0xff;
    return bits >= 32 && bits <= 52 ? 1ULL << bits : 0;
}

bool mmu_handoff_page(uintptr_t va, enum access access)
{
    // The x64 UEFI identity contract covers the loader-owned allocations.
    // Device memory is only touched after loading our tables.
    (void)access;
    return va < VA_LIMIT;
}

uint64_t mmu_address(uint64_t descriptor)
{
    return descriptor & 0x000ffffffffff000ULL;
}

uint64_t mmu_root(void)
{
    uint64_t cr3;
    __asm__ volatile("mov %%cr3, %0" : "=r"(cr3));
    return mmu_address(cr3);
}

uint64_t mmu_table(uint64_t pa)
{
    return pa | PRESENT | WRITABLE;
}

uint64_t mmu_leaf(uint64_t pa, enum access access)
{
    uint64_t flags = PRESENT;
    if (access != IMAGE_RX)
        flags |= NX;
    if (access != IMAGE_RX && access != DATA_RO)
        flags |= WRITABLE;
    if (access == DEVICE_RW)
        flags |= PAT_UC;
    return pa | flags;
}

struct __attribute__((packed)) descriptor_register {
    uint16_t limit;
    uintptr_t address;
};

struct gate {
    uint16_t low, cs, attributes, middle;
    uint32_t high, reserved;
};

struct exception_tables {
    uint64_t gdt[3];
    struct gate idt[32];
};
_Static_assert(sizeof(struct exception_tables) <= PAGE_BYTES, "Exception table storage");

__attribute__((visibility("hidden"))) extern void page_fault(void);
__attribute__((visibility("hidden"))) extern void fatal_exception(void);
extern void switch_root(uint64_t root, const struct descriptor_register *gdtr,
                        const struct descriptor_register *idtr);

void mmu_activate(uint64_t root, void *scratch)
{
    struct exception_tables *tables = scratch;
    // Supervisor code and data, accessed bits already set.
    tables->gdt[1] = 0x00af9b000000ffffULL;
    tables->gdt[2] = 0x00cf93000000ffffULL;
    for (unsigned i = 0; i < 32; i++) {
        uintptr_t pc = (uintptr_t)(i == 14 ? page_fault : fatal_exception);
        tables->idt[i] = (struct gate){pc, 8, 0x8e00, pc >> 16, pc >> 32, 0};
    }
    struct descriptor_register gdtr = {sizeof(tables->gdt) - 1, (uintptr_t)tables->gdt};
    struct descriptor_register idtr = {sizeof(tables->idt) - 1, (uintptr_t)tables->idt};

    uint64_t efer = msr(EFER) | NXE;
    __asm__ volatile("wrmsr" :: "c"(EFER), "a"((uint32_t)efer), "d"(efer >> 32) : "memory");
    uint64_t cr0, cr4;
    __asm__ volatile("mov %%cr0, %0; mov %%cr4, %1" : "=r"(cr0), "=r"(cr4));
    // With PGE clear, MOV CR3 also leaves no global firmware translations.
    __asm__ volatile("mov %0, %%cr0; mov %1, %%cr4"
                     :: "r"(cr0 | WP), "r"(cr4 & ~PGE) : "memory");
    switch_root(root, &gdtr, &idtr);
}

void mmu_invalidate(uintptr_t va)
{
    __asm__ volatile("invlpg (%0)" :: "r"(va) : "memory");
}
