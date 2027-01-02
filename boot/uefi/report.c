#include <stdarg.h>
#include "preflight.h"

struct console {
    EFI_SYSTEM_TABLE *system;
    EFI_STATUS status;
    unsigned rows;
};

static EFI_STATUS prompt(struct console *c, CHAR16 *message)
{
    if (c->status)
        return c->status;
    EFI_SIMPLE_TEXT_INPUT_PROTOCOL *in = c->system->ConIn;
    EFI_SIMPLE_TEXT_OUTPUT_PROTOCOL *out = c->system->ConOut;
    EFI_STATUS status = in->Reset(in, 0);
    if (status)
        return status;
    status = out->OutputString(out, message);
    if (status)
        return status;
    for (;;) {
        size_t index;
        EFI_INPUT_KEY key;
        status = c->system->BootServices->WaitForEvent(1, &in->WaitForKey, &index);
        if (status)
            return status;
        status = in->ReadKeyStroke(in, &key);
        if (status == EFI_NOT_READY)
            continue;
        if (status)
            return status;
        if (key.ScanCode == 0x17 || key.UnicodeChar == 27)
            return EFI_ABORTED;
        if (!key.ScanCode && key.UnicodeChar == '\r')
            return 0;
    }
}

// Trusted format strings only. %u takes unsigned, %x takes uint64_t, %s takes
// a fixed ASCII label. Never print untrusted strings or terminal sequences.
static void line(struct console *c, const char *format, ...)
{
    if (c->status)
        return;
    EFI_SIMPLE_TEXT_OUTPUT_PROTOCOL *out = c->system->ConOut;
    if (c->rows == 16) {
        c->status = prompt(c, u"Enter: next page   Esc: return to firmware\r\n");
        if (c->status)
            return;
        c->rows = 0;
    }
    if (!c->rows && out->ClearScreen)
        out->ClearScreen(out);
    CHAR16 text[80];
    size_t n = 0;
    va_list args;
    va_start(args, format);
    while (*format && n < 77) {
        if (*format != '%') {
            text[n++] = *format++;
            continue;
        }
        char spec = *++format;
        format++;
        if (spec == 's') {
            const char *s = va_arg(args, const char *);
            while (*s && n < 77)
                text[n++] = *s++;
        } else {
            unsigned radix = spec == 'x' ? 16 : 10;
            uint64_t value = spec == 'x' ? va_arg(args, uint64_t) : va_arg(args, unsigned);
            char digits[20];
            unsigned count = 0;
            do {
                digits[count++] = "0123456789abcdef"[value % radix];
                value /= radix;
            } while (value);
            while (count && n < 77)
                text[n++] = digits[--count];
        }
    }
    va_end(args);
    text[n++] = '\r';
    text[n++] = '\n';
    text[n] = 0;
    c->status = out->OutputString(out, text);
    c->rows++;
}

static const char *result(bool ok)
{
    return ok ? "PASS" : "FAIL";
}

static bool overlaps(const struct descriptor *d, uint64_t base, size_t bytes)
{
    return bytes && bytes <= UINT64_MAX - base && d->physical < base + bytes &&
           base < d->physical + d->pages * EFI_PAGE_SIZE;
}

static void descriptors(struct console *c, const struct loader_state *p, const struct audit *a,
                        const struct efi_memory_map *map)
{
    if (!a->map_ok)
        return;
    line(c, "EFI map v%u entries=%u step=%u (addresses and attributes hex)",
         map->version, (unsigned)(map->size / map->stride), (unsigned)map->stride);
    unsigned others = 0;
    for (size_t i = 0; i < map->size && !c->status; i += map->stride) {
        struct descriptor d;
        __builtin_memcpy(&d, (const uint8_t *)map->data + i, sizeof(d));
        const char *tag;
        if (a->gop_read && overlaps(&d, (uintptr_t)a->fb.pixels, a->fb.bytes))
            tag = "GOP";
        else if (p->kernel.entry && overlaps(&d, p->kernel.base, p->kernel.pages * EFI_PAGE_SIZE))
            tag = "ELF";
        else if (p->info && overlaps(&d, (uintptr_t)p->info, DATA_PAGES * EFI_PAGE_SIZE))
            tag = "data";
        else if (a->dtb && overlaps(&d, (uintptr_t)a->dtb, 1))
            tag = "FDT";
        else if (p->gop && overlaps(&d, (uintptr_t)p->gop, 1))
            tag = "GOP-if";
        else if (d.type == EfiReservedMemoryType) {
            if (++others > 12)
                continue;
            tag = "res";
        } else {
            continue;
        }
        line(c, "%s type=%u base=%x pages=%x attr=%x", tag, d.type, d.physical, d.pages,
             d.attributes);
    }
    if (others > 12)
        line(c, "Other reserved descriptors omitted: %u", others - 12);
}

static void tree_report(struct console *c, const struct audit *a)
{
    static const char *const status[] = {"absent", "unreadable", "invalid", "unsupported", "valid"};
    static const char *const kinds[] = {"memory", "memreserve", "reserved-memory", "framebuffer"};
    static const char *const formats[] = {"unknown", "x8r8g8b8", "x8b8g8r8", "x2r10g10b10"};
    line(c, "FDT %s base=%x bytes=%u", status[a->fdt], (uint64_t)a->dtb, a->dtb_size);
    if (a->fdt != FDT_OK)
        return;
    const struct tree *t = &a->tree;
    line(c, "DT virt=%u ambiguous=%u FB %ux%u row bytes=%u %s", (unsigned)t->virt,
         (unsigned)t->ambiguous, t->width, t->height, t->stride, formats[t->layout]);
    for (size_t i = 0; i < t->count; i++)
        line(c, "DT %s base=%x bytes=%x", kinds[t->ranges[i].kind],
             t->ranges[i].base, t->ranges[i].bytes);
}

EFI_STATUS apple_report(const struct loader_state *p, const struct audit *a,
                        const struct efi_memory_map *map, bool diagnostic, bool pass)
{
    struct console c = {.system = p->system};
    if (diagnostic)
        line(&c, "Hanza diagnose.efi | read only | never boots | %s", pass ? "virtual PASS" : "NO-GO");
    else
        line(&c, "Hanza load.efi | Apple Silicon EFI preflight");
    line(&c, "EL%u MMU=%s TTBR0=%u KiB CPU=%s", a->cpu.el, a->cpu.mmu ? "on" : "off",
         a->cpu.granule, result(a->cpu.ok));
    const struct kernel_image *k = &p->kernel;
    if (k->header_read) {
        uint64_t magic = 0;
        for (unsigned i = 0; i < 4; i++)
            magic = magic * 256 + k->ident[i];
        line(&c, "ELF EI magic=%x class=%u data=%u ver=%u machine=%u", magic,
             (unsigned)k->ident[4], (unsigned)k->ident[5], (unsigned)k->ident[6], (unsigned)k->machine);
    }
    line(&c, k->entry ? "hanza.kernel loaded | ELF + CRC PASS" : "Cannot load hanza.kernel");
    if (k->entry && !p->info)
        line(&c, "Boot data allocation failed");
    if (a->gop_read) {
        const struct framebuffer *fb = &a->fb;
        const char *format = fb->bgr == 0 ? "RGBx" : fb->bgr == 1 ? "BGRx" :
            fb->bgr == 2 && smoke_rgb10(a->masks) ? "X2R10G10B10 unsupported" : "unsupported";
        line(&c, "GOP %ux%u stride=%u pixels", fb->width, fb->height, fb->stride);
        line(&c, "format=%u %s", fb->bgr, format);
        line(&c, "base=%x aperture=%x hex bounds/overflow=%s", (uint64_t)fb->pixels,
             (uint64_t)fb->bytes, result(smoke_bounds(fb)));
        line(&c, "masks R=%x G=%x B=%x X=%x", (uint64_t)a->masks[0], (uint64_t)a->masks[1],
             (uint64_t)a->masks[2], (uint64_t)a->masks[3]);
    } else {
        line(&c, p->gop ? "GOP metadata unavailable" : "Apple Silicon requires GOP");
    }
    line(&c, "map=%s mode=%s EFI reserved=%s mappings=%s", result(a->map_ok),
         result(a->mode_ok), result(a->ownership), result(a->mappings));
    line(&c, "Virtual profile + DT layout/reservation=%s", result(a->layout));
    if (diagnostic) {
        descriptors(&c, p, a, map);
        tree_report(&c, a);
        line(&c, pass ? "PASS | virtual checks only | no kernel execution" :
                        "NO-GO | incomplete or inconsistent evidence");
        return prompt(&c, u"Enter: finish   Esc: return to firmware\r\n");
    }
    if (!pass) {
        line(&c, "NO-GO | returning to firmware. Run diagnose.efi for details.");
        return c.status;
    }
    line(&c, "Virtual test only. Kernel will halt without poweroff.");
    return prompt(&c, u"Enter: final checks and ExitBootServices   Esc: cancel\r\n");
}
