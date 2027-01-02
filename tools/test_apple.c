#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "apple.h"
#include "test_tree.h"

static void cpu(void)
{
    const uint64_t enabled = 0x1005, tcr = (5ULL << 32) | 16;
    assert(smoke_cpu(1, 1, enabled, tcr, false, 5));
    assert(smoke_cpu(2, 1, enabled, (2 << 16) | 25, false, 2));
    assert(smoke_cpu(2, 1, enabled, tcr, true, 5));
    assert(!smoke_cpu(3, 1, enabled, tcr, false, 5));
    assert(!smoke_cpu(0, 1, enabled, tcr, false, 5));
    assert(!smoke_cpu(1, 0, enabled, tcr, false, 5));
    for (unsigned bit = 1; bit <= enabled; bit <<= 1)
        if (enabled & bit)
            assert(!smoke_cpu(1, 1, enabled ^ bit, tcr, false, 5));
    assert(!smoke_cpu(1, 1, enabled | (1 << 25), tcr, false, 5));
    assert(!smoke_cpu(1, 1, enabled | 2, tcr, false, 5));
    assert(!smoke_cpu(1, 1, enabled, tcr | 128, false, 5));
    for (unsigned tg = 1; tg <= 3; tg++)
        assert(!smoke_cpu(1, 1, enabled, tcr | (tg << 14), false, 5));
    assert(!smoke_cpu(1, 1, enabled, tcr, false, 0xf0000005));
    assert(!smoke_cpu(1, 1, enabled, tcr, false, 4));
    assert(!smoke_cpu(1, 1, enabled, tcr | (1ULL << 37), false, 5));
    assert(!smoke_cpu(2, 1, enabled, 16 | (1 << 20), false, 5));

    const uint64_t wb = 0xff00000000001000ULL, nc = 0x4400000000001000ULL;
    assert(smoke_translation(4096, wb, false));
    assert(smoke_translation(4096, nc, true));
    assert(!smoke_translation(4096, nc, false));
    assert(!smoke_translation(4096, wb | 1, true)); // AT fault
    assert(!smoke_translation(8192, wb, true));     // alias
    assert(!smoke_translation(4096, 4096, true));   // device
}

static void display(void)
{
    uint32_t masks[] = {0x3ff00000, 0xffc00, 0x3ff, 0xc0000000};
    assert(smoke_rgb10(masks));
    for (unsigned i = 0; i < 4; i++) {
        masks[i] ^= 1;
        assert(!smoke_rgb10(masks));
        masks[i] ^= 1;
    }
    struct framebuffer fb = {0};
    assert(!valid_framebuffer(&fb));
    fb = (struct framebuffer){(void *)0x1000, 336 * 200 * 4, 320, 200, 336, 1};
    assert(valid_framebuffer(&fb));
    fb.bytes--;
    assert(!valid_framebuffer(&fb));
    fb.bytes++;
    fb.stride = 319;
    assert(!valid_framebuffer(&fb));
    fb.stride = 336;
    fb.pixels = (void *)1;
    assert(!valid_framebuffer(&fb));
    fb.pixels = (void *)(UINTPTR_MAX - 3);
    assert(!valid_framebuffer(&fb));
    fb.pixels = NULL;
    assert(!valid_framebuffer(&fb));
    fb.pixels = (void *)0x1000;
    fb.bgr = 3; // Blt-only
    assert(!valid_framebuffer(&fb));
    fb.bgr = 0;
    fb.stride = fb.height = UINT32_MAX;
    assert(!valid_framebuffer(&fb));
}

static void reservations(void)
{
    struct entry {
        uint32_t type, padding;
        uint64_t start, virtual_address, pages, attrs, extra;
    } input[] = {
        {.start = 0x21000, .pages = 63},
        {.start = 0x20000, .pages = 1},
        {.type = EfiLoaderCode, .start = 0x8000, .pages = 1},
    };
    const struct efi_memory_map map = {input, sizeof(input), sizeof(*input), 1};
    struct boot_info info = {.image_base = 0x8000, .image_bytes = 4096,
        .display = {(void *)0x20004, 320 * 200 * 4, 320, 200, 320, 0}};
    struct memory_range ranges[3];
    size_t blocks;
    assert(translate_map(&map, ranges, 3, &info.display, &blocks));
    struct coverage c;
    assert(smoke_loader_map(&map, &info));
    assert(smoke_coverage(&map, &info.display, &c));
    assert(c.hits == 2 && c.overlap == info.display.bytes && c.reserved == c.overlap);
    info.display.bgr = 2; // Diagnostic coverage is independent of renderer support.
    assert(smoke_coverage(&map, &info.display, &c) && !valid_framebuffer(&info.display));
    input[2].attrs = 0x4000; // XP
    assert(!smoke_loader_map(&map, &info));
    input[2].attrs = 0;
    input[1].attrs = 1ULL << 63;
    assert(!smoke_coverage(&map, &info.display, &c) && c.protected);
    input[1].attrs = 0;
    for (unsigned type = 1; type <= 15; type++) {
        input[1].type = type;
        assert(!smoke_coverage(&map, &info.display, &c) && c.wrong_type);
    }
    input[1].type = 0;
    input[1].start = 0x1f000; // Hole under the first visible row.
    assert(!smoke_coverage(&map, &info.display, &c));
    assert(c.hits == 1 && c.overlap == info.display.bytes - 4092 && c.overlap == c.reserved);
    info.display.pixels = (void *)0x80000;
    assert(!smoke_coverage(&map, &info.display, &c) && !c.hits && !c.overlap);
    info.display.pixels = (void *)(UINTPTR_MAX - 3);
    assert(!smoke_coverage(&map, &info.display, &c) && !c.hits);
}

static void trees(void)
{
    struct fixture f;
    struct tree t;
    struct framebuffer fb = {(void *)0x46200000, 0x300000, 800, 600, 800, 1};
    fixture(&f, (uintptr_t)fb.pixels, EXTRA_RESERVED);
    assert(f.pos <= sizeof(f.data));
    assert(parse_fdt(f.data, f.pos, &t) == FDT_OK && t.count == 4);
    assert(t.ranges[2].kind == RESERVED && t.ranges[2].base == (uintptr_t)fb.pixels);
    assert(!smoke_layout(&t, &fb));
    fixture(&f, (uintptr_t)fb.pixels, VIRTUAL);
    for (size_t n = 0; n < f.pos; n++) {
        assert(parse_fdt(f.data, n, &t) == FDT_INVALID);
        assert(diagnose_fdt(f.data, n, &t) == FDT_INVALID);
    }
    assert(parse_fdt(f.data, f.pos, &t) == FDT_OK);
    assert(t.count == 3 && smoke_layout(&t, &fb));
    t.virt = false;
    assert(!smoke_layout(&t, &fb));
    t.virt = true;
    t.ranges[0].bytes--;
    assert(!smoke_layout(&t, &fb));
    t.ranges[0].bytes++;
    t.ranges[t.count++] = (struct region){RESERVED, 0x46201000, 4096};
    assert(!smoke_layout(&t, &fb));
    t.count--;
    fb.bgr = 2;
    assert(!smoke_layout(&t, &fb));
    fb.bgr = 1;
    fb.stride++;
    assert(smoke_bounds(&fb) && !smoke_layout(&t, &fb));
    fb.stride--;
    fb.height = fb.stride = UINT32_MAX;
    assert(!smoke_bounds(&fb));
    fb.height = 600;
    fb.stride = 800;
    fb.pixels = (void *)(UINTPTR_MAX - 3);
    assert(!smoke_bounds(&fb));
    fb.pixels = (void *)0x46200000;
    put32(f.data + f.stride, 3328);
    assert(parse_fdt(f.data, f.pos, &t) == FDT_OK && !smoke_layout(&t, &fb));

    const size_t fields[] = {0, 4, 8, 12, 16, 20, 24, 32, 36, 40, 48, 56, 72,
        f.first_property, f.first_property + 4, f.first_property + 8,
        f.first_property + 12, f.frame, f.frame + 8, f.strings - 4, f.strings - 8};
    for (size_t i = 0; i < sizeof(fields) / sizeof(*fields); i++) {
        fixture(&f, (uintptr_t)fb.pixels, VIRTUAL);
        put32(f.data + fields[i], UINT32_MAX);
        assert(parse_fdt(f.data, f.pos, &t) != FDT_OK || !smoke_layout(&t, &fb));
    }
    fixture(&f, (uintptr_t)fb.pixels, VIRTUAL);
    f.data[f.pos - 1] = 'x';
    assert(parse_fdt(f.data, f.pos, &t) == FDT_INVALID);
    // Exercise token boundaries, padding, lengths and string offsets under sanitizers.
    for (size_t i = 0; i < f.pos; i++) {
        fixture(&f, (uintptr_t)fb.pixels, VIRTUAL);
        f.data[i] ^= 0xff;
        enum fdt_status strict = parse_fdt(f.data, f.pos, &t);
        bool padding = t.error && (!strcmp(t.error, "node.padding") || !strcmp(t.error, "prop.padding"));
        enum fdt_status diagnostic = diagnose_fdt(f.data, f.pos, &t);
        assert(padding ? t.padding.nonzero && diagnostic != FDT_OK : strict == diagnostic);
        if (diagnostic == FDT_OK)
            (void)smoke_layout(&t, &fb);
        else
            assert(!smoke_layout(&t, &fb));
    }
}

// Optional differential run against the host libfdt. No EFI linkage.
#ifdef COMPARE_LIBFDT
extern int fdt_check_full(const void *fdt, size_t bufsize);
extern int fdt_setprop(void *fdt, int offset, const char *name, const void *value, int len);
extern int fdt_path_offset(const void *fdt, const char *path);
extern int fdt_set_name(void *fdt, int offset, const char *name);

static void setters(void)
{
    struct fixture f;
    struct tree t;
    for (int rename = 0; rename <= 1; rename++) {
        fixture(&f, 0x46200000, VIRTUAL);
        if (rename) {
            int memory = fdt_path_offset(f.data, "/memory@40000000");
            assert(memory > 0 && !fdt_set_name(f.data, memory, "memory@42"));
        } else {
            assert(!fdt_setprop(f.data, 0, "compatible", "test", sizeof("test")));
        }
        assert(!fdt_check_full(f.data, f.pos));
        enum fdt_status status = diagnose_fdt(f.data, f.pos, &t);
        printf("libfdt %s: nonzero padding bytes=%u first=%x\n",
               rename ? "set_name" : "setprop", t.padding.nonzero, t.padding.offset);
        // A libfdt version which zeroes the tail is also a valid producer.
        if (t.padding.nonzero) {
            assert(status == FDT_NONCONFORMING);
            assert(!strcmp(t.padding.first, rename ? "node.padding" : "prop.padding"));
            size_t first = t.padding.offset;
            assert(parse_fdt(f.data, f.pos, &t) == FDT_INVALID && t.offset == first);
        } else {
            assert(status == FDT_OK && parse_fdt(f.data, f.pos, &t) == FDT_OK);
        }
    }
}
#endif

static void check_blob(struct fixture *f, size_t n, enum fdt_status status,
                       const char *error, size_t offset)
{
    struct tree t;
    assert(parse_fdt(f->data, n, &t) == status);
    if (error) {
        assert(t.error && !strcmp(t.error, error));
        assert(t.offset == offset && t.offset < n);
    } else {
        assert(!t.error && status == FDT_OK);
    }
    unsigned depth = t.depth;
    enum fdt_status diagnostic = diagnose_fdt(f->data, n, &t);
    if (error && (!strcmp(error, "node.padding") || !strcmp(error, "prop.padding"))) {
        assert(diagnostic == FDT_NONCONFORMING && !t.canonical && !t.error);
        assert(t.padding.nonzero == 1 && t.padding.offset == offset && t.padding.depth == depth);
        assert(!strcmp(t.padding.first, error));
    } else {
        assert(diagnostic == status && !t.padding.nonzero);
        if (error)
            assert(!strcmp(t.error, error) && t.offset == offset && t.depth == depth);
    }
#ifdef COMPARE_LIBFDT
    int rc = fdt_check_full(f->data, n);
    printf("strict=%-22s offset=%04zx diagnostic=%d fdt_check_full=%d\n",
           error ? error : "accepted", offset, diagnostic, rc);
    if (diagnostic == FDT_OK || diagnostic == FDT_NONCONFORMING)
        assert(!rc);
#endif
}

static void encodings(void)
{
    struct fixture f;
    struct tree t;
    struct framebuffer fb = {(void *)0x46200000, 0x300000, 800, 600, 800, 1};
    fixture(&f, (uintptr_t)fb.pixels, APPLE_LIST);
    check_blob(&f, f.pos, FDT_OK, NULL, 0);
    assert(parse_fdt(f.data, f.pos, &t) == FDT_OK);
    assert(t.j615 && t.t8122 && !t.virt && t.frames == 1 && t.chosen && t.simple &&
           t.active && t.single_reg && t.layout == RGB10 && !smoke_layout(&t, &fb));
    f.data[f.compatible + 12] = 0;
    check_blob(&f, f.pos, FDT_INVALID, "prop.compatible-empty", f.compatible);
    fixture(&f, (uintptr_t)fb.pixels, FB_LIST);
    assert(parse_fdt(f.data, f.pos, &t) == FDT_OK && t.virt && t.simple && t.fb_list);
    assert(!smoke_layout(&t, &fb)); // A fallback match cannot extend the virtual profile.
    f.data[f.compatible + 12 + sizeof("apple,simple-framebuffer") + sizeof("simple-framebuffer") - 1] = 'x';
    check_blob(&f, f.pos, FDT_INVALID, "prop.compatible", f.compatible);

    fixture(&f, (uintptr_t)fb.pixels, VIRTUAL);
    check_blob(&f, f.pos, FDT_OK, NULL, 0);
    check_blob(&f, f.pos - 1, FDT_INVALID, "header.truncated", 4);
    // Move the unaligned strings block, leaving nonzero free space and tail slack.
    memmove(f.data + f.strings + 7, f.data + f.strings, f.pos - f.strings);
    memset(f.data + f.strings, 0xa5, 7);
    memset(f.data + f.pos + 7, 0xa5, 9);
    put32(f.data + 12, f.strings + 7);
    put32(f.data + 4, f.pos + 16);
    check_blob(&f, f.pos + 16, FDT_OK, NULL, 0);
    // Move reservations past both blocks. Bound the terminator by totalsize.
    memcpy(f.data + 768, f.data + 40, 32);
    put32(f.data + 16, 768);
    put32(f.data + 4, 800);
    check_blob(&f, 800, FDT_OK, NULL, 0);
    assert(parse_fdt(f.data, 800, &t) == FDT_OK && !t.canonical && !smoke_layout(&t, &fb));
    put32(f.data + 4, 799);
    check_blob(&f, 799, FDT_INVALID, "reserve.unterminated", 16);

    fixture(&f, (uintptr_t)fb.pixels, VIRTUAL);
    put32(f.data + 20, 18);
    put32(f.data + 24, 17);
    check_blob(&f, f.pos, FDT_OK, NULL, 0);
    assert(parse_fdt(f.data, f.pos, &t) == FDT_OK && !t.canonical && !smoke_layout(&t, &fb));
    put32(f.data + 24, 18);
    check_blob(&f, f.pos, FDT_UNSUPPORTED, "header.compat", 24);

    fixture(&f, (uintptr_t)fb.pixels, VIRTUAL);
    // Replace a complete four-word property with NOPs.
    for (unsigned i = 0; i < 16; i += 4)
        put32(f.data + f.stride - 12 + i, 4);
    check_blob(&f, f.pos, FDT_OK, NULL, 0);
    assert(parse_fdt(f.data, f.pos, &t) == FDT_OK && !smoke_layout(&t, &fb));

    const struct {
        size_t field;
        uint32_t value;
        const char *code;
        size_t at;
    } bad[] = {
        {0, 0, "header.magic", 0}, {4, FDT_LIMIT + 1, "header.size", 4},
        {20, 16, "header.version", 20}, {24, 17, "header.compat", 24},
        {8, 73, "struct.offset", 8}, {36, UINT32_MAX, "struct.size", 36},
        {12, 72, "strings.overlap", 12}, {32, UINT32_MAX, "strings.size", 32},
        {16, 44, "reserve.offset", 16}, {16, 80, "reserve.offset-overlap", 16},
        {16, UINT32_MAX - 7, "reserve.offset", 16}, {12, UINT32_MAX, "strings.offset", 12},
        {60, 1, "range.empty", 56}, {68, 1, "reserve.unterminated", 16},
        {72, 2, "node.unmatched-end", 72}, {72, 9, "token.end", 72},
        {f.first_property + 4, UINT32_MAX, "prop.length", f.first_property + 4},
        {f.first_property + 8, UINT32_MAX, "prop.nameoff", f.first_property + 8},
        {f.first_property + 4, 3, "prop.scalar-size", f.first_property},
        {f.strings - 4, 4, "token.missing-end", f.strings - 4},
        {f.strings - 4, 5, "token.unknown", f.strings - 4},
    };
    for (size_t i = 0; i < sizeof(bad) / sizeof(*bad); i++) {
        fixture(&f, (uintptr_t)fb.pixels, VIRTUAL);
        put32(f.data + bad[i].field, bad[i].value);
        check_blob(&f, f.pos, bad[i].field == 20 || bad[i].field == 24 ?
                   FDT_UNSUPPORTED : FDT_INVALID, bad[i].code, bad[i].at);
    }
    fixture(&f, (uintptr_t)fb.pixels, VIRTUAL);
    memcpy(f.data + 56, f.data + 40, 16);
    check_blob(&f, f.pos, FDT_INVALID, "reserve.overlap", 56);
    fixture(&f, (uintptr_t)fb.pixels, VIRTUAL);
    f.data[77] = 1;
    check_blob(&f, f.pos, FDT_INVALID, "node.padding", 77);
    f.data[77] = 0;
    size_t pad = f.compatible + 12 + sizeof("simple-framebuffer");
    f.data[pad] = 1;
    check_blob(&f, f.pos, FDT_INVALID, "prop.padding", pad);
    assert(parse_fdt(f.data, f.pos, &t) == FDT_INVALID && t.depth == 3);
}

static void padded_trees(void)
{
    struct fixture f;
    struct tree t;
    const uint64_t base = 1ULL << 42;
    fixture(&f, base, PADDED_BOARD);
    assert(f.pos <= sizeof(f.data));
    struct fixture copy = f;
    for (size_t i = 0; i < f.pos; i++)
        assert(diagnose_fdt(f.data, i, &t) == FDT_INVALID && !t.padding.nonzero);
    assert(parse_fdt(f.data, f.pos, &t) == FDT_INVALID && !strcmp(t.error, "prop.padding"));
    assert(t.offset == 0x77 && t.depth == 1);
    assert(diagnose_fdt(f.data, f.pos, &t) == FDT_NONCONFORMING && !t.canonical && !t.error);
    assert(t.padding.nonzero == 4 && t.padding.offset == 0x77 && t.padding.depth == 1);
    assert(!strcmp(t.padding.first, "prop.padding") && !memcmp(f.data, copy.data, f.pos));
    assert(t.j615 && t.t8122 && t.chosen && t.active && t.simple && t.fb_list && t.single_reg);
    assert(t.has_stride && t.has_format && t.stride == 11520 && t.layout == RGB10);
    assert(t.width == 2880 && t.height == 1800 && t.count == 6 && t.reservations == 2);
    assert(t.declarations == 4 && t.nodes[0].kind == RAM && t.nodes[0].status == DT_DEFAULT);
    assert(t.nodes[1].kind == RESERVED && t.nodes[1].status == DT_DISABLED &&
           t.nodes[1].no_map && t.nodes[1].tuples == 2 && t.nodes[1].first == 3);
    assert(t.nodes[2].status == DT_OKAY && t.nodes[2].reusable && !t.nodes[2].tuples);
    assert(t.nodes[3].kind == SCANOUT && t.ranges[5].base == base && t.ranges[5].bytes == 0x13c6800);
#ifdef COMPARE_LIBFDT
    assert(!fdt_check_full(f.data, f.pos));
    puts("PASS: same synthetic 0x77 blob accepted by libfdt, diagnostic only in Hanza");
#endif

    // The warning survives a later fatal error, but cannot mask or replace it.
    const struct { size_t field; uint32_t value; const char *code; size_t at; } bad[] = {
        {0x78, 0xfc, "token.unknown", 0x78},
        {f.compatible + 4, UINT32_MAX, "prop.length", f.compatible + 4},
        {f.compatible + 8, UINT32_MAX, "prop.nameoff", f.compatible + 8},
        {f.status + 4, 8, "prop.string", f.status},
        {f.status + 12, 0, "prop.string", f.status},
        {f.stride + 8, 11, "prop.string", f.stride + 4},
        {f.strings - 4, 4, "token.missing-end", f.strings - 4},
        {f.strings - 8, 9, "token.end", f.strings - 8},
    };
    for (size_t i = 0; i < sizeof(bad) / sizeof(*bad); i++) {
        f = copy;
        put32(f.data + bad[i].field, bad[i].value);
        assert(diagnose_fdt(f.data, f.pos, &t) == FDT_INVALID && t.padding.offset == 0x77);
        assert(!t.canonical && t.offset == bad[i].at && !strcmp(t.error, bad[i].code));
    }
    f = copy;
    put32(f.data + f.second_reg + 12, 0);
    assert(diagnose_fdt(f.data, f.pos, &t) == FDT_UNSUPPORTED && !strcmp(t.error, "range.empty"));
    assert(t.offset == f.second_reg && t.depth == 3 && t.padding.nonzero == 4);
    f = copy;
    memset(f.data + f.second_reg, 0xff, 8);
    assert(diagnose_fdt(f.data, f.pos, &t) == FDT_UNSUPPORTED && !strcmp(t.error, "range.overflow"));
    assert(t.offset == f.second_reg);
    f = copy;
    memset(f.data + 40, 0xff, 8);
    check_blob(&f, f.pos, FDT_INVALID, "range.overflow", 40);
    f = copy;
    memset(f.data + 0x5c, 1, f.strings - 0x5c);
    check_blob(&f, f.pos, FDT_INVALID, "node.name", 0x58);
    f = copy;
    memmove(f.data + 1, f.data, f.pos);
    assert(diagnose_fdt(f.data + 1, f.pos, &t) == FDT_INVALID && !strcmp(t.error, "header.alignment"));
}

static void metadata(void)
{
    struct descriptor d = {.physical = 0x4000, .pages = 2, .type = EfiBootServicesData};
    struct efi_memory_map map = {&d, sizeof(d), sizeof(d), 1};
    assert(smoke_ram(&map, 0x4000, 8192, false));
    assert(!smoke_ram(&map, 0x4000, 8193, false));
    assert(!smoke_ram(&map, 0x3ff8, 40, false));
    assert(!smoke_ram(&map, UINTPTR_MAX - 7, 40, false));
    d.attributes = EFI_MEMORY_RP;
    assert(!smoke_ram(&map, 0x4000, 40, false));
    d.attributes = 0;
    for (d.type = 0; d.type <= 16; d.type++)
        assert(smoke_ram(&map, 0x4000, 40, false) ==
               (d.type == 2 || d.type == 4 || d.type == 6 || d.type == 9));
}

int main(void)
{
    cpu();
    display();
    reservations();
    trees();
    encodings();
    padded_trees();
#ifdef COMPARE_LIBFDT
    setters();
#endif
    metadata();
    puts("PASS: EL, MMU, granule, AT, framebuffer bounds, masks, EFI reservations and bounded DTB");
}
