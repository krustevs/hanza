#include "exception.h"
#include "irq.h"
#include "display.h"
#include "hvmm.h"
#include "mmu.h"
#include "platform.h"

struct cpu_state {
    uintptr_t root, address;
    struct framebuffer display;
    enum probe armed;
    bool seen;
    struct irq_state irq;
};

_Static_assert(sizeof(struct cpu_state) <= PAGE_BYTES, "CPU state fits in one page");

void exception_init(void *page, const struct boot_info *info)
{
    struct cpu_state *state = page;
    // HVMM zeroed this page. Keep a second copy to check before drawing.
    state->root = (uintptr_t)info->table_pool;
    state->display = info->display;
}

// Use only the reserved page next to our active root, above the kernel stack.
// In particular, do not assume this layout during the firmware table switch.
static volatile struct cpu_state *current(void)
{
    uintptr_t root = mmu_root(), sp = (uintptr_t)&root;
    if (root <= (STACK_PAGES + 1) * PAGE_BYTES || root > VA_LIMIT - POOL_PAGES * PAGE_BYTES ||
        sp >= root || root - sp > STACK_PAGES * PAGE_BYTES)
        return NULL;
    volatile struct cpu_state *state = (void *)(root + PAGE_BYTES);
    return state->root == root ? state : NULL;
}

volatile struct irq_state *current_irq(void)
{
    volatile struct cpu_state *state = current();
    return state && state->armed == NONE ? &state->irq : NULL;
}

// Keep the serial path independent of the framebuffer and bounded even
// when the graphical VM has no working serial transmitter.
static bool write_text(const char *s)
{
    while (*s)
        if (!serial_try_putc(*s++))
            return false;
    return true;
}

bool exception_probe(enum probe test, uintptr_t address)
{
    volatile struct cpu_state *state = current();
    if (!state || state->armed != NONE || test < READ_ABSENT || test > BREAKPOINT)
        return false;
    state->seen = false;
    state->address = address;
    state->armed = test;
    bool ok = test == BREAKPOINT ? probe_breakpoint() :
              test == READ_ABSENT ? probe_absent(address) : probe_readonly(address);
    state->armed = NONE;
    if (!ok || !state->seen)
        return false;
    if (test == BREAKPOINT)
        write_text("SYNC continued registers=ok stack=ok flags=ok masked=ok\r\n");
    return true;
}

static bool field(const char *name, uint64_t value)
{
    char hex[19];
    format_hex(hex, value);
    return write_text(name) && write_text(hex);
}

static void describe(const struct exception *e)
{
    if (!write_text(e->arch) || !write_text(" ") || !write_text(e->reason) ||
        !field(" code=", e->code) || (e->has_detail && !field(" detail=", e->detail)) ||
        !field(" pc=", e->pc) || (e->has_address && !field(" address=", e->address)) ||
        !field(" sp=", e->sp) || !field(" status=", e->status))
        return;
    write_text("\r\n");
}

static bool involves(const struct exception *e, uintptr_t start, size_t bytes)
{
    return e->has_address && e->address >= start && e->address - start < bytes;
}

static _Noreturn void accident(const struct exception *e)
{
    uintptr_t uart = serial_mmio_page();
    if (!uart || !involves(e, uart, PAGE_BYTES)) {
        write_text("\r\nHANZA ACCIDENT\r\n");
        describe(e);
        write_text("System halted.\r\n");
    }

    // A fault in our workspace or boot record makes display checks suspect.
    uintptr_t root = mmu_root();
    if (involves(e, root, POOL_PAGES * PAGE_BYTES) ||
        involves(e, root - (STACK_PAGES + 1) * PAGE_BYTES, PAGE_BYTES))
        exception_halt();
    volatile struct cpu_state *state = current();
    if (!state)
        exception_halt();
    const struct framebuffer *fb = hvmm_display(root);
    if (fb && !involves(e, (uintptr_t)fb->pixels, fb->bytes) &&
        fb->pixels == state->display.pixels && fb->bytes == state->display.bytes &&
        fb->width == state->display.width && fb->height == state->display.height &&
        fb->stride == state->display.stride && fb->bgr == state->display.bgr)
        show_accident(fb, e);
    exception_halt();
}

void exception_dispatch(const struct exception *e, enum probe site, uintptr_t operand)
{
    if (site == NONE)
        accident(e);
    volatile struct cpu_state *state = current();
    if (!state || state->armed != site || state->seen ||
        (site != BREAKPOINT && (!e->has_address || state->address != operand ||
                                e->address != operand)))
        accident(e);

    state->armed = NONE;
    state->seen = true;
    if (write_text("SYNC "))
        describe(e);
}
