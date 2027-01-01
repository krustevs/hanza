#include "boot.h"
#include "platform.h"

void show_message(const struct framebuffer *fb, const char *message, size_t length);

static void print(const char *text)
{
    while (*text)
        serial_putc(*text++);
}

_Noreturn void kernel_entry(const struct boot_info *info)
{
    if (!info || !info->memory_map || !info->descriptor_size ||
        !info->map_size || info->map_size % info->descriptor_size) {
        if (!info || !info->display.pixels)
            print("Invalid boot data\r\n");
        power_off();
    }

    static const char message[] = "Hanza kernel entered";
    if (info->display.pixels) {
        show_message(&info->display, message, sizeof(message) - 1);
        power_off();
    }

    print(message);
    print("\r\nPress Enter to shut down.\r\n");
    for (;;) {
        char c = serial_getc();
        if (c == '\r' || c == '\n')
            power_off();
    }
}
