#include "loader.h"

// A graphical guest has no serial terminal. Read Enter while the firmware
// still owns its keyboard, and copy only the linear framebuffer description.
EFI_STATUS prepare_display(EFI_SYSTEM_TABLE *system, struct framebuffer *display)
{
    EFI_GUID graphics = GOP_GUID;
    EFI_BOOT_SERVICES *boot = system->BootServices;
    void *interface;
    *display = (struct framebuffer){0};
    EFI_STATUS status = boot->LocateProtocol(&graphics, NULL, &interface);
    if (status == EFI_NOT_FOUND)
        return 0; // Headless: the kernel will poll its serial port.
    if (status)
        return status;

    EFI_GRAPHICS_OUTPUT_PROTOCOL *gop = interface;
    EFI_GRAPHICS_OUTPUT_PROTOCOL_MODE *mode = gop ? gop->Mode : NULL;
    if (!mode || !mode->Info || mode->Mode >= mode->MaxMode ||
        mode->SizeOfInfo < sizeof(*mode->Info))
        return EFI_LOAD_ERROR;
    EFI_GRAPHICS_OUTPUT_MODE_INFORMATION *info = mode->Info;
    if (info->Version != 0)
        return EFI_LOAD_ERROR;
    // GOP 0 is RGBx and 1 is BGRx, in increasing byte order.
    display->pixels = (volatile uint32_t *)mode->FrameBufferBase;
    display->bytes = mode->FrameBufferSize;
    display->width = info->HorizontalResolution;
    display->height = info->VerticalResolution;
    display->stride = info->PixelsPerScanLine;
    display->bgr = info->PixelFormat;
    if (!valid_framebuffer(display))
        return EFI_LOAD_ERROR;

    EFI_SIMPLE_TEXT_INPUT_PROTOCOL *input = system->ConIn;
    EFI_SIMPLE_TEXT_OUTPUT_PROTOCOL *console = system->ConOut;
    if (!input || !input->Reset || !input->ReadKeyStroke || !input->WaitForKey)
        return EFI_LOAD_ERROR;
    status = input->Reset(input, 0);
    if (status)
        return status;
    console->OutputString(console, u"Press Enter to start the kernel.\r\n"
                                   u"On success the guest will shut down after 8 seconds.\r\n");
    for (;;) {
        size_t index;
        EFI_INPUT_KEY key;
        status = boot->WaitForEvent(1, &input->WaitForKey, &index);
        if (status)
            return status;
        status = input->ReadKeyStroke(input, &key);
        if (status == EFI_NOT_READY)
            continue;
        if (status)
            return status;
        if (key.UnicodeChar == '\r' || key.UnicodeChar == '\n')
            return 0;
    }
}
