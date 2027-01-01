#include <stdint.h>
#include "platform.h"
#include "irq.h"
#include "exception.h"

// QEMU virt, PL011 UART already configured by ArmVirt.
#define UART_BASE 0x09000000
#define UART_DR (*(volatile uint32_t *)UART_BASE)
#define UART_FR (*(volatile uint32_t *)(UART_BASE + 0x18))
#define TX_FULL (1u << 5)
#define RX_EMPTY (1u << 4)

bool framebuffer_is_mmio(void)
{
    return false; // ArmVirt ramfb uses normal write-back RAM.
}

uint64_t serial_mmio_page(void)
{
    return UART_BASE;
}

bool serial_try_putc(char c)
{
    unsigned attempts = 10000;
    while (UART_FR & TX_FULL) {
        if (!--attempts)
            return false;
        __asm__ volatile("yield");
    }
    UART_DR = c;
    return true;
}

void serial_putc(char c)
{
    while (!serial_try_putc(c))
        ;
}

char serial_getc(void)
{
    while (UART_FR & RX_EMPTY)
        __asm__ volatile("yield");
    return UART_DR;
}

static uint64_t ticks(void)
{
    uint64_t now;
    __asm__ volatile("mrs %0, cntvct_el0" : "=r"(now));
    return now;
}

void wait_second(void)
{
    uint64_t frequency;
    __asm__ volatile("mrs %0, cntfrq_el0" : "=r"(frequency));
    uint64_t start = ticks();
    while (ticks() - start < frequency)
        __asm__ volatile("yield");
}

_Noreturn void power_off(void)
{
    // PSCI SYSTEM_OFF via the virt hypervisor.
    __asm__ volatile("mov w0, #8\n movk w0, #0x8400, lsl #16\n hvc #0" ::: "x0", "memory");
    for (;;)
        __asm__ volatile("wfi");
}

// QEMU virt, single security state. The CPU interface advertised by the
// virtual CPU distinguishes the two supported virt configurations.
#define READ(reg) ({ uint64_t v; __asm__ volatile("mrs %0, " #reg : "=r"(v)); v; })
#define WRITE(reg, v) __asm__ volatile("msr " #reg ", %0; isb" :: "r"((uint64_t)(v)) : "memory")
// HVF needs an instruction syndrome for trapped MMIO. An optimizing
// compiler can choose post-indexed loads/stores, which lack that syndrome.
static uint32_t read32(uintptr_t base, unsigned offset)
{
    uint32_t value;
    __asm__ volatile("ldr %w0, [%1]" : "=r"(value) : "r"(base + offset) : "memory");
    return value;
}

static void write32(uintptr_t base, unsigned offset, uint32_t value)
{
    __asm__ volatile("str %w0, [%1]" :: "r"(value), "r"(base + offset) : "memory");
}

#define GICD 0x08000000
#define GICC 0x08010000
#define GICR 0x080a0000
#define GICR_SGI (GICR + 0x10000)
#define CTLR 0x000
#define TYPER 0x004
#define IGROUPR 0x080
#define ISENABLER 0x100
#define ICENABLER 0x180
#define ISPENDR 0x200
#define ICPENDR 0x280
#define ISACTIVER 0x300
#define IPRIORITYR 0x400
#define ICFGR1 0xc04
#define WAKER 0x014
#define VIRTUAL_TIMER 27
#define TIMER_BIT (1u << VIRTUAL_TIMER)

static bool gic3(void)
{
    return (READ(id_aa64pfr0_el1) >> 24) & 15;
}

unsigned irq_pages(uintptr_t pages[3])
{
    pages[0] = GICD;
    if (!gic3()) {
        pages[1] = GICC;
        return 2;
    }
    pages[1] = GICR;
    pages[2] = GICR_SGI;
    return 3;
}

static bool wait_clear(uintptr_t addr, uint32_t bits)
{
    for (unsigned i = 0; i < 100000; i++)
        if (!(read32(addr, 0) & bits))
            return true;
    return false;
}

static bool distributor_ready(void)
{
    return !gic3() || wait_clear(GICD, 1u << 31); // RWP
}

static uintptr_t private_base(void)
{
    return gic3() ? GICR_SGI : GICD;
}

bool irq_init(struct irq_clock *clock)
{
    bool v3 = gic3();
    uintptr_t p = private_base();
    uint32_t hz = READ(cntfrq_el0);
    if (hz < IRQ_RATE || !(READ(daif) & 0x80))
        return false;
    WRITE(cntv_ctl_el0, 0);
    if (v3) {
        // Require DS and affinity routing from ArmVirt, SRE and the
        // boot CPU's redistributor. Never change security state or routing.
        if ((read32(GICD, CTLR) & 0x50) != 0x50 || !(READ(icc_sre_el1) & 1) ||
            read32(GICR, 0xc) || (READ(mpidr_el1) & 0xff00ffffffULL))
            return false;
        write32(GICR, WAKER, read32(GICR, WAKER) & ~2u);
        if (!wait_clear(GICR + WAKER, 4))
            return false;
        WRITE(icc_igrpen0_el1, 0);
        WRITE(icc_igrpen1_el1, 0);
        WRITE(icc_ctlr_el1, READ(icc_ctlr_el1) & ~2ULL); // Combined EOI/deactivate
        if ((READ(icc_ctlr_el1) & 2) || READ(icc_rpr_el1) != 0xff)
            return false;
    } else {
        if (((read32(GICD, 0xfe8) >> 4) & 15) != 2 || (read32(GICD, TYPER) & (1 << 10)))
            return false;
        write32(GICC, CTLR, 0);
    }
    write32(GICD, CTLR, v3 ? 0x50 : 0);
    if (!distributor_ready())
        return false;

    // Disable all SPIs and private sources before clearing stale requests.
    unsigned last = read32(GICD, TYPER) & 31;
    for (unsigned i = 1; i <= last; i++)
        write32(GICD, ICENABLER + 4 * i, UINT32_MAX);
    write32(p, ICENABLER, UINT32_MAX);
    if (!distributor_ready() || (v3 && !wait_clear(GICR, 1 << 3)))
        return false;
    for (unsigned i = 1; i <= last; i++) {
        write32(GICD, ICPENDR + 4 * i, UINT32_MAX);
        if (read32(GICD, ISENABLER + 4 * i) || read32(GICD, ISACTIVER + 4 * i))
            return false;
    }
    if (read32(p, ISACTIVER))
        return false;
    if (v3)
        write32(p, IGROUPR, UINT32_MAX);
    else
        for (unsigned i = 0; i < 4; i++)
            write32(GICD, 0xf10 + i * 4, UINT32_MAX); // GICv2 CPENDSGIR
    write32(p, ICPENDR, UINT32_MAX);
    // SGIs can be permanently enabled on v2. Block them at the priority
    // mask too. Only PPI 27 has priority above the 0x80 threshold.
    for (unsigned i = 0; i < 32; i += 4)
        write32(p, IPRIORITYR + i, UINT32_MAX);
    write32(p, IPRIORITYR + 24, 0x40ffffff);
    write32(p, ICFGR1, read32(p, ICFGR1) & ~(2u << (2 * (VIRTUAL_TIMER - 16))));
    __asm__ volatile("dsb sy" ::: "memory");
    if ((read32(p, ISENABLER) & 0xffff0000) ||
        (read32(p, ISPENDR) & TIMER_BIT))
        return false;
    write32(GICD, CTLR, v3 ? 0x52 : 1);
    if (!distributor_ready())
        return false;
    if (v3) {
        WRITE(icc_pmr_el1, 0x80);
        WRITE(icc_igrpen1_el1, 1);
    } else {
        write32(GICC, 4, 0x80);
        write32(GICC, CTLR, 1);
    }
    __asm__ volatile("dsb sy; isb" ::: "memory");
    *clock = (struct irq_clock){v3 ? "GICv3/CNTV" : "GICv2/CNTV", VIRTUAL_TIMER,
                                hz, hz / IRQ_RATE, UINT64_MAX};
    return true;
}

uint64_t irq_time(void)
{
    __asm__ volatile("isb" ::: "memory");
    return ticks();
}

void timer_start(uint32_t reload, bool masked)
{
    write32(private_base(), ISENABLER, TIMER_BIT);
    __asm__ volatile("dsb sy" ::: "memory");
    WRITE(cntv_tval_el0, reload);
    WRITE(cntv_ctl_el0, masked ? 3 : 1);
}

bool timer_masked_expired(void)
{
    return (READ(cntv_ctl_el0) & 7) == 7 &&
           (read32(private_base(), ISENABLER) & TIMER_BIT);
}

void timer_stop(void)
{
    WRITE(cntv_ctl_el0, 0);
    write32(private_base(), ICENABLER, TIMER_BIT);
}

bool timer_stopped(void)
{
    uintptr_t p = private_base();
    return (!gic3() || wait_clear(GICR, 1 << 3)) && !(READ(cntv_ctl_el0) & 1) &&
           !((read32(p, ISENABLER) | read32(p, ISPENDR) | read32(p, ISACTIVER)) & TIMER_BIT);
}

bool irq_handle(struct exception *e, uint64_t progress)
{
    bool v3 = gic3();
    uint32_t token = v3 ? READ(icc_iar1_el1) : read32(GICC, 0xc);
    uint32_t id = token & (v3 ? 0xffffff : 0x3ff);
    e->code = id;
    if (id >= 1020 && id <= 1023) {
        irq_spurious();
        return true; // No active interrupt, no EOI.
    }
    uint32_t next;
    bool ok = id == VIRTUAL_TIMER && (READ(cntv_ctl_el0) & 7) == 5 &&
              (read32(private_base(), ISACTIVER) & TIMER_BIT) &&
              irq_tick(e, progress, &next);
    // Lower the level before deactivation. Schedule from now, never
    // replay missed intervals in a burst after a suspended guest resumes.
    if (ok && next)
        WRITE(cntv_tval_el0, next);
    else
        timer_stop();
    if (!ok)
        write32(GICD, CTLR, v3 ? 0x50 : 0);
    __asm__ volatile("dsb sy" ::: "memory");
    if (v3)
        WRITE(icc_eoir1_el1, token);
    else
        write32(GICC, 0x10, token);
    return ok;
}
