#ifndef HANZA_PLATFORM_H
#define HANZA_PLATFORM_H

#include <stdbool.h>
#include <stdint.h>

// A single MMIO page suffices for the current targets. Zero means port I/O.
uint64_t serial_mmio_page(void);
bool framebuffer_is_mmio(void);
bool serial_try_putc(char c);
void serial_putc(char c);
char serial_getc(void);
void wait_second(void);
_Noreturn void power_off(void);

#endif
