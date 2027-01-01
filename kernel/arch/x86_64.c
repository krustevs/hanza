#include "mmu.h"
#include "exception.h"
#include "irq.h"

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
    uint64_t gdt[4];
    struct gate idt[256];
};
_Static_assert(sizeof(struct exception_tables) <= 2 * PAGE_BYTES, "Exception table storage");

__attribute__((visibility("hidden"))) extern const char exception_stubs[][16];
extern void switch_root(uint64_t root, const struct descriptor_register *gdtr,
                        const struct descriptor_register *idtr);

void mmu_activate(uint64_t root, void *scratch)
{
    struct exception_tables *tables = scratch;
    // Supervisor code and data, accessed bits already set.
    tables->gdt[1] = 0x00af9b000000ffffULL;
    tables->gdt[2] = 0x00cf93000000ffffULL;
    // Same CPL and code attributes. A distinct CS identifies nested faults.
    tables->gdt[3] = tables->gdt[1];
    for (unsigned i = 0; i < 256; i++) {
        uintptr_t pc = (uintptr_t)exception_stubs[i];
        tables->idt[i] = (struct gate){pc, 24, 0x8e00, pc >> 16, pc >> 32, 0};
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

bool mmu_matches(uint64_t entry, uint64_t expected)
{
    // Hardware may set Accessed and Dirty on our mappings.
    return (entry & ~0x60ULL) == expected;
}

bool mmu_absent(uintptr_t va)
{
    return exception_probe(READ_ABSENT, va);
}

bool mmu_readonly(uintptr_t va)
{
    return exception_probe(WRITE_PROTECTED, va);
}

struct x86_frame {
    uint64_t r15, r14, r13, r12, r11, r10, r9, r8, rbp, rdi, rsi, rdx, rcx, rbx, rax;
    uint64_t vector, error, rip, cs, flags, rsp, ss;
};
_Static_assert(sizeof(struct x86_frame) == 176 && offsetof(struct x86_frame, rip) == 136,
               "Keep in sync with common_entry in x86_64.S");

__attribute__((visibility("hidden"))) extern const char breakpoint_resume[], probe_confirmed[];

void x86_exception(struct x86_frame *f, uintptr_t cr2)
{
    struct exception e = {
        .arch = "x86-64", .reason = "CPU EXCEPTION",
        .code = f->vector, .detail = f->error, .has_detail = f->error != UINT64_MAX,
        .pc = f->rip, .sp = f->rsp, .status = f->flags,
    };
    if (f->vector >= 32) {
        e.reason = "UNEXPECTED IRQ";
        uint64_t flags;
        __asm__ volatile("pushfq; popq %0" : "=r"(flags));
        // DF and IF clear here. The interrupted probe had DF, IF and CF set.
        if (!irq_handle(&e, f->rdi) || (flags & 0x600) || f->ss != 16 ||
            (f->flags & 0x601) != 0x601)
            exception_dispatch(&e, NONE, 0);
        return;
    }
    enum probe site = NONE;
    switch (f->vector) {
    case 0: e.reason = "DIVIDE ERROR"; break;
    case 1: e.reason = "DEBUG"; break;
    case 3:
        e.reason = "BREAKPOINT";
        // Unlike BRK, INT3 already saved the following instruction.
        if (f->rip == (uintptr_t)breakpoint_resume && !e.has_detail) {
            e.reason = "INT3";
            site = BREAKPOINT;
        }
        break;
    case 6: e.reason = "INVALID OPCODE"; break;
    case 13: e.reason = "GENERAL PROTECTION"; break;
    case 14:
        e.reason = "PAGE FAULT";
        e.address = cr2;
        e.has_address = true;
        if (f->error == 0) {
            e.reason = "PAGE FAULT - UNMAPPED READ";
            if (f->rip == (uintptr_t)probe_absent)
                site = READ_ABSENT;
        } else if (f->error == 3) {
            e.reason = "PAGE FAULT - WRITE DENIED";
            if (f->rip == (uintptr_t)probe_readonly)
                site = WRITE_PROTECTED;
        }
        break;
    }
    if (f->cs != 8 || f->ss != 16 || (f->flags & (1 << 9)))
        site = NONE;
    exception_dispatch(&e, site, f->rdi);
    if (site != BREAKPOINT)
        f->rip = (uintptr_t)probe_confirmed;
}

// Only the enabled MMIO xAPIC mode is supported by this experiment.
uintptr_t local_apic_base(void)
{
    if (!(features(1, false) & (1 << 9)))
        return 0;
    uint64_t base = msr(0x1b);
    if ((base & 0xc00) != 0x800)
        return 0;
    return mmu_address(base);
}
