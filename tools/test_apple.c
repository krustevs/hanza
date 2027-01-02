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
    for (size_t n = 0; n < f.pos; n++)
        assert(parse_fdt(f.data, n, &t) == FDT_INVALID);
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
        if (parse_fdt(f.data, f.pos, &t) == FDT_OK)
            (void)smoke_layout(&t, &fb);
    }
}

// Optional differential run against the host libfdt. No EFI linkage.
#ifdef COMPARE_LIBFDT
extern int fdt_check_full(const void *fdt, size_t bufsize);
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
#ifdef COMPARE_LIBFDT
    int rc = fdt_check_full(f->data, n);
    printf("%-26s offset=%04zx  fdt_check_full=%d\n", error ? error : "accepted", offset, rc);
    if (status == FDT_OK)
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
        {8, 73, "struct.offset", 8}, {36, UINT32_MAX, "struct.size", 36},
        {12, 72, "strings.overlap", 12}, {32, UINT32_MAX, "strings.size", 32},
        {16, 44, "reserve.offset", 16}, {16, 80, "reserve.offset-overlap", 16},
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
        check_blob(&f, f.pos, FDT_INVALID, bad[i].code, bad[i].at);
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
    metadata();
    puts("PASS: EL, MMU, granule, AT, framebuffer bounds, masks, EFI reservations and bounded DTB");
}
