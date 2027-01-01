#include <stdint.h>
#include "platform.h"
#include "irq.h"
#include "exception.h"

// QEMU q35 with OVMF: COM1 and the ICH9 ACPI power management block.
#define COM1 0x3f8
#define PM_BASE 0x600
#define PM_HZ 3579545u

bool framebuffer_is_mmio(void)
{
    return true; // VGA aperture.
}

uint64_t serial_mmio_page(void)
{
    return 0;
}

static uint8_t in8(uint16_t port)
{
    uint8_t byte;
    __asm__ volatile("inb %1, %0" : "=a"(byte) : "d"(port));
    return byte;
}

bool serial_try_putc(char c)
{
    unsigned attempts = 10000;
    while (!(in8(COM1 + 5) & 0x20)) {
        if (!--attempts)
            return false;
        __asm__ volatile("pause");
    }
    __asm__ volatile("outb %0, %1" : : "a"(c), "d"((uint16_t)COM1));
    return true;
}

void serial_putc(char c)
{
    while (!serial_try_putc(c))
        ;
}

char serial_getc(void)
{
    while (!(in8(COM1 + 5) & 1))
        __asm__ volatile("pause");
    return in8(COM1);
}

static uint32_t pm_timer(void)
{
    uint32_t ticks;
    __asm__ volatile("inl %1, %0" : "=a"(ticks) : "d"((uint16_t)(PM_BASE + 8)));
    return ticks;
}

void wait_second(void)
{
    // Use the low 24 bits of the 3.579545 MHz ACPI timer, including wrap.
    uint32_t start = pm_timer();
    while (((pm_timer() - start) & 0xffffff) < PM_HZ)
        __asm__ volatile("pause");
}

_Noreturn void power_off(void)
{
    // PM1 control: SLP_TYP = 0 (QEMU S5), SLP_EN = 1.
    __asm__ volatile("outw %0, %1" : : "a"((uint16_t)0x2000), "d"((uint16_t)(PM_BASE + 4)));
    for (;;)
        __asm__ volatile("hlt");
}

// The q35 reference machine uses the default xAPIC window and one I/O APIC.
#define LAPIC 0xfee00000u
#define IOAPIC 0xfec00000u
#define REG(addr) (*(volatile uint32_t *)(uintptr_t)(addr))
#define APIC(off) REG(LAPIC + (off))
#define VERSION 0x030
#define TPR 0x080
#define EOI 0x0b0
#define SVR 0x0f0
#define ISR 0x100
#define IRR 0x200
#define LVT_TIMER 0x320
#define INITIAL 0x380
#define CURRENT 0x390
#define DIVIDE 0x3e0
#define MASK (1u << 16)
#define PERIODIC (1u << 17)
#define VECTOR 0x40
#define SPURIOUS 0xff
#define PM_MASK 0xffffff

extern uintptr_t local_apic_base(void);

unsigned irq_pages(uintptr_t pages[3])
{
    if (local_apic_base() != LAPIC)
        return 0;
    pages[0] = LAPIC;
    pages[1] = IOAPIC;
    return 2;
}

static bool mask_external(void)
{
    __asm__ volatile("outb %0, $0x21; outb %0, $0xa1" :: "a"((uint8_t)0xff) : "memory");
    if (in8(0x21) != 0xff || in8(0xa1) != 0xff)
        return false;
    REG(IOAPIC) = 1;
    unsigned last = (REG(IOAPIC + 0x10) >> 16) & 0xff;
    if (last != 23)
        return false;
    for (unsigned i = 0; i <= last; i++) {
        REG(IOAPIC) = 0x10 + i * 2;
        REG(IOAPIC + 0x10) |= MASK;
        if (!(REG(IOAPIC + 0x10) & MASK))
            return false;
    }
    return true;
}

uint64_t irq_time(void)
{
    return pm_timer() & PM_MASK;
}

void timer_stop(void)
{
    APIC(LVT_TIMER) = MASK | VECTOR;
    APIC(INITIAL) = 0;
}

static bool idle(void)
{
    for (unsigned i = 0; i < 8; i++)
        if (APIC(ISR + 16 * i) || APIC(IRR + 16 * i))
            return false;
    return true;
}

bool timer_stopped(void)
{
    return (APIC(LVT_TIMER) & MASK) && !APIC(INITIAL) && !APIC(CURRENT) && idle();
}

// Sample a masked one-shot over ~10 ms of the independent ACPI counter.
// Use actual elapsed PM ticks, including wrap, and bound a stuck clock.
static uint32_t measure(void)
{
    APIC(INITIAL) = UINT32_MAX;
    uint32_t start = irq_time(), before = APIC(CURRENT);
    for (unsigned i = 0; i < 1000000; i++) {
        uint32_t dt = (irq_time() - start) & PM_MASK;
        if (dt >= PM_HZ / IRQ_RATE) {
            uint32_t after = APIC(CURRENT);
            if (!after || after >= before || dt > PM_HZ / 5)
                return 0;
            return (uint64_t)(before - after) * PM_HZ / ((uint64_t)dt * IRQ_RATE);
        }
        __asm__ volatile("pause");
    }
    return 0;
}

bool irq_init(struct irq_clock *clock)
{
    uint64_t flags;
    __asm__ volatile("pushfq; popq %0" : "=r"(flags));
    if ((flags & 0x200) || !mask_external())
        return false;

    unsigned max_lvt = (APIC(VERSION) >> 16) & 0xff;
    if (max_lvt < 5 || max_lvt > 6)
        return false;
    APIC(TPR) = 0xff;
    // Mask error first, then thermal, performance, LINT0/1 and optional CMCI.
    APIC(0x370) = MASK | 0xfe;
    for (unsigned offset = 0x330; offset <= 0x360; offset += 16)
        APIC(offset) = MASK;
    if (max_lvt == 6)
        APIC(0x2f0) = MASK;
    timer_stop();
    APIC(SVR) = 0x100 | SPURIOUS;
    APIC(DIVIDE) = 3; // Divide by 16 for both calibration and use.
    if (!timer_stopped())
        return false;

    // Median of three to discard a single delayed endpoint read.
    uint32_t a = measure(), b = measure(), c = measure();
    timer_stop();
    if (!a || !b || !c)
        return false;
    uint32_t low = a < b ? a : b, high = a < b ? b : a;
    uint32_t reload = c < low ? low : c > high ? high : c;
    if (!timer_stopped())
        return false;
    *clock = (struct irq_clock){"xAPIC/PM", VECTOR, PM_HZ, reload, PM_MASK};
    APIC(TPR) = 0;
    return true;
}

void timer_start(uint32_t reload, bool masked)
{
    APIC(LVT_TIMER) = (masked ? MASK : PERIODIC) | VECTOR;
    APIC(INITIAL) = reload;
}

bool timer_masked_expired(void)
{
    return (APIC(LVT_TIMER) & MASK) && APIC(INITIAL) && !APIC(CURRENT) && idle();
}

bool irq_handle(struct exception *e, uint64_t progress)
{
    unsigned vector = e->code;
    // The CPU has already acknowledged the vector. A real local timer
    // must be in service. Never EOI a spurious vector or software INT.
    if (!(APIC(ISR + 16 * (vector / 32)) & (1u << (vector % 32)))) {
        if (vector != SPURIOUS)
            return false;
        irq_spurious();
        return true;
    }
    uint32_t next;
    bool ok = vector == VECTOR && irq_tick(e, progress, &next);
    if (!ok || !next)
        timer_stop();
    APIC(EOI) = 0;
    return ok;
}
