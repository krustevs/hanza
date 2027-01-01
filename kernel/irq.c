#include "irq.h"
#include "exception.h"
#include "mmu.h"

__attribute__((visibility("hidden"))) extern const char irq_begin[], irq_end[];

static uint64_t elapsed(volatile struct irq_state *s)
{
    return (irq_time() - s->start) & s->clock.mask;
}

void irq_spurious(void)
{
    volatile struct irq_state *s = current_irq();
    if (!s || ++s->spurious > 3)
        exception_halt();
}

// Called only after hardware acknowledgement. Never print or enable IRQs here.
bool irq_tick(const struct exception *e, uint64_t progress, uint32_t *next)
{
    volatile struct irq_state *s = current_irq();
    uintptr_t root = mmu_root();
    if (!s || !s->running || e->code != s->clock.id || s->count >= IRQ_SAMPLES ||
        e->pc < (uintptr_t)irq_begin || e->pc >= (uintptr_t)irq_end ||
        e->sp >= root || root - e->sp > STACK_PAGES * PAGE_BYTES)
        return false;

    unsigned i = s->count;
    volatile struct irq_sample *sample = &s->samples[i];
    sample->id = e->code;
    sample->elapsed = elapsed(s);
    sample->progress = progress;
    sample->pc = e->pc;
    sample->sp = e->sp;
    sample->status = e->status;
    s->count = i + 1;
    s->running = s->count < IRQ_SAMPLES;
    *next = s->running ? s->clock.reload : 0;
    return true;
}

// The work loop advances a register by 65536 with IRQs enabled. Only the
// vector can advance count. Use the reference clock solely for test bounds.
static bool exercise(volatile struct irq_state *s, bool active)
{
    uint64_t progress = 0;
    uint64_t limit = active ? s->clock.hz : 2 * (uint64_t)s->clock.hz / IRQ_RATE;
    do {
        if (!irq_work(progress))
            return false;
        progress += 65536;
        if (active && !s->running)
            return true;
    } while (elapsed(s) < limit);
    return !active;
}

const volatile struct irq_state *irq_test(void)
{
    volatile struct irq_state *s = current_irq();
    struct irq_clock clock;
    if (!s || s->count || !irq_init(&clock))
        return NULL;
    s->clock = clock;

    // First expire with the source masked but the CPU receptive.
    s->start = irq_time();
    timer_start(clock.reload, true);
    bool quiet = exercise(s, false) && timer_masked_expired() && !s->count;
    s->masked = elapsed(s);
    timer_stop();
    if (!quiet || !timer_stopped())
        return NULL;

    s->start = irq_time();
    s->running = true;
    timer_start(clock.reload, false);
    if (!exercise(s, true) || s->count != IRQ_SAMPLES || !timer_stopped()) {
        timer_stop();
        return NULL;
    }

    // The last handler stopped the source. Reopen CPU delivery for two
    // more periods to catch a stale request, missing EOI or unwanted reload.
    s->start = irq_time();
    if (!exercise(s, false) || !timer_stopped() || s->count != IRQ_SAMPLES)
        return NULL;
    s->stopped = elapsed(s);
    // Reject bursts, allowing late delivery and uneven individual gaps.
    for (unsigned i = 0; i < IRQ_SAMPLES; i++) {
        const volatile struct irq_sample *sample = &s->samples[i];
        if (sample->elapsed > clock.hz ||
            sample->elapsed * 4 * IRQ_RATE < (uint64_t)clock.hz * 3 * (i + 1) ||
            (i && (sample->progress <= s->samples[i - 1].progress ||
                   sample->elapsed <= s->samples[i - 1].elapsed)))
            return NULL;
    }
    return s;
}
