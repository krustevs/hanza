#include "efi.h"

EFI_STATUS efi_main(EFI_HANDLE image, EFI_SYSTEM_TABLE *system_table)
{
    (void)image;
    EFI_BOOT_SERVICES *boot = system_table->BootServices;
    EFI_SIMPLE_TEXT_INPUT_PROTOCOL *input = system_table->ConIn;
    EFI_SIMPLE_TEXT_OUTPUT_PROTOCOL *console = system_table->ConOut;
    CHAR16 greeting[] = u"\r\nHanza\r\nHello from ARM64 UEFI!\r\n"
                        u"\r\nPress Enter to shut down.\r\n";

    // The boot manager arms a watchdog before starting an EFI application.
    EFI_STATUS status = boot->SetWatchdogTimer(0, 0, 0, NULL);
    if (status != 0)
        return status;

    input->Reset(input, 0);
    console->ClearScreen(console);
    status = console->OutputString(console, greeting);
    if (status != 0)
        return status;

    for (;;) {
        size_t index;
        EFI_INPUT_KEY key;
        status = boot->WaitForEvent(1, &input->WaitForKey, &index);
        if (status != 0)
            return status;
        status = input->ReadKeyStroke(input, &key);
        if (status == EFI_NOT_READY)
            continue;
        if (status != 0)
            return status;
        if (key.UnicodeChar == '\r' || key.UnicodeChar == '\n') {
            system_table->RuntimeServices->ResetSystem(EfiResetShutdown, 0, 0, NULL);
            return 0;
        }
    }
}
