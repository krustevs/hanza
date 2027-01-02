#ifndef HANZA_APPLE_PREFLIGHT_H
#define HANZA_APPLE_PREFLIGHT_H

#include "memory_map.h"
#include "fdt.h"

// Hanza keeps the current translation regime. Support the UEFI 4 KiB
// TTBR0 subset only, including the EL2 host (E2H) register layout.
static inline bool smoke_cpu(unsigned el, uint64_t spsel, uint64_t sctlr,
                             uint64_t tcr, bool e2h, uint64_t mmfr0)
{
    unsigned t0sz = tcr & 63;
    unsigned tg0 = (tcr >> 14) & 3;
    bool host = el == 1 || e2h;
    unsigned ips = (tcr >> (host ? 32 : 16)) & 7;
    unsigned tbi = (tcr >> (host ? 37 : 20)) & 1;
    unsigned pa = mmfr0 & 15;
    // SCTLR: M, C, I on, A and EE off. Never accept disabled TTBR0 walks.
    return (el == 1 || el == 2) && spsel == 1 && (sctlr & 0x1007) == 0x1005 &&
           !(sctlr & (1u << 25)) && !(host && (tcr & (1u << 7))) &&
           !tg0 && !tbi && t0sz >= 16 && t0sz <= 32 &&
           ips <= 5 && ips <= pa && pa <= 6 && ((mmfr0 >> 28) & 15) <= 1;
}

static inline bool smoke_translation(uint64_t page, uint64_t par, bool video)
{
    // PAR_EL1.F, PA[51:12], normal WB or (video only) non-cacheable RAM.
    return !(par & 1) && (par & 0x000ffffffffff000ULL) == page &&
           ((par >> 56) == 0xff || (video && (par >> 56) == 0x44));
}

static inline bool smoke_rgb10(const uint32_t mask[4])
{
    return mask[0] == 0x3ff00000 && mask[1] == 0x000ffc00 &&
           mask[2] == 0x000003ff && mask[3] == 0xc0000000;
}

struct cpu_state {
    unsigned el, granule;
    bool mmu, ok;
};

struct cpu_state smoke_cpu_state(void);
unsigned smoke_level(void);
const char *smoke_access(const struct efi_memory_map *map, unsigned el, const void *p,
                         size_t size, size_t alignment, bool protocol);
bool smoke_ram(const struct efi_memory_map *map, uintptr_t start, size_t bytes, bool protocol);
bool smoke_layout(const struct tree *t, const struct framebuffer *fb);
bool smoke_bounds(const struct framebuffer *fb);
struct coverage {
    uint64_t overlap, reserved;
    unsigned hits;
    bool wrong_type, protected;
};

bool smoke_coverage(const struct efi_memory_map *map, const struct framebuffer *fb,
                    struct coverage *coverage);
bool smoke_loader_map(const struct efi_memory_map *map, const struct boot_info *info);
const char *smoke_mapping_error(const struct boot_info *info, unsigned el);
bool smoke_mappings(const struct boot_info *info, unsigned el);
void smoke_vectors(void);
_Noreturn void smoke_stop(void);

#endif
