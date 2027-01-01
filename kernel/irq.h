#ifndef HANZA_IRQ_H
#define HANZA_IRQ_H

#include <stdbool.h>
#include <stdint.h>

// Private boot experiment. Only the interrupted CPU writes these samples.
#define IRQ_SAMPLES 8
#define IRQ_RATE 100u
struct irq_clock {
    const char *source;
    uint32_t id, hz, reload;
    uint64_t mask;
};

struct irq_sample {
    uint64_t elapsed, progress;
    uintptr_t pc, sp;
    uint64_t status;
    uint32_t id;
};

struct irq_state {
    struct irq_clock clock;
    struct irq_sample samples[IRQ_SAMPLES];
    uint64_t start, masked, stopped;
    unsigned count, spurious;
    bool running;
};

struct exception;
volatile struct irq_state *current_irq(void);
const volatile struct irq_state *irq_test(void);
bool irq_tick(const struct exception *event, uint64_t progress, uint32_t *next);
void irq_spurious(void);

// Platform timer and controller. Only irq_work opens the CPU interrupt window.
unsigned irq_pages(uintptr_t pages[3]);
bool irq_handle(struct exception *event, uint64_t progress);
bool irq_init(struct irq_clock *clock);
uint64_t irq_time(void);
void timer_start(uint32_t reload, bool masked);
bool timer_masked_expired(void);
void timer_stop(void);
bool timer_stopped(void);
bool irq_work(uint64_t progress);

#endif
