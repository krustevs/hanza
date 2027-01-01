#include "efi.h"

EFI_STATUS efi_main(EFI_HANDLE image, EFI_SYSTEM_TABLE *system_table)
{
    (void)image;
    EFI_SIMPLE_TEXT_OUTPUT_PROTOCOL *console = system_table->ConOut;
    CHAR16 greeting[] = u"Hanza\r\nHello from ARM64 UEFI!\r\n";

    return console->OutputString(console, greeting);
}
