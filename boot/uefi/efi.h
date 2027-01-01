#ifndef HANZA_EFI_H
#define HANZA_EFI_H

#include <stddef.h>
#include <stdint.h>

typedef uintptr_t EFI_STATUS;
typedef void *EFI_HANDLE;
typedef void *EFI_EVENT;
typedef uint16_t CHAR16;

#define EFI_NOT_READY ((EFI_STATUS)0x8000000000000006ULL)

// Partial UEFI tables. Unused function slots preserve the ARM64 ABI.
typedef struct {
    uint16_t ScanCode;
    CHAR16 UnicodeChar;
} EFI_INPUT_KEY;

typedef struct EFI_SIMPLE_TEXT_INPUT_PROTOCOL EFI_SIMPLE_TEXT_INPUT_PROTOCOL;

struct EFI_SIMPLE_TEXT_INPUT_PROTOCOL {
    EFI_STATUS (*Reset)(EFI_SIMPLE_TEXT_INPUT_PROTOCOL *self, uint8_t extended);
    EFI_STATUS (*ReadKeyStroke)(EFI_SIMPLE_TEXT_INPUT_PROTOCOL *self, EFI_INPUT_KEY *key);
    EFI_EVENT WaitForKey;
};

typedef struct EFI_SIMPLE_TEXT_OUTPUT_PROTOCOL EFI_SIMPLE_TEXT_OUTPUT_PROTOCOL;

struct EFI_SIMPLE_TEXT_OUTPUT_PROTOCOL {
    EFI_STATUS (*Reset)(EFI_SIMPLE_TEXT_OUTPUT_PROTOCOL *self, uint8_t extended);
    EFI_STATUS (*OutputString)(EFI_SIMPLE_TEXT_OUTPUT_PROTOCOL *self, CHAR16 *text);
    void *TestString, *QueryMode, *SetMode, *SetAttribute;
    EFI_STATUS (*ClearScreen)(EFI_SIMPLE_TEXT_OUTPUT_PROTOCOL *self);
};

typedef struct {
    uint64_t Signature;
    uint32_t Revision;
    uint32_t HeaderSize;
    uint32_t CRC32;
    uint32_t Reserved;
} EFI_TABLE_HEADER;

typedef struct {
    EFI_TABLE_HEADER Hdr;
    void *RaiseTPLThroughSetTimer[9];
    EFI_STATUS (*WaitForEvent)(size_t count, EFI_EVENT *events, size_t *index);
    void *SignalEventThroughStall[19];
    EFI_STATUS (*SetWatchdogTimer)(size_t timeout, uint64_t code,
                                   size_t data_size, CHAR16 *data);
} EFI_BOOT_SERVICES;

typedef enum {
    EfiResetCold, EfiResetWarm, EfiResetShutdown, EfiResetPlatformSpecific
} EFI_RESET_TYPE;

typedef struct {
    EFI_TABLE_HEADER Hdr;
    void *GetTimeThroughGetNextHighMonotonicCount[10];
    void (*ResetSystem)(EFI_RESET_TYPE type, EFI_STATUS status,
                        size_t data_size, void *data);
} EFI_RUNTIME_SERVICES;

typedef struct {
    EFI_TABLE_HEADER Hdr;
    CHAR16 *FirmwareVendor;
    uint32_t FirmwareRevision;
    EFI_HANDLE ConsoleInHandle;
    EFI_SIMPLE_TEXT_INPUT_PROTOCOL *ConIn;
    EFI_HANDLE ConsoleOutHandle;
    EFI_SIMPLE_TEXT_OUTPUT_PROTOCOL *ConOut;
    EFI_HANDLE StandardErrorHandle;
    EFI_SIMPLE_TEXT_OUTPUT_PROTOCOL *StdErr;
    EFI_RUNTIME_SERVICES *RuntimeServices;
    EFI_BOOT_SERVICES *BootServices;
} EFI_SYSTEM_TABLE;

_Static_assert(offsetof(EFI_SYSTEM_TABLE, ConIn) == 48, "ARM64 ConIn offset");
_Static_assert(offsetof(EFI_SYSTEM_TABLE, ConOut) == 64, "ARM64 ConOut offset");
_Static_assert(offsetof(EFI_SYSTEM_TABLE, RuntimeServices) == 88, "ARM64 RuntimeServices offset");
_Static_assert(offsetof(EFI_SYSTEM_TABLE, BootServices) == 96, "ARM64 BootServices offset");
_Static_assert(offsetof(EFI_SIMPLE_TEXT_INPUT_PROTOCOL, WaitForKey) == 16,
               "ARM64 WaitForKey offset");
_Static_assert(offsetof(EFI_SIMPLE_TEXT_OUTPUT_PROTOCOL, OutputString) == 8,
               "ARM64 OutputString offset");
_Static_assert(offsetof(EFI_SIMPLE_TEXT_OUTPUT_PROTOCOL, ClearScreen) == 48,
               "ARM64 ClearScreen offset");
_Static_assert(offsetof(EFI_BOOT_SERVICES, WaitForEvent) == 96, "ARM64 WaitForEvent offset");
_Static_assert(offsetof(EFI_BOOT_SERVICES, SetWatchdogTimer) == 256,
               "ARM64 SetWatchdogTimer offset");
_Static_assert(offsetof(EFI_RUNTIME_SERVICES, ResetSystem) == 104, "ARM64 ResetSystem offset");

#endif
