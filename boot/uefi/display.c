#include "loader.h"
#ifdef HANZA_APPLE_SMOKE
#include "apple.h"
#endif

// A graphical guest has no serial terminal. Read Enter while the firmware
// still owns its keyboard, and copy only the linear framebuffer description.
EFI_STATUS prepare_display(EFI_SYSTEM_TABLE *system, struct framebuffer *display)
{
    EFI_GUID graphics = {0x9042a9de, 0x23dc, 0x4a38,
                         {0x96, 0xfb, 0x7a, 0xde, 0xd0, 0x80, 0x51, 0x6a}};
    EFI_BOOT_SERVICES *boot = system->BootServices;
    void *interface;
    *display = (struct framebuffer){0};
    EFI_STATUS status = boot->LocateProtocol(&graphics, NULL, &interface);
#ifdef HANZA_APPLE_SMOKE
    if (status == EFI_NOT_FOUND)
        system->ConOut->OutputString(system->ConOut, u"Apple Silicon requires GOP\r\n");
#else
    if (status == EFI_NOT_FOUND)
        return 0; // Headless: the kernel will poll its serial port.
#endif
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
#ifdef HANZA_APPLE_SMOKE
    // Exact X2R10G10B10 also has blue in the low bits. The smoke renderer
    // uses only bits shared by both layouts, leaving reserved bits clear.
    if (info->PixelFormat == 2 && smoke_rgb10(info->PixelInformation))
        display->bgr = 1;
#endif
    if (!valid_framebuffer(display))
        return EFI_LOAD_ERROR;

    EFI_SIMPLE_TEXT_INPUT_PROTOCOL *input = system->ConIn;
    EFI_SIMPLE_TEXT_OUTPUT_PROTOCOL *console = system->ConOut;
    if (!input || !input->Reset || !input->ReadKeyStroke || !input->WaitForKey)
        return EFI_LOAD_ERROR;
    status = input->Reset(input, 0);
    if (status)
        return status;
#ifdef HANZA_APPLE_SMOKE
    status = console->OutputString(console, u"GOP ready. Kernel will halt without poweroff.\r\n"
                                            u"Press Enter for final checks and ExitBootServices.\r\n");
    if (status)
        return status;
#else
    console->OutputString(console, u"Press Enter to start the kernel.\r\n"
                                   u"On success the guest will shut down after 8 seconds.\r\n");
#endif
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
