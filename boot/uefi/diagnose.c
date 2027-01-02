#include "preflight.h"

// Separate PE entry. Neither the exit path nor the assembly trampoline is linked.
EFI_STATUS efi_main(EFI_HANDLE image, EFI_SYSTEM_TABLE *system)
{
    struct loader_state p;
    EFI_STATUS status = apple_prepare(image, system, &p, true);
    return release_image(system->BootServices, &p, status);
}
