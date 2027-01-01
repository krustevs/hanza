#include "boot.h"
#include "platform.h"
#include "pmm.h"

void show_message(const struct framebuffer *fb, const char *message, size_t length);

static void print(const char *text)
{
    while (*text)
        serial_putc(*text++);
}

static void number(uint64_t value, unsigned base)
{
    char digits[20];
    size_t n = 0;
    if (base == 16)
        print("0x");
    do {
        digits[n++] = "0123456789abcdef"[value % base];
        value /= base;
    } while (value);
    while (n)
        serial_putc(digits[--n]);
}

// Check every returned physical address against the independent range walk.
// Only the bitmap changes. Never dereference a physical block as a pointer.
static bool exhaust(struct pmm *p)
{
    uint64_t address;
    for (size_t i = 0; i < p->count; i++) {
        const struct memory_range *r = &p->ranges[i];
        if (r->kind != MEMORY_USABLE)
            continue;
        for (uint64_t a = r->start; a < r->end; a += PMM_BLOCK_SIZE)
            if (!pmm_alloc(p, &address) || address != a)
                return false;
    }
    if (p->free || pmm_alloc(p, &address))
        return false;

    for (size_t i = 0; i < p->count; i++) {
        const struct memory_range *r = &p->ranges[i];
        if (r->kind != MEMORY_USABLE) {
            if (pmm_free(p, r->start))
                return false;
            continue;
        }
        for (uint64_t a = r->start; a < r->end; a += PMM_BLOCK_SIZE)
            if (!pmm_free(p, a))
                return false;
    }
    return p->free == p->total;
}

static bool test_memory(struct pmm *p, bool serial)
{
    size_t usable = 0;
    for (size_t i = 0; i < p->count; i++)
        if (p->ranges[i].kind == MEMORY_USABLE)
            usable++;
    if (serial) {
        print("PMM usable_KiB=");
        number(p->total * (PMM_BLOCK_SIZE / 1024), 10);
        print(" ranges=");
        number(usable, 10);
        print(" reserved_ranges=");
        number(p->count - usable, 10);
        print(" block_bytes=");
        number(PMM_BLOCK_SIZE, 10);
        print(" free=");
        number(p->free, 10);
        print("\r\n");
    }

    uint64_t a, b, c, reused;
    if (!pmm_alloc(p, &a) || !pmm_alloc(p, &b) || !pmm_alloc(p, &c) ||
        a >= b || b >= c || (a | b | c) % PMM_BLOCK_SIZE || p->free != p->total - 3)
        return false;
    if (serial) {
        print("PMM allocated=");
        number(a, 16);
        print(" ");
        number(b, 16);
        print(" ");
        number(c, 16);
        print(" free=");
        number(p->free, 10);
        print("\r\n");
    }
    if (pmm_free(p, a + 1) || !pmm_free(p, b) || pmm_free(p, b) ||
        p->free != p->total - 2 || !pmm_alloc(p, &reused) || reused != b ||
        !pmm_free(p, a) || !pmm_free(p, reused) || !pmm_free(p, c) || p->free != p->total)
        return false;
    if (serial) {
        print("PMM reused=");
        number(reused, 16);
        print(" unaligned=reject double_free=reject\r\n");
    }
    if (!exhaust(p))
        return false;
    if (serial) {
        print("PMM exhausted=reject reserved=ok restored=");
        number(p->free, 10);
        print("\r\n");
    }
    return true;
}

_Noreturn void kernel_entry(const struct boot_info *info)
{
    static const char message[] = "Hanza kernel entered";
    bool serial = !info || !info->display.pixels;
    if (serial) {
        print(message);
        print("\r\n");
    }
    struct pmm memory;
    if (!info || !pmm_init(&memory, info->ranges, info->range_count, info->bitmap,
                           info->bitmap_bytes) || !test_memory(&memory, serial)) {
        if (serial)
            print("PMM failed\r\n");
        power_off();
    }
    if (!serial) {
        show_message(&info->display, message, sizeof(message) - 1);
        power_off();
    }

    print("Press Enter to shut down.\r\n");
    for (;;) {
        char c = serial_getc();
        if (c == '\r' || c == '\n')
            power_off();
    }
}
