#ifndef HANZA_EFI_H
#define HANZA_EFI_H

#include <stddef.h>
#include <stdint.h>
#include "memory_map.h"

typedef uintptr_t EFI_STATUS;
typedef void *EFI_HANDLE;
typedef void *EFI_EVENT;
typedef uint16_t CHAR16;

#define EFI_ERROR_CODE(n) ((EFI_STATUS)(1ULL << 63) | (n))
#define EFI_LOAD_ERROR EFI_ERROR_CODE(1)
#define EFI_INVALID_PARAMETER EFI_ERROR_CODE(2)
#define EFI_UNSUPPORTED EFI_ERROR_CODE(3)
#define EFI_BUFFER_TOO_SMALL EFI_ERROR_CODE(5)
#define EFI_NOT_READY EFI_ERROR_CODE(6)
#define EFI_OUT_OF_RESOURCES EFI_ERROR_CODE(9)
#define EFI_NOT_FOUND EFI_ERROR_CODE(14)
#define EFI_ABORTED EFI_ERROR_CODE(21)

enum { AllocateAnyPages = 0 };

// The Windows targets use the UEFI calling convention for both the entry
// point and firmware services, including Microsoft x64 on x86-64.
#ifndef _WIN64
#error Build with the 64-bit Windows target for the UEFI ABI
#endif

// Partial UEFI tables. Unused slots preserve the 64-bit layout.
typedef struct {
    uint32_t a;
    uint16_t b, c;
    uint8_t d[8];
} EFI_GUID;

typedef struct {
    EFI_GUID VendorGuid;
    void *VendorTable;
} EFI_CONFIGURATION_TABLE;

#define FDT_GUID {0xb1b621d5, 0xf19c, 0x41a5, {0x83, 0x0b, 0xd9, 0x15, 0x2c, 0x69, 0xaa, 0xe0}}
#define GOP_GUID {0x9042a9de, 0x23dc, 0x4a38, {0x96, 0xfb, 0x7a, 0xde, 0xd0, 0x80, 0x51, 0x6a}}

typedef struct {
    uint32_t Revision;
    EFI_HANDLE ParentHandle;
    void *SystemTable;
    EFI_HANDLE DeviceHandle;
} EFI_LOADED_IMAGE_PROTOCOL;

typedef struct EFI_FILE_PROTOCOL EFI_FILE_PROTOCOL;
struct EFI_FILE_PROTOCOL {
    uint64_t Revision;
    EFI_STATUS (*Open)(EFI_FILE_PROTOCOL *self, EFI_FILE_PROTOCOL **file,
                       CHAR16 *name, uint64_t mode, uint64_t attributes);
    EFI_STATUS (*Close)(EFI_FILE_PROTOCOL *self);
    void *Delete;
    EFI_STATUS (*Read)(EFI_FILE_PROTOCOL *self, size_t *size, void *buffer);
    void *Write, *GetPosition;
    EFI_STATUS (*SetPosition)(EFI_FILE_PROTOCOL *self, uint64_t position);
};

typedef struct EFI_SIMPLE_FILE_SYSTEM_PROTOCOL EFI_SIMPLE_FILE_SYSTEM_PROTOCOL;
struct EFI_SIMPLE_FILE_SYSTEM_PROTOCOL {
    uint64_t Revision;
    EFI_STATUS (*OpenVolume)(EFI_SIMPLE_FILE_SYSTEM_PROTOCOL *self, EFI_FILE_PROTOCOL **root);
};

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
    uint32_t Version, HorizontalResolution, VerticalResolution, PixelFormat;
    uint32_t PixelInformation[4];
    uint32_t PixelsPerScanLine;
} EFI_GRAPHICS_OUTPUT_MODE_INFORMATION;

typedef struct {
    uint32_t MaxMode, Mode;
    EFI_GRAPHICS_OUTPUT_MODE_INFORMATION *Info;
    size_t SizeOfInfo;
    uint64_t FrameBufferBase;
    size_t FrameBufferSize;
} EFI_GRAPHICS_OUTPUT_PROTOCOL_MODE;

typedef struct {
    void *QueryMode, *SetMode, *Blt;
    EFI_GRAPHICS_OUTPUT_PROTOCOL_MODE *Mode;
} EFI_GRAPHICS_OUTPUT_PROTOCOL;

typedef struct {
    uint64_t Signature;
    uint32_t Revision;
    uint32_t HeaderSize;
    uint32_t CRC32;
    uint32_t Reserved;
} EFI_TABLE_HEADER;

typedef struct {
    EFI_TABLE_HEADER Hdr;
    void *RaiseTPL, *RestoreTPL;
    EFI_STATUS (*AllocatePages)(uint32_t type, uint32_t memory_type, size_t count,
                                uint64_t *address);
    EFI_STATUS (*FreePages)(uint64_t address, size_t count);
    EFI_STATUS (*GetMemoryMap)(size_t *size, void *map, size_t *key,
                               size_t *descriptor_size, uint32_t *version);
    EFI_STATUS (*AllocatePool)(uint32_t type, size_t size, void **buffer);
    EFI_STATUS (*FreePool)(void *buffer);
    void *CreateEvent, *SetTimer;
    EFI_STATUS (*WaitForEvent)(size_t count, EFI_EVENT *events, size_t *index);
    void *SignalEventThroughReinstallProtocolInterface[6];
    EFI_STATUS (*HandleProtocol)(EFI_HANDLE handle, EFI_GUID *guid, void **interface);
    void *ReservedThroughInstallConfigurationTable[5];
    EFI_STATUS (*LoadImage)(uint8_t policy, EFI_HANDLE parent, void *path, void *source,
                            size_t bytes, EFI_HANDLE *image);
    EFI_STATUS (*StartImage)(EFI_HANDLE image, size_t *size, CHAR16 **data);
    void *Exit, *UnloadImage;
    EFI_STATUS (*ExitBootServices)(EFI_HANDLE image, size_t key);
    void *GetNextMonotonicCount, *Stall;
    EFI_STATUS (*SetWatchdogTimer)(size_t timeout, uint64_t code,
                                   size_t data_size, CHAR16 *data);
    void *ConnectController, *DisconnectController;
    EFI_STATUS (*OpenProtocol)(EFI_HANDLE handle, EFI_GUID *guid, void **interface,
                               EFI_HANDLE agent, EFI_HANDLE controller, uint32_t attributes);
    EFI_STATUS (*CloseProtocol)(EFI_HANDLE handle, EFI_GUID *guid, EFI_HANDLE agent,
                                EFI_HANDLE controller);
    void *OpenProtocolInformation, *ProtocolsPerHandle, *LocateHandleBuffer;
    EFI_STATUS (*LocateProtocol)(EFI_GUID *guid, void *registration, void **interface);
    void *InstallMultipleProtocolInterfaces, *UninstallMultipleProtocolInterfaces;
    EFI_STATUS (*CalculateCrc32)(void *data, size_t size, uint32_t *crc);
} EFI_BOOT_SERVICES;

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
    void *RuntimeServices;
    EFI_BOOT_SERVICES *BootServices;
    size_t NumberOfTableEntries;
    EFI_CONFIGURATION_TABLE *ConfigurationTable;
} EFI_SYSTEM_TABLE;

#define CHECK_OFFSET(type, field, offset) \
    _Static_assert(offsetof(type, field) == offset, #type "." #field " offset")
CHECK_OFFSET(EFI_LOADED_IMAGE_PROTOCOL, DeviceHandle, 24);
CHECK_OFFSET(EFI_SIMPLE_FILE_SYSTEM_PROTOCOL, OpenVolume, 8);
CHECK_OFFSET(EFI_FILE_PROTOCOL, Read, 32);
CHECK_OFFSET(EFI_FILE_PROTOCOL, SetPosition, 56);
CHECK_OFFSET(EFI_GRAPHICS_OUTPUT_PROTOCOL, Mode, 24);
CHECK_OFFSET(EFI_GRAPHICS_OUTPUT_PROTOCOL_MODE, FrameBufferBase, 24);
CHECK_OFFSET(EFI_GRAPHICS_OUTPUT_MODE_INFORMATION, PixelsPerScanLine, 32);
CHECK_OFFSET(EFI_SYSTEM_TABLE, ConIn, 48);
CHECK_OFFSET(EFI_SYSTEM_TABLE, ConOut, 64);
CHECK_OFFSET(EFI_SYSTEM_TABLE, BootServices, 96);
CHECK_OFFSET(EFI_SIMPLE_TEXT_INPUT_PROTOCOL, WaitForKey, 16);
CHECK_OFFSET(EFI_SIMPLE_TEXT_OUTPUT_PROTOCOL, OutputString, 8);
CHECK_OFFSET(EFI_SIMPLE_TEXT_OUTPUT_PROTOCOL, ClearScreen, 48);
CHECK_OFFSET(EFI_BOOT_SERVICES, AllocatePages, 40);
CHECK_OFFSET(EFI_BOOT_SERVICES, GetMemoryMap, 56);
CHECK_OFFSET(EFI_BOOT_SERVICES, AllocatePool, 64);
CHECK_OFFSET(EFI_BOOT_SERVICES, WaitForEvent, 96);
CHECK_OFFSET(EFI_BOOT_SERVICES, HandleProtocol, 152);
CHECK_OFFSET(EFI_SYSTEM_TABLE, ConfigurationTable, 112);
CHECK_OFFSET(EFI_BOOT_SERVICES, LoadImage, 200);
CHECK_OFFSET(EFI_BOOT_SERVICES, StartImage, 208);
CHECK_OFFSET(EFI_BOOT_SERVICES, ExitBootServices, 232);
CHECK_OFFSET(EFI_BOOT_SERVICES, OpenProtocol, 280);
CHECK_OFFSET(EFI_BOOT_SERVICES, CloseProtocol, 288);
CHECK_OFFSET(EFI_BOOT_SERVICES, SetWatchdogTimer, 256);
CHECK_OFFSET(EFI_BOOT_SERVICES, LocateProtocol, 320);
CHECK_OFFSET(EFI_BOOT_SERVICES, CalculateCrc32, 344);

#endif
