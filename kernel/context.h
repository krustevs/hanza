#ifndef HANZA_CONTEXT_H
#define HANZA_CONTEXT_H

#include <stdbool.h>
#include <stdint.h>

// Private handoff between the boot probe and arch/*_context.S. Only the
// integer registers preserved across a call fit this contract.
struct context {
    uintptr_t sp, pc;
#if defined(__aarch64__)
    uint64_t saved[11]; // x19..x29
#elif defined(__x86_64__)
    uint64_t saved[6];  // rbx, rbp, r12..r15
#endif
};

#define CONTEXT_ROUNDS 4
struct context_report {
    struct context cpu[3]; // Boot, A, B. Lives on the original kernel stack.
    uintptr_t stacks, local[3];
    char order[2 * CONTEXT_ROUNDS + 1];
    unsigned steps;
    bool complete;
};

bool context_test(struct context_report *r, uintptr_t stacks);

#endif
