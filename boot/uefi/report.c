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

static const char *outcome(enum check check)
{
    return check == SKIPPED ? "SKIPPED" : result(check == PASSED);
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
    uint64_t below = 0, above = UINT64_MAX;
    size_t span = a->header_read && a->tree.header.total <= FDT_LIMIT &&
                  a->tree.header.total >= FDT_HEADER ? a->tree.header.total : 1;
    if (a->reserved != SKIPPED) {
        const struct coverage *v = &a->coverage;
        line(c, "GOP/EFI hits=%u overlap=%x eligible=%x", v->hits, v->overlap, v->reserved);
        line(c, "GOP/EFI gap=%x wrong-type=%u unsafe-attrs=%u", (uint64_t)a->fb.bytes - v->overlap,
             (unsigned)v->wrong_type, (unsigned)v->protected);
    }
    for (size_t i = 0; i < map->size && !c->status; i += map->stride) {
        struct descriptor d;
        __builtin_memcpy(&d, (const uint8_t *)map->data + i, sizeof(d));
        if (a->reserved != SKIPPED && !a->coverage.hits) {
            uint64_t end = d.physical + d.pages * EFI_PAGE_SIZE;
            if (end <= (uintptr_t)a->fb.pixels && below < end)
                below = end;
            if (d.physical >= (uintptr_t)a->fb.pixels + a->fb.bytes && above > d.physical)
                above = d.physical;
        }
        const char *tag;
        if (a->reserved != SKIPPED && overlaps(&d, (uintptr_t)a->fb.pixels, a->fb.bytes))
            tag = "GOP";
        else if (p->kernel.entry && overlaps(&d, p->kernel.base, p->kernel.pages * EFI_PAGE_SIZE))
            tag = "ELF";
        else if (p->info && overlaps(&d, (uintptr_t)p->info, DATA_PAGES * EFI_PAGE_SIZE))
            tag = "data";
        else if (a->dtb && overlaps(&d, (uintptr_t)a->dtb, span))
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
    if (below)
        line(c, "EFI below GOP ends at %x (exclusive)", below);
    if (above != UINT64_MAX)
        line(c, "EFI above GOP starts at %x", above);
    if (others > 12)
        line(c, "Other reserved descriptors omitted: %u", others - 12);
}

static void tree_status(struct console *c, const struct audit *a)
{
    static const char *const status[] = {
        "absent", "unreadable", "invalid", "unsupported", "valid", "SKIPPED", "nonconforming"
    };
    const struct tree *t = &a->tree;
    line(c, "FDT %s base=%x bytes=%u", status[a->fdt], (uint64_t)a->dtb,
         a->header_read ? t->header.total : 0u);
    if (a->header_read && t->error)
        line(c, "FDT code=%s offset=%x hex depth=%u", t->error, (uint64_t)t->offset, t->depth);
    else if (a->fdt != FDT_OK && a->fdt != FDT_NONCONFORMING)
        line(c, "FDT stage=%s %s", a->dt_stage, a->dt_access ? a->dt_access : "");
    if (a->header_read && t->padding.nonzero) {
        const struct padding_warning *w = &t->padding;
        line(c, "DTSpec FAIL: nonzero padding bytes seen=%u | parse only", w->nonzero);
        line(c, "First %s offset=%x hex depth=%u", w->first, (uint64_t)w->offset, w->depth);
    }
}

static void tree_regions(struct console *c, const struct audit *a)
{
    static const char *const kinds[] = {"memory", "memreserve", "reserved-memory", "framebuffer"};
    static const char *const statuses[] = {
        "absent", "default", "okay", "ok", "disabled", "reserved", "fail", "other"
    };
    const struct tree *t = &a->tree;
    line(c, "DT status root=%s chosen=%s reserved-memory=%s", statuses[t->root_status],
         statuses[t->chosen_status], statuses[t->pool_status]);
    line(c, "DT memreserve entries=%u | declarations only", t->reservations);
    // The reservation map precedes all decoded reg tuples. Keep each node
    // with its own status, including children without a fixed address.
    for (unsigned group = 0; group <= t->declarations && !c->status; group++) {
        unsigned first = 0, count = t->reservations;
        if (group) {
            const struct declaration *d = &t->nodes[group - 1];
            first = d->first;
            count = d->tuples;
            line(c, "DT %s status=%s no-map=%u reusable=%u reg-tuples=%u", kinds[d->kind],
                 statuses[d->status], (unsigned)d->no_map, (unsigned)d->reusable, count);
        }
        for (unsigned i = first; i < first + count; i++) {
            const struct region *r = &t->ranges[i];
            const char *relation = "SKIPPED";
            if (a->reserved != SKIPPED) {
                uint64_t base = (uintptr_t)a->fb.pixels, end = base + a->fb.bytes;
                if (r->base == base && r->bytes == a->fb.bytes)
                    relation = "exact";
                else if (r->base <= base && r->base + r->bytes >= end)
                    relation = "covers";
                else
                    relation = r->base < end && base < r->base + r->bytes ? "partial" : "none";
            }
            line(c, "DT %s base=%x bytes=%x GOP=%s", kinds[r->kind], r->base, r->bytes, relation);
        }
    }
}

static void tree_report(struct console *c, const struct audit *a)
{
    static const char *const formats[] = {"unknown", "x8r8g8b8", "x8b8g8r8", "x2r10g10b10"};
    const struct tree *t = &a->tree;
    if (a->header_read && t->header.total) {
        const struct fdt_header *h = &t->header;
        line(c, "DTB version=%u last-compatible=%u reserve=%x", h->version, h->compatible,
             (uint64_t)h->reserve);
        line(c, "DTB hex struct=%x+%x strings=%x+%x", (uint64_t)h->structure,
             (uint64_t)h->bytes, (uint64_t)h->names, (uint64_t)h->strings);
    }
    if (a->fdt != FDT_OK && a->fdt != FDT_NONCONFORMING)
        return;
    line(c, "DT virt=%u j615=%u t8122=%u canonical17=%u ambiguous=%u", (unsigned)t->virt,
         (unsigned)t->j615, (unsigned)t->t8122, (unsigned)t->canonical, (unsigned)t->ambiguous);
    const struct framebuffer *fb = &a->fb;
    const struct region *scanout = NULL;
    for (size_t i = 0; i < t->count; i++) {
        const struct region *r = &t->ranges[i];
        if (r->kind == SCANOUT)
            scanout = r;
    }
    line(c, "DT framebuffer nodes=%u", t->frames);
    if (t->frames == 1) {
        line(c, "DT %s simple=%u active=%u single-reg=%u apple-simple=%u", t->chosen ? "/chosen" : "/",
             (unsigned)t->simple, (unsigned)t->active, (unsigned)t->single_reg, (unsigned)t->apple_simple);
        const char *format = t->has_format ? formats[t->layout] : "format-absent";
        if (t->has_stride)
            line(c, "DT FB %ux%u row bytes=%u %s", t->width, t->height, t->stride, format);
        else
            line(c, "DT FB %ux%u row bytes=absent %s", t->width, t->height, format);
        if (scanout && t->single_reg && t->stride && t->height) {
            uint64_t extent = (uint64_t)t->stride * t->height;
            line(c, "DT stride*height=%x hex vs reg=%s", extent,
                 extent == scanout->bytes ? "equal" : extent < scanout->bytes ? "smaller" : "larger");
        }
    }
    // Compare declarations only. This never counts as validation of physical pitch.
    if (a->reserved != SKIPPED && t->frames == 1 && scanout && t->simple &&
        t->active && t->single_reg) {
        enum pixel_layout pixels = fb->bgr == 0 ? RGBX : fb->bgr == 1 ? BGRX :
            fb->bgr == 2 && smoke_rgb10(a->masks) ? RGB10 : UNKNOWN_PIXEL;
        line(c, "DT/GOP base=%s size=%s dimensions=%s", result(scanout->base == (uintptr_t)fb->pixels),
             result(scanout->bytes == fb->bytes), result(t->width == fb->width && t->height == fb->height));
        line(c, "DT/GOP row vs 4*GOP=%s format=%s (reported only)",
             pixels && t->stride ? result(t->stride == (uint64_t)fb->stride * 4) : "SKIPPED",
             pixels && t->layout ? result(pixels == t->layout) : "SKIPPED");
    } else {
        line(c, "DT/GOP comparison SKIPPED");
    }
    tree_regions(c, a);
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
        line(&c, "GOP %ux%u reported stride=%u pixels", fb->width, fb->height, fb->stride);
        line(&c, "format=%u %s", fb->bgr, format);
        line(&c, "base=%x aperture=%x hex bounds/overflow=%s", (uint64_t)fb->pixels,
             (uint64_t)fb->bytes, result(smoke_bounds(fb)));
        line(&c, "masks R=%x G=%x B=%x X=%x", (uint64_t)a->masks[0], (uint64_t)a->masks[1],
             (uint64_t)a->masks[2], (uint64_t)a->masks[3]);
    } else {
        line(&c, p->gop ? "GOP metadata unavailable" : "Apple Silicon requires GOP");
    }
    if (a->mode_reason)
        line(&c, "map=%s mode=%s %s EFI reserved=%s", result(a->map_ok), outcome(a->mode),
             a->mode_reason, outcome(a->reserved));
    else
        line(&c, "map=%s mode=PASS EFI reserved=%s", result(a->map_ok), outcome(a->reserved));
    line(&c, "loader map=%s mappings=%s %s", outcome(a->loader), outcome(a->mappings),
         a->mapping_reason ? a->mapping_reason : "");
    line(&c, "Virtual profile + DT layout/reservation=%s", outcome(a->layout));
    if (diagnostic) {
        tree_status(&c, a);
        tree_report(&c, a);
        descriptors(&c, p, a, map);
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
