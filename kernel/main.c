#include "boot.h"
#include "context.h"
#include "platform.h"
#include "hvmm.h"
#include "irq.h"
#include "display.h"
#include "pmm.h"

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

static void report_hvmm(const struct hvmm_report *r, const struct boot_info *info, size_t free)
{
    print("HVMM previous=");
    number(r->previous, 16);
    print(" root=");
    number(r->root, 16);
    print(" active=");
    number(r->active, 16);
    print(" image=");
    number(info->image_base, 16);
    print(" bitmap=");
    number((uintptr_t)info->bitmap, 16);
    print("\r\nHVMM va=");
    number(r->va, 16);
    print(" alias=");
    number(r->alias, 16);
    print(" pa=");
    number(r->first, 16);
    print(" read=");
    number(r->observed, 16);
    print("\r\nHVMM remap_pa=");
    number(r->second, 16);
    print(" read=");
    number(r->remapped, 16);
    print(" original=intact readonly=ok unmap=absent restored=");
    number(free, 10);
    print("\r\n");
}

static void report_irq(const volatile struct irq_state *s)
{
    print("IRQ source=");
    print(s->clock.source);
    print(" reference_hz=");
    number(s->clock.hz, 10);
    print(" reload=");
    number(s->clock.reload, 10);
    print(" masked_ticks=");
    number(s->masked, 10);
    print(" masked_irqs=0\r\n");
    for (unsigned i = 0; i < s->count; i++) {
        const volatile struct irq_sample *sample = &s->samples[i];
        print("IRQ tick=");
        number(i + 1, 10);
        print(" id=");
        number(sample->id, 10);
        print(" elapsed=");
        number(sample->elapsed, 10);
        print(" progress=");
        number(sample->progress, 10);
        print(" pc=");
        number(sample->pc, 16);
        print(" sp=");
        number(sample->sp, 16);
        print(" status=");
        number(sample->status, 16);
        print("\r\n");
    }
    print("IRQ stopped_ticks=");
    number(s->stopped, 10);
    print(" stopped_irqs=0 spurious=");
    number(s->spurious, 10);
    print(" registers=ok stack=ok flags=ok masked=ok\r\n");
}

static void report_context(const struct context_report *r, size_t free)
{
    for (unsigned id = 0; id <= 2; id++) {
        const struct context *c = &r->cpu[id];
        print("CTX ");
        print(id == 0 ? "boot" : id == 1 ? "A" : "B");
        print(" record=");
        number((uintptr_t)c, 16);
        print(" pc=");
        number(c->pc, 16);
        print(" sp=");
        number(c->sp, 16);
        print(" local=");
        number(r->local[id], 16);
        print(" seed=");
        number(c->saved[0], 16);
        print("\r\n");
    }
    print("CTX order=");
    print(r->order);
    print(" boot=returned registers=ok canaries=ok masked=ok timer=off free=");
    number(free, 10);
    print("\r\n");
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
    struct hvmm_report report;
    if (!hvmm_start(info, &memory, &report)) {
        if (serial)
            print("HVMM failed\r\n");
        power_off();
    }
    if (!exception_probe(BREAKPOINT, 0)) {
        if (serial)
            print("Exception self-test failed\r\n");
        power_off();
    }
#ifdef HANZA_ACCIDENT_TEST
    // Repeat a known instruction with no outstanding recovery request.
    print("Unarmed test image=");
    number(info->image_base, 16);
    print("\r\n");
    if (serial)
        probe_breakpoint();
    else
        probe_absent(report.va);
    print("ERROR: unexpected return\r\n");
    power_off();
#endif
    const volatile struct irq_state *irq = irq_test();
    if (!irq) {
        if (serial)
            print("IRQ self-test failed\r\n");
        power_off();
    }
    struct context_report contexts;
    if (!context_test(&contexts, report.stacks) || memory.free != memory.total) {
        if (serial) {
            print("Context self-test failed steps=");
            number(contexts.steps, 10);
            print("\r\n");
        }
        power_off();
    }
    if (!serial) {
        static const char ready[] = "Hanza HVMM ready";
        show_message(&info->display, ready, sizeof(ready) - 1);
        power_off();
    }

    report_hvmm(&report, info, memory.free);
    report_irq(irq);
    report_context(&contexts, memory.free);
    print("Press Enter to shut down.\r\n");
    for (;;) {
        char c = serial_getc();
        if (c == '\r' || c == '\n')
            power_off();
    }
}
