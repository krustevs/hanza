#include <stdint.h>
#include "platform.h"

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
