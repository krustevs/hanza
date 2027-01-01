#ifndef HANZA_LOADER_H
#define HANZA_LOADER_H

#include "boot.h"
#include "efi.h"

#if defined(_M_ARM64)
#define HANZA_ARCH u"ARM64"
#define ELF_MACHINE 183
#elif defined(_M_X64)
#define HANZA_ARCH u"x86-64"
#define ELF_MACHINE 62
#else
#error Unsupported UEFI target
#endif

struct kernel_image {
    uint64_t base;
    size_t pages;
    uintptr_t entry;
};

// Loader allocations must be usable as pointers under the inherited mappings.
static inline bool valid_pages(uint64_t base, size_t pages)
{
    return base && !(base % EFI_PAGE_SIZE) && pages &&
           pages <= (UINT64_MAX - base) / EFI_PAGE_SIZE;
}

EFI_STATUS prepare_display(EFI_SYSTEM_TABLE *system, struct framebuffer *display);
EFI_STATUS load_kernel(EFI_BOOT_SERVICES *boot, EFI_HANDLE image, struct kernel_image *kernel);
_Noreturn void enter_kernel(const struct boot_info *info, uintptr_t stack_top,
                            uintptr_t entry, uintptr_t begin, uintptr_t end);

#endif
