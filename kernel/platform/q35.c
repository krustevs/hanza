#include <stdint.h>
#include "platform.h"

// QEMU q35 with OVMF: COM1 and the ICH9 ACPI power management block.
#define COM1 0x3f8
#define PM_BASE 0x600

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
    while (((pm_timer() - start) & 0xffffff) < 3579545)
        __asm__ volatile("pause");
}

_Noreturn void power_off(void)
{
    // PM1 control: SLP_TYP = 0 (QEMU S5), SLP_EN = 1.
    __asm__ volatile("outw %0, %1" : : "a"((uint16_t)0x2000), "d"((uint16_t)(PM_BASE + 4)));
    for (;;)
        __asm__ volatile("hlt");
}
