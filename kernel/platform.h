#ifndef HANZA_PLATFORM_H
#define HANZA_PLATFORM_H

void serial_putc(char c);
char serial_getc(void);
void wait_second(void);
_Noreturn void power_off(void);

#endif
