#include "display.h"

// Early ARM64 handoff only. Use the inherited mappings, never touch devices.
_Noreturn void kernel_entry(const struct boot_info *info)
{
    uint64_t daif;
    __asm__ volatile("mrs %0, daif" : "=r"(daif));
    if (info && (daif & 0x3c0) == 0x3c0 && valid_framebuffer(&info->display)) {
        const struct framebuffer *fb = &info->display;
        static const char message[] = "Hanza kernel entered / Apple Silicon";
        show_message(fb, message, sizeof(message) - 1);

        // Publish the visible rows to PoC even with a cacheable scanout buffer.
        uint64_t ctr;
        __asm__ volatile("mrs %0, ctr_el0" : "=r"(ctr));
        size_t line = 4u << ((ctr >> 16) & 15);
        uintptr_t first = (uintptr_t)fb->pixels;
        uintptr_t end = first + (size_t)fb->stride * fb->height * sizeof(uint32_t);
        for (uintptr_t p = first & ~(line - 1); p < end; p += line)
            __asm__ volatile("dc cvac, %0" :: "r"(p) : "memory");
        __asm__ volatile("dsb sy" ::: "memory");
    }
    __asm__ volatile("msr daifset, #0xf\n"
                     ".globl smoke_halt\n"
                     "smoke_halt: wfi\n"
                     "b smoke_halt" ::: "memory");
    __builtin_unreachable();
}
