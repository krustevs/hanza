#ifndef HANZA_EXCEPTION_H
#define HANZA_EXCEPTION_H

#include "boot.h"
#include <stdbool.h>

// Private to the current single-CPU probes. The return frame stays in arch/.
enum probe { NONE, READ_ABSENT, WRITE_PROTECTED, BREAKPOINT };
struct exception {
    const char *arch, *reason;
    uint64_t code, detail; // ARM EC + ESR, or x86 vector + optional error code.
    uintptr_t pc, sp, address;
    uint64_t status;
    bool has_detail, has_address;
};

void exception_init(void *page, const struct boot_info *info);
bool exception_probe(enum probe test, uintptr_t address);
void exception_dispatch(const struct exception *event, enum probe site, uintptr_t operand);
_Noreturn void exception_halt(void);

// Only exception_probe arms recovery. Direct calls are used by the accident image.
__attribute__((visibility("hidden"))) bool probe_absent(uintptr_t address);
__attribute__((visibility("hidden"))) bool probe_readonly(uintptr_t address);
__attribute__((visibility("hidden"))) bool probe_breakpoint(void);

#endif
