// QEMU only. Start the actual PE files with a private child system table.
// No changes to the firmware's tables, console, real GOP or device state.
#include "loader.h"
#include "test_tree.h"

enum scenario {
    REPORT, MISSING, BAD_MAGIC, BAD_SIZE, BAD_PROPERTY, VERSION, INVALID_POINTER,
    SHORT_ROW, WRAPPED, MASK10, NO_OWNER, PITCH, CONFLICT, APPLE_GAP, BAD_PAD, DUPLICATE,
    FUTURE, SHORT_BLOB, PADDED_GAP, PADDED_END, NODE_PAD, ESCAPE, CHANGED, CHANGED_PAD, BOOT
};

struct observation {
    uint64_t status, exits, pages, pools, protocols, alive, reads;
};
static struct observation results[BOOT][2], *current;
static enum scenario test;
static EFI_BOOT_SERVICES *real;
static EFI_BOOT_SERVICES services;
static EFI_SYSTEM_TABLE child;
static unsigned lookups;

struct simulation {
    EFI_CONFIGURATION_TABLE entries[2];
    struct fixture dt;
    EFI_GRAPHICS_OUTPUT_PROTOCOL graphics;
    EFI_GRAPHICS_OUTPUT_PROTOCOL_MODE mode;
    EFI_GRAPHICS_OUTPUT_MODE_INFORMATION info;
};
static struct simulation *sim;

static EFI_STATUS allocate(uint32_t how, uint32_t type, size_t pages, uint64_t *base)
{
    EFI_STATUS status = real->AllocatePages(how, type, pages, base);
    if (!status)
        current->pages += pages;
    return status;
}

static EFI_STATUS release(uint64_t base, size_t pages)
{
    EFI_STATUS status = real->FreePages(base, pages);
    if (!status)
        current->pages -= pages;
    return status;
}

static EFI_STATUS pool(uint32_t type, size_t size, void **buf)
{
    EFI_STATUS status = real->AllocatePool(type, size, buf);
    if (!status)
        current->pools++;
    return status;
}

static EFI_STATUS free_pool(void *buf)
{
    EFI_STATUS status = real->FreePool(buf);
    if (!status)
        current->pools--;
    return status;
}

// Expose only the one read-only file. The child cannot call write, delete,
// or other file operations through either of these private protocol views.
static EFI_SIMPLE_FILE_SYSTEM_PROTOCOL *volume;
static EFI_FILE_PROTOCOL *root, *kernel;
static EFI_FILE_PROTOCOL root_view, file_view;

static EFI_STATUS close_file(EFI_FILE_PROTOCOL *self)
{
    EFI_FILE_PROTOCOL **slot = self == &root_view ? &root : &kernel;
    EFI_STATUS status = (*slot)->Close(*slot);
    if (!status)
        *slot = NULL;
    return status;
}

static EFI_STATUS read_file(EFI_FILE_PROTOCOL *self, size_t *size, void *buffer)
{
    (void)self;
    return kernel->Read(kernel, size, buffer);
}

static EFI_STATUS seek_file(EFI_FILE_PROTOCOL *self, uint64_t position)
{
    (void)self;
    return kernel->SetPosition(kernel, position);
}

static EFI_STATUS open_file(EFI_FILE_PROTOCOL *self, EFI_FILE_PROTOCOL **file,
                            CHAR16 *name, uint64_t mode, uint64_t attributes)
{
    static const CHAR16 expected[] = u"\\EFI\\HANZA\\hanza.kernel";
    if (self != &root_view || mode != 1 || attributes || kernel)
        return EFI_UNSUPPORTED;
    for (unsigned i = 0; i < sizeof(expected) / sizeof(*expected); i++)
        if (name[i] != expected[i])
            return EFI_UNSUPPORTED;
    EFI_STATUS status = root->Open(root, &kernel, name, mode, attributes);
    if (!status) {
        current->reads++;
        file_view.Close = close_file;
        file_view.Read = read_file;
        file_view.SetPosition = seek_file;
        *file = &file_view;
    }
    return status;
}

static EFI_STATUS open_volume(EFI_SIMPLE_FILE_SYSTEM_PROTOCOL *self, EFI_FILE_PROTOCOL **out)
{
    (void)self;
    EFI_STATUS status = volume->OpenVolume(volume, &root);
    if (!status) {
        root_view.Open = open_file;
        root_view.Close = close_file;
        *out = &root_view;
    }
    return status;
}

static EFI_STATUS open_protocol(EFI_HANDLE h, EFI_GUID *g, void **out, EFI_HANDLE agent,
                                EFI_HANDLE ctl, uint32_t flags)
{
    EFI_STATUS status = real->OpenProtocol(h, g, out, agent, ctl, flags);
    if (!status) {
        current->protocols++;
        if (g->a == 0x964e5b22) {
            static EFI_SIMPLE_FILE_SYSTEM_PROTOCOL view = {.OpenVolume = open_volume};
            volume = *out;
            *out = &view;
        }
    }
    return status;
}

static EFI_STATUS close_protocol(EFI_HANDLE h, EFI_GUID *g, EFI_HANDLE agent, EFI_HANDLE ctl)
{
    EFI_STATUS status = real->CloseProtocol(h, g, agent, ctl);
    if (!status)
        current->protocols--;
    return status;
}

static EFI_STATUS forbidden(EFI_HANDLE h, size_t key)
{
    (void)h;
    (void)key;
    current->exits++;
    return EFI_ABORTED;
}

static EFI_STATUS get_map(size_t *size, void *buf, size_t *key, size_t *stride, uint32_t *version)
{
    EFI_STATUS status = real->GetMemoryMap(size, buf, key, stride, version);
    if (!status && (test == NO_OWNER || test == SHORT_BLOB)) {
        for (size_t n = 0; n < *size; n += *stride) {
            struct descriptor *d = (void *)((uint8_t *)buf + n);
            if (test == NO_OWNER && d->physical == sim->mode.FrameBufferBase)
                d->type = EfiConventionalMemory;
            // End just the synthetic descriptor after the checked header.
            uint64_t last = (uintptr_t)sim->dt.data + 39;
            if (test == SHORT_BLOB && d->physical <= last &&
                last < d->physical + d->pages * EFI_PAGE_SIZE)
                d->pages = (last - d->physical) / EFI_PAGE_SIZE + 1;
        }
    }
    return status;
}

static EFI_STATUS locate(EFI_GUID *guid, void *registration, void **out)
{
    EFI_STATUS status = real->LocateProtocol(guid, registration, out);
    if (!status && guid->a == 0x9042a9de) {
        *out = &sim->graphics;
        if (++lookups == 2) {
            if (test == CHANGED)
                put32(sim->dt.data + sim->dt.stride, 3328);
            if (test == CHANGED_PAD)
                sim->dt.data[sim->dt.compatible + 12 + sizeof("simple-framebuffer")] = 1;
        }
    }
    return status;
}

static void configure(EFI_SYSTEM_TABLE *system)
{
    const EFI_GUID dt = FDT_GUID;
    EFI_GUID graphics = GOP_GUID;
    void *gop;
    for (size_t i = 0; i < sizeof(child); i++)
        ((uint8_t *)&child)[i] = ((const uint8_t *)system)[i];
    if (!real->LocateProtocol(&graphics, NULL, &gop)) {
        sim->graphics = *(EFI_GRAPHICS_OUTPUT_PROTOCOL *)gop;
        sim->mode = *sim->graphics.Mode;
        sim->info = *sim->mode.Info;
        sim->graphics.Mode = &sim->mode;
        sim->mode.Info = &sim->info;
    } else {
        sim->mode.FrameBufferBase = 0x46200000;
    }
    bool padded = test == PADDED_GAP || test == PADDED_END;
    if (test == APPLE_GAP || padded)
        sim->mode.FrameBufferBase = 1ULL << 42; // Outside guest RAM. Metadata only.
    if (padded) {
        sim->mode.FrameBufferSize = 2880 * 1800 * 4;
        sim->info.HorizontalResolution = sim->info.PixelsPerScanLine = 2880;
        sim->info.VerticalResolution = 1800;
    }
    fixture(&sim->dt, sim->mode.FrameBufferBase,
            padded ? PADDED_BOARD : test == APPLE_GAP ? APPLE_LIST :
            test == CONFLICT ? EXTRA_RESERVED : VIRTUAL);
    if (test == PADDED_END)
        put32(sim->dt.data + sim->dt.strings - 4, 4); // Remove END after all declarations.
    sim->entries[0] = (EFI_CONFIGURATION_TABLE){dt, sim->dt.data};
    child.ConfigurationTable = sim->entries;
    child.NumberOfTableEntries = 1;
    lookups = 0;
    switch (test) {
    case MISSING: child.NumberOfTableEntries = 0; break;
    case BAD_MAGIC: sim->dt.data[0] = 0; break;
    case BAD_SIZE: put32(sim->dt.data + 4, UINT32_MAX); break;
    case BAD_PROPERTY: put32(sim->dt.data + sim->dt.first_property + 4, UINT32_MAX); break;
    case VERSION: put32(sim->dt.data + 24, 18); break;
    case SHORT_BLOB: put32(sim->dt.data + 4, 2 * EFI_PAGE_SIZE); break;
    case FUTURE: put32(sim->dt.data + 20, 18); break;
    case BAD_PAD: sim->dt.data[sim->dt.compatible + 12 + sizeof("simple-framebuffer")] = 1; break;
    case NODE_PAD: sim->dt.data[sim->dt.first_property - 1] = 1; break;
    case DUPLICATE:
        sim->entries[1] = sim->entries[0];
        child.NumberOfTableEntries = 2;
        break;
    case INVALID_POINTER: sim->entries[0].VendorTable = (void *)(UINTPTR_MAX - 7); break;
    case SHORT_ROW: sim->info.PixelsPerScanLine = 799; break;
    case WRAPPED: sim->mode.FrameBufferBase = UINT64_MAX - 3; break;
    case APPLE_GAP:
    case PADDED_GAP:
    case PADDED_END:
    case MASK10:
        sim->info.PixelFormat = 2;
        sim->info.PixelInformation[0] = 0x3ff00000;
        sim->info.PixelInformation[1] = 0xffc00;
        sim->info.PixelInformation[2] = 0x3ff;
        sim->info.PixelInformation[3] = 0xc0000000;
        break;
    case PITCH: put32(sim->dt.data + sim->dt.stride, 3328); break;
    default: break;
    }
    if (test != BOOT) {
        for (size_t i = 0; i < sizeof(services); i++)
            ((uint8_t *)&services)[i] = ((const uint8_t *)real)[i];
        services.AllocatePages = allocate;
        services.FreePages = release;
        services.AllocatePool = pool;
        services.FreePool = free_pool;
        services.OpenProtocol = open_protocol;
        services.CloseProtocol = close_protocol;
        services.ExitBootServices = forbidden;
        services.GetMemoryMap = get_map;
        services.LocateProtocol = locate;
        child.BootServices = &services;
    }
}

// Append a media file path node to the boot volume's device path.
static EFI_STATUS start(EFI_HANDLE parent, const CHAR16 *file)
{
    EFI_GUID loaded = {0x5b1b31a1, 0x9562, 0x11d2, {0x8e,0x3f,0,0xa0,0xc9,0x69,0x72,0x3b}};
    EFI_GUID path = {0x09576e91, 0x6d3f, 0x11d2, {0x8e,0x39,0,0xa0,0xc9,0x69,0x72,0x3b}};
    void *interface;
    if (real->HandleProtocol(parent, &loaded, &interface))
        return EFI_LOAD_ERROR;
    EFI_HANDLE volume = ((EFI_LOADED_IMAGE_PROTOCOL *)interface)->DeviceHandle;
    if (real->HandleProtocol(volume, &path, &interface))
        return EFI_LOAD_ERROR;
    uint8_t *src = interface;
    uint8_t bytes[512];
    size_t n = 0;
    while (src[n] != 0x7f) {
        size_t step = src[n + 2] | src[n + 3] << 8;
        if (step < 4 || step > 400 - n)
            return EFI_LOAD_ERROR;
        while (step--) {
            bytes[n] = src[n];
            n++;
        }
    }
    size_t length = 0;
    while (file[length])
        length++;
    length = 2 * (length + 1);
    bytes[n++] = 4;
    bytes[n++] = 4;
    bytes[n++] = 4 + length;
    bytes[n++] = 0;
    for (size_t i = 0; i < length; i++)
        bytes[n++] = ((const uint8_t *)file)[i];
    bytes[n++] = 0x7f;
    bytes[n++] = 0xff;
    bytes[n++] = 4;
    bytes[n++] = 0;
    EFI_HANDLE app;
    if (real->LoadImage(0, parent, bytes, NULL, 0, &app) ||
        real->HandleProtocol(app, &loaded, &interface))
        return EFI_LOAD_ERROR;
    ((EFI_LOADED_IMAGE_PROTOCOL *)interface)->SystemTable = &child;
    return real->StartImage(app, NULL, NULL);
}

EFI_STATUS efi_main(EFI_HANDLE parent, EFI_SYSTEM_TABLE *system)
{
    real = system->BootServices;
    if (real->AllocatePool(EfiBootServicesData, sizeof(*sim), (void **)&sim))
        return EFI_OUT_OF_RESOURCES;
    bool negative = false;
    for (test = REPORT; test < BOOT; test++) {
        for (unsigned smoke = 0; smoke <= 1; smoke++) {
            if ((!smoke && test >= CHANGED) || (smoke && test == REPORT && !negative))
                continue;
            configure(system);
            current = &results[test][smoke];
            current->status = start(parent, smoke ? u"\\EFI\\HANZA\\load.efi" :
                                                   u"\\EFI\\HANZA\\diagnose.efi");
            void *token;
            if (!root && !kernel && !real->AllocatePool(EfiLoaderData, 64, &token) &&
                !real->FreePool(token))
                current->alive = 1;
            if (test == REPORT && !smoke && current->status)
                negative = true; // Missing GOP or bad ELF. Also exercise load.efi.
        }
        if (negative)
            break;
    }
    CHAR16 address[] = u"Witness 0000000000000000\r\n";
    for (unsigned i = 0; i < 16; i++)
        address[8 + i] = "0123456789abcdef"[((uintptr_t)results >> (60 - i * 4)) & 15];
    system->ConOut->OutputString(system->ConOut, address);
    if (!negative) {
        configure(system);
        return start(parent, u"\\EFI\\HANZA\\load.efi");
    }
    for (;;)
        __asm__ volatile("wfi");
}
