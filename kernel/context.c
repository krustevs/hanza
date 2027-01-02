#include "context.h"
#include "exception.h"
#include "irq.h"
#include "mmu.h"

_Static_assert(offsetof(struct context, pc) == 8 && offsetof(struct context, saved) == 16,
               "Keep in sync with arch context switches");

__attribute__((visibility("hidden"))) extern const char context_start[], resume_boot[],
    resume_a[], resume_b[];
extern bool context_probe(struct context *from, const struct context *to, uint64_t seed);
extern bool context_masked(void);

#define STEP (1ULL << 32)
#define GUARD 0xcafe5afeabbac000ULL

// Low word selects the call site. The upper half changes on every turn.
static uint64_t seed(unsigned id, unsigned turn)
{
    return 0xace0000000000000ULL + ((uint64_t)id << 48) + STEP * turn + id;
}

static uintptr_t page(const struct context_report *r, unsigned id)
{
    return r->stacks + (id - 1) * PAGE_BYTES;
}

static bool intact(const struct context_report *r)
{
    for (unsigned id = 1; id <= 2; id++) {
        const volatile uint64_t *p = (void *)page(r, id);
        if (p[0] != GUARD + id || p[PAGE_BYTES / 8 - 1] != ~(GUARD + id))
            return false;
    }
    return context_masked() && timer_stopped();
}

// Validate a suspended probe before using its continuation. The first
// two words of the still-live assembly frame are its own SP and seed.
static bool suspended(const struct context_report *r, unsigned id, unsigned turn)
{
    const struct context *c = &r->cpu[id];
    uintptr_t high = id ? page(r, id) + PAGE_BYTES - 16 : mmu_root();
    uintptr_t low = id ? page(r, id) + 16 : high - STACK_PAGES * PAGE_BYTES;
    const char *pc = id == 0 ? resume_boot : id == 1 ? resume_a : resume_b;
    if (c->pc != (uintptr_t)pc || c->sp % 16 || c->sp < low || c->sp > high - 16 ||
        r->local[id] % 8 || r->local[id] < c->sp + 16 || r->local[id] > high - 8)
        return false;
    const volatile uint64_t *frame = (void *)c->sp;
    uint64_t expected = seed(id, turn);
    for (unsigned i = 0; i < sizeof(c->saved) / sizeof(*c->saved); i++)
        if (c->saved[i] != expected + i)
            return false;
    return frame[0] == c->sp && frame[1] == expected &&
           *(volatile uint64_t *)r->local[id] == expected;
}

static bool fresh(const struct context_report *r, unsigned id)
{
    const struct context *c = &r->cpu[id];
    return c->sp == page(r, id) + PAGE_BYTES - 16 && c->pc == (uintptr_t)context_start &&
           c->saved[0] == (uintptr_t)r && c->saved[1] == id;
}

// Entered once per stack by the architecture trampoline. Only B may finish
// the last pair. A stays parked, then both frames retire on return to boot.
_Noreturn void context_task(struct context_report *r, unsigned id)
{
    if (id != 1 && id != 2)
        exception_halt();
    unsigned peer = 3 - id;
    volatile uint64_t local = seed(id, 0);
    r->local[id] = (uintptr_t)&local;
    for (unsigned n = 1; n <= CONTEXT_ROUNDS; n++) {
        if (!intact(r) || local != seed(id, n - 1) ||
            r->steps != 2 * (n - 1) + id - 1)
            break;
        // A sees B's previous turn. B sees A's current turn.
        unsigned peer_turn = id == 1 ? n - 1 : n;
        if (peer_turn ? !suspended(r, peer, peer_turn) : !fresh(r, peer))
            break;
        local += STEP;
        r->order[r->steps++] = id == 1 ? 'A' : 'B';
        if (r->steps == 2 * CONTEXT_ROUNDS) {
            r->complete = true;
            break;
        }
#ifdef HANZA_CONTEXT_FAULT
        // Disposable QEMU image only. Corrupt x24/r15 after the preflight
        // so only the resumed assembly probe can catch this restore.
        if (id == 2 && n == 2)
            r->cpu[peer].saved[5] ^= 1ULL << 63;
#endif
        if (!context_probe(&r->cpu[id], &r->cpu[peer], local))
            break;
    }

    if (suspended(r, 0, 0) && context_masked())
        context_probe(&r->cpu[id], &r->cpu[0], local);
    exception_halt(); // Invalid boot frame or attempted restart of a retired task.
}

bool context_test(struct context_report *r, uintptr_t stacks)
{
    r->steps = 0;
    uintptr_t root = mmu_root();
    const volatile struct irq_state *irq = current_irq();
    if (!irq || irq->running || irq->count != IRQ_SAMPLES || !context_masked() ||
        !timer_stopped() || stacks % PAGE_BYTES || stacks < root + 2 * PAGE_BYTES ||
        stacks > root + (POOL_PAGES - 2) * PAGE_BYTES)
        return false;
    volatile uint64_t local = seed(0, 0);
    r->local[0] = (uintptr_t)&local;
    r->stacks = stacks;
    r->complete = false;
    for (unsigned id = 1; id <= 2; id++) {
        volatile uint64_t *p = (void *)page(r, id);
        p[0] = GUARD + id;
        p[PAGE_BYTES / 8 - 1] = ~(GUARD + id);
        struct context *c = &r->cpu[id];
        c->sp = page(r, id) + PAGE_BYTES - 16;
        c->pc = (uintptr_t)context_start;
        c->saved[0] = (uintptr_t)r;
        c->saved[1] = id;
        for (unsigned i = 2; i < sizeof(c->saved) / sizeof(*c->saved); i++)
            c->saved[i] = 0;
    }

    if (!fresh(r, 1) || !intact(r) || !context_probe(&r->cpu[0], &r->cpu[1], local) ||
        !r->complete || r->steps != 2 * CONTEXT_ROUNDS || local != seed(0, 0) ||
        !intact(r) || mmu_root() != root || current_irq() != irq || irq->running ||
        irq->count != IRQ_SAMPLES || !suspended(r, 1, CONTEXT_ROUNDS) ||
        !suspended(r, 2, CONTEXT_ROUNDS))
        return false;
    r->order[r->steps] = 0;
    return true;
}
