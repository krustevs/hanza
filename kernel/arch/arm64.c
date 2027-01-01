#include <stddef.h>
#include "mmu.h"
#include "exception.h"
#include "irq.h"

#define READ_SYS(reg) ({ uint64_t v; __asm__ volatile("mrs %0, " #reg : "=r"(v)); v; })
#define PA_MASK 0x0000fffffffff000ULL
#define VALID_PAGE 3ULL
#define ACCESS_FLAG (1ULL << 10)
#define INNER_SHAREABLE (3ULL << 8)
#define READ_ONLY (1ULL << 7)
#define PXN (1ULL << 53)
#define UXN (1ULL << 54)

static unsigned ips(void)
{
    unsigned range = READ_SYS(id_aa64mmfr0_el1) & 15;
    return range > 5 ? 5 : range; // Use at most 48 PA bits, without LPA2.
}

uint64_t mmu_physical_limit(void)
{
    static const uint8_t bits[] = {32, 36, 40, 42, 44, 48};
    if (READ_SYS(CurrentEL) != 4 || !READ_SYS(SPSel) ||
        (READ_SYS(sctlr_el1) & 0x1005) != 0x1005 || // MMU, D-cache, I-cache
        ((READ_SYS(id_aa64mmfr0_el1) >> 28) & 15) == 15)
        return 0;
    return 1ULL << bits[ips()];
}

static uint64_t translate(uintptr_t va, bool write)
{
    if (write)
        __asm__ volatile("at s1e1w, %0" :: "r"(va) : "memory");
    else
        __asm__ volatile("at s1e1r, %0" :: "r"(va) : "memory");
    __asm__ volatile("isb" ::: "memory");
    return READ_SYS(par_el1);
}

bool mmu_handoff_page(uintptr_t va, enum access access)
{
    uint64_t par = translate(va, access != IMAGE_RX);
    if ((par & 1) || (par & PA_MASK) != va)
        return false;
    // Require Device-nGnRnE or inner-shareable normal WBWA across the switch.
    if (access == DEVICE_RW)
        return (par >> 56) == 0;
    return (par >> 56) == 0xff && ((par >> 7) & 3) == 3;
}

uint64_t mmu_root(void)
{
    return READ_SYS(ttbr0_el1) & PA_MASK;
}

uint64_t mmu_table(uint64_t pa)
{
    return pa | VALID_PAGE;
}

uint64_t mmu_leaf(uint64_t pa, enum access access)
{
    uint64_t flags = VALID_PAGE | ACCESS_FLAG | UXN;
    flags |= access == DEVICE_RW ? (1ULL << 2) : INNER_SHAREABLE;
    if (access != IMAGE_RX)
        flags |= PXN;
    if (access == IMAGE_RX || access == DATA_RO)
        flags |= READ_ONLY;
    return pa | flags;
}

uint64_t mmu_address(uint64_t descriptor)
{
    return descriptor & PA_MASK;
}

__attribute__((visibility("hidden"))) extern void switch_root(uint64_t root, uint64_t tcr);
__attribute__((visibility("hidden"))) extern const char switch_end[];

void mmu_activate(uint64_t root, void *scratch)
{
    (void)scratch;
    // Clean the identity trampoline to PoC for instruction fetch with M=0.
    size_t line = 4u << ((READ_SYS(ctr_el0) >> 16) & 15);
    for (uintptr_t a = (uintptr_t)switch_root & ~(line - 1); a < (uintptr_t)switch_end; a += line)
        __asm__ volatile("dc cvac, %0" :: "r"(a) : "memory");
    // T0SZ=16, TG0=4 KiB, inner-shareable WBWA walks. Disable TTBR1 walks.
    uint64_t tcr = ((uint64_t)ips() << 32) | (2ULL << 30) | (1 << 23) | (16 << 16) | 0x3510;
    switch_root(root, tcr);
}

void mmu_invalidate(uintptr_t va)
{
    __asm__ volatile("dsb ishst; tlbi vaae1, %0; dsb ish; isb"
                     :: "r"(va >> 12) : "memory");
}

bool mmu_absent(uintptr_t va)
{
    // PAR_EL1.F=1, FST=0b000111: a level 3 translation fault.
    return (translate(va, false) & 0x7f) == ((7 << 1) | 1) &&
           exception_probe(READ_ABSENT, va);
}

bool mmu_readonly(uintptr_t va)
{
    // Keep the independent AT check before taking a real data abort.
    return (translate(va, true) & 0x7f) == ((15 << 1) | 1) &&
           exception_probe(WRITE_PROTECTED, va);
}

bool mmu_matches(uint64_t entry, uint64_t expected)
{
    return entry == expected;
}

struct arm_frame {
    uint64_t x[31], sp, pc, status, esr, far;
};
_Static_assert(sizeof(struct arm_frame) == 288 && offsetof(struct arm_frame, pc) == 256,
               "Keep in sync with synchronous in arm64.S");

__attribute__((visibility("hidden"))) extern const char breakpoint_site[], breakpoint_resume[];
__attribute__((visibility("hidden"))) extern const char probe_confirmed[];

void arm_exception(struct arm_frame *f)
{
    unsigned ec = (f->esr >> 26) & 63, fsc = f->esr & 63;
    struct exception e = {
        .arch = "ARM64", .reason = "SYNCHRONOUS EXCEPTION",
        .code = ec, .detail = f->esr, .has_detail = true,
        .pc = f->pc, .sp = f->sp, .status = f->status,
    };
    enum probe site = NONE;
    if (ec == 0x3c) {
        e.reason = "BRK";
        if (f->esr == 0xf2000009 && f->pc == (uintptr_t)breakpoint_site)
            site = BREAKPOINT;
    } else if (ec == 0x25 || ec == 0x21) {
        bool data = ec == 0x25;
        e.reason = data ? "DATA ABORT" : "INSTRUCTION ABORT";
        // Report FAR only for precise translation/permission aborts.
        if (((fsc >= 4 && fsc <= 7) || (fsc >= 12 && fsc <= 15)) &&
            !(f->esr & (1 << 10))) {
            e.has_address = true;
            e.address = f->far;
        }
        // Same-EL, 32-bit instruction, level 3. No table walk, cache
        // maintenance, external abort, invalid FAR or unrelated syndrome.
        if (f->esr == 0x96000007) {
            e.reason = "DATA ABORT - UNMAPPED READ";
            if (f->pc == (uintptr_t)probe_absent)
                site = READ_ABSENT;
        } else if (f->esr == 0x9600004f) {
            e.reason = "DATA ABORT - WRITE DENIED";
            if (f->pc == (uintptr_t)probe_readonly)
                site = WRITE_PROTECTED;
        }
    } else if (ec == 0) {
        e.reason = "UNDEFINED INSTRUCTION";
    }
    if ((f->status & 0x3df) != 0x3c5 || (f->sp & 15))
        site = NONE; // Masked, AArch64 EL1h only.
    exception_dispatch(&e, site, f->x[0]);
    // ELR points at BRK itself. Only the named continuation can resume.
    f->pc = site == BREAKPOINT ? (uintptr_t)breakpoint_resume : (uintptr_t)probe_confirmed;
}

// IRQ entry shares the integer frame, never the synchronous recovery path.
// ESR and FAR are not valid IRQ inputs. Leave ELR and SPSR untouched.
void arm_irq(struct arm_frame *f)
{
    struct exception e = {
        .arch = "ARM64", .reason = "UNEXPECTED IRQ",
        .pc = f->pc, .sp = f->sp, .status = f->status,
    };
    if (!irq_handle(&e, f->x[0]) || !(READ_SYS(daif) & 0x80) || (f->sp & 15) ||
        (f->status & 0xf00003df) != 0x60000345) // NZCV, EL1h, only IRQ unmasked.
        exception_dispatch(&e, NONE, 0);
}
