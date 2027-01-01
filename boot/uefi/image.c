#include "loader.h"

// Only the single RX segment emitted by kernel/kernel.ld is supported.
struct elf64_header {
    uint8_t ident[16];
    uint16_t type, machine;
    uint32_t version;
    uint64_t entry, phoff, shoff;
    uint32_t flags;
    uint16_t ehsize, phentsize, phnum, shentsize, shnum, shstrndx;
};

struct elf64_segment {
    uint32_t type, flags;
    uint64_t offset, vaddr, paddr, filesz, memsz, align;
};

struct kernel_headers {
    struct elf64_header elf;
    struct elf64_segment segment;
};

_Static_assert(sizeof(struct elf64_header) == 64, "ELF64 header size");
_Static_assert(sizeof(struct elf64_segment) == 56, "ELF64 program header size");

static int valid_headers(const struct kernel_headers *headers)
{
    const struct elf64_header *elf = &headers->elf;
    const struct elf64_segment *load = &headers->segment;
    const uint8_t ident[] = {0x7f, 'E', 'L', 'F', 2, 1, 1}; // ELF64, little endian
    for (size_t i = 0; i < sizeof(ident); i++)
        if (elf->ident[i] != ident[i])
            return 0;

    // ET_DYN, PT_LOAD, PF_R | PF_X. Bound the allocation before rounding up.
    return elf->type == 3 && elf->machine == ELF_MACHINE && elf->version == 1 &&
           elf->ehsize == sizeof(*elf) && elf->phoff == sizeof(*elf) &&
           elf->phnum == 1 && elf->phentsize == sizeof(*load) &&
           load->type == 1 && load->flags == 5 && load->offset == 0 &&
           load->vaddr == 0 && load->align == EFI_PAGE_SIZE &&
           load->filesz == load->memsz && load->filesz <= 16 * 1024 * 1024 &&
           elf->entry >= sizeof(*headers) && elf->entry < load->filesz &&
           load->filesz - elf->entry >= 4 && (elf->entry & 3) == 0;
}

static EFI_STATUS read_segment(EFI_BOOT_SERVICES *boot, EFI_FILE_PROTOCOL *file,
                               struct kernel_image *kernel)
{
    struct kernel_headers headers;
    size_t size = sizeof(headers);
    EFI_STATUS status = file->Read(file, &size, &headers);
    if (status || size != sizeof(headers) || !valid_headers(&headers))
        return EFI_LOAD_ERROR;

    status = file->SetPosition(file, 0);
    if (status)
        return status;
    size = headers.segment.filesz;
    kernel->pages = (size + EFI_PAGE_SIZE - 1) / EFI_PAGE_SIZE;
    status = boot->AllocatePages(AllocateAnyPages, EfiLoaderCode, kernel->pages, &kernel->base);
    if (status)
        return status;
    if (!valid_pages(kernel->base, kernel->pages)) {
        boot->FreePages(kernel->base, kernel->pages);
        return EFI_LOAD_ERROR;
    }
    status = file->Read(file, &size, (void *)kernel->base);
#ifdef HANZA_APPLE_SMOKE
    // Catch accidental substitution of a virt kernel. This is not authentication.
    uint32_t crc;
    const struct kernel_headers *loaded = (const void *)kernel->base;
    if (!status && size == headers.segment.filesz &&
        (!boot->CalculateCrc32 || boot->CalculateCrc32((void *)kernel->base, size, &crc) ||
         crc != SMOKE_CRC || loaded->elf.entry != headers.elf.entry))
        status = EFI_LOAD_ERROR;
#endif
    if (status || size != headers.segment.filesz) {
        boot->FreePages(kernel->base, kernel->pages);
        return EFI_LOAD_ERROR;
    }
    kernel->entry = kernel->base + headers.elf.entry;
    return 0;
}

EFI_STATUS load_kernel(EFI_BOOT_SERVICES *boot, EFI_HANDLE image, struct kernel_image *kernel)
{
    EFI_GUID loaded_image = {0x5b1b31a1, 0x9562, 0x11d2,
                             {0x8e, 0x3f, 0, 0xa0, 0xc9, 0x69, 0x72, 0x3b}};
    EFI_GUID filesystem = {0x964e5b22, 0x6459, 0x11d2,
                           {0x8e, 0x39, 0, 0xa0, 0xc9, 0x69, 0x72, 0x3b}};
    void *interface;
    EFI_STATUS status = boot->HandleProtocol(image, &loaded_image, &interface);
    if (status)
        return status;
    EFI_LOADED_IMAGE_PROTOCOL *loader = interface;
    status = boot->HandleProtocol(loader->DeviceHandle, &filesystem, &interface);
    if (status)
        return status;

    EFI_SIMPLE_FILE_SYSTEM_PROTOCOL *fs = interface;
    EFI_FILE_PROTOCOL *root, *file;
    status = fs->OpenVolume(fs, &root);
    if (status)
        return status;
    status = root->Open(root, &file, u"\\EFI\\HANZA\\hanza.kernel", 1, 0);
    root->Close(root);
    if (status)
        return status;
    status = read_segment(boot, file, kernel);
    file->Close(file);
    return status;
}
