#include "apple.h"

#define READ(reg) ({ uint64_t v; __asm__ volatile("mrs %0, " #reg : "=r"(v)); v; })

struct cpu_state smoke_cpu_state(void)
{
    unsigned el = READ(CurrentEL) >> 2;
    if (el != 1 && el != 2)
        return (struct cpu_state){.el = el};
    bool e2h = el == 2 && (READ(hcr_el2) & (1ULL << 34));
    uint64_t tcr = el == 1 ? READ(tcr_el1) : READ(tcr_el2);
    uint64_t sctlr = el == 1 ? READ(sctlr_el1) : READ(sctlr_el2);
    static const unsigned granules[] = {4, 64, 16, 0};
    return (struct cpu_state){el, granules[(tcr >> 14) & 3], sctlr & 1,
        smoke_cpu(el, READ(SPSel), sctlr, tcr, e2h, READ(id_aa64mmfr0_el1))};
}

unsigned smoke_level(void)
{
    struct cpu_state cpu = smoke_cpu_state();
    return cpu.ok ? cpu.el : 0;
}

static uint64_t translate(unsigned el, uintptr_t page, bool write)
{
    if (el == 1) {
        if (write)
            __asm__ volatile("at s1e1w, %0" :: "r"(page) : "memory");
        else
            __asm__ volatile("at s1e1r, %0" :: "r"(page) : "memory");
    } else {
        if (write)
            __asm__ volatile("at s1e2w, %0" :: "r"(page) : "memory");
        else
            __asm__ volatile("at s1e2r, %0" :: "r"(page) : "memory");
    }
    __asm__ volatile("isb" ::: "memory");
    return READ(par_el1);
}

enum purpose { CODE, STACK, VIDEO, METADATA };

static bool mapped(unsigned el, uintptr_t start, size_t bytes, enum purpose use)
{
    if (!start || !bytes || start >= (1ULL << 48) || bytes > (1ULL << 48) - start)
        return false;
    bool wxn = (el == 1 ? READ(sctlr_el1) : READ(sctlr_el2)) & (1u << 19);
    for (uintptr_t a = start - start % EFI_PAGE_SIZE; a < start + bytes; a += EFI_PAGE_SIZE) {
        if (!smoke_translation(a, translate(el, a, use == STACK || use == VIDEO), use == VIDEO))
            return false;
        if (use == CODE && wxn && !(translate(el, a, true) & 1))
            return false; // Writable implies execute-never in this regime.
    }
    return true;
}

const char *smoke_access(const struct efi_memory_map *map, unsigned el, const void *p,
                         size_t size, size_t alignment, bool protocol)
{
    if (!p || (uintptr_t)p % alignment)
        return "null/align";
    if (!smoke_ram(map, (uintptr_t)p, size, protocol))
        return "EFI-RAM";
    if (!el || !mapped(el, (uintptr_t)p, size, METADATA))
        return "AT-read";
    return NULL;
}

const char *smoke_mapping_error(const struct boot_info *info, unsigned el)
{
    if (!el || smoke_level() != el)
        return "CPU";
    const struct framebuffer *fb = &info->display;
    if (!valid_framebuffer(fb) || fb->bytes > 64 * 1024 * 1024)
        return "mode";
    if (!mapped(el, info->image_base, info->image_bytes, CODE))
        return "AT-code/WXN";
    if (!mapped(el, (uintptr_t)info, EFI_PAGE_SIZE + info->stack_bytes, STACK))
        return "AT-stack";
    if (!mapped(el, (uintptr_t)fb->pixels, fb->bytes, VIDEO))
        return "AT-video";
    return NULL;
}

bool smoke_mappings(const struct boot_info *info, unsigned el)
{
    return !smoke_mapping_error(info, el);
}
