#include <assert.h>
#include <stdio.h>
#include "memory_map.h"
#include "pmm.h"

#define COUNT(a) (sizeof(a) / sizeof((a)[0]))
#define HIGH 0x1000000000000ULL

// 48-byte stride, including an extension outside the v1 prefix.
struct entry {
    uint32_t type, padding;
    uint64_t start, virtual_address, pages, attributes, extra;
};

static void sparse_map(void)
{
    const struct entry input[] = {
        {.type = 7, .start = HIGH, .pages = 3, .extra = UINT64_MAX},
        {.type = 2, .start = 0x8000, .pages = 2},
        {.type = 1, .start = 0x7000, .pages = 1},
        {.type = 7, .start = 0, .pages = 7},
        {.type = 0xdead, .start = 0xa000, .pages = 1},
        {.type = 7, .start = 0xc000, .pages = 3}, // Touches framebuffer.
        {.type = 7, .start = 0xf000, .pages = 1, .attributes = 1ULL << 63},
        {.type = 7, .start = 0x10000, .pages = 1, .attributes = 0x40000},
        {.type = 7, .start = 0x11000, .pages = 1, .attributes = 0x8000},
        {.type = 3, .start = 0x12000, .pages = 1},
        {.type = 4, .start = 0x13000, .pages = 1},
        {.type = 11, .start = 0x14000, .pages = 1},
    };
    const struct efi_memory_map map = {input, sizeof(input), sizeof(*input), 1};
    const struct framebuffer fb = {.pixels = (void *)0xd004, .bytes = 256};
    struct memory_range ranges[COUNT(input)];
    size_t n = COUNT(ranges), blocks;
    assert(translate_map(&map, ranges, n, &fb, &blocks));
    assert(blocks == 10 && ranges[0].start == 0 && ranges[n - 1].start == HIGH);
    assert(boot_owns(ranges, n, 0x7f00, 0x2100));
    assert(!boot_owns(ranges, n, 0x7f00, 0x2101));
    assert(!boot_owns(ranges, n, 0x6fff, 2));
    assert(!boot_owns(ranges, n, 0xb000, 1));
    assert(!boot_owns(ranges, n, UINT64_MAX, 1));

    // Ten blocks across a huge hole take just two bytes, with guards.
    uint8_t bits[] = {0xcb, 0xff, 0xff, 0xda};
    struct pmm p;
    assert(!pmm_init(&p, ranges, n, bits + 1, 1));
    assert(bits[1] == 0xff && bits[2] == 0xff);
    assert(pmm_init(&p, ranges, n, bits + 1, 2));
    assert(p.free == blocks && !bits[1] && !bits[2]);
    assert(!pmm_free(&p, 0));
    uint64_t addresses[10];
    for (size_t i = 0; i < blocks; i++) {
        assert(pmm_alloc(&p, &addresses[i]));
        assert(addresses[i] == (i < 7 ? i * 4096 : HIGH + (i - 7) * 4096));
        assert(p.free == blocks - i - 1);
    }
    uint64_t address = 123;
    assert(!pmm_alloc(&p, &address) && address == 123);
    for (uint64_t a = 0x7000; a <= 0x15000; a += 4096)
        assert(!pmm_free(&p, a));
    assert(!pmm_free(&p, HIGH + 1) && !pmm_free(&p, HIGH + 3 * 4096));
    assert(!p.free && bits[1] == 0xff && bits[2] == 3);
    assert(pmm_free(&p, HIGH + 4096) && !pmm_free(&p, HIGH + 4096));
    assert(pmm_free(&p, 0) && p.free == 2);
    assert(pmm_alloc(&p, &address) && address == 0);
    assert(pmm_alloc(&p, &address) && address == HIGH + 4096);
    assert(!pmm_alloc(&p, &address));
    for (size_t i = blocks; i; i--)
        assert(pmm_free(&p, addresses[i - 1]));
    assert(p.free == blocks && !bits[1] && !bits[2]);
    assert(bits[0] == 0xcb && bits[3] == 0xda);
}

static void invalid_maps(void)
{
    struct entry input[] = {
        {.type = 7, .start = 0x4000, .pages = 2},
        {.type = 0, .start = 0x3000, .pages = 1},
    };
    struct efi_memory_map map = {input, sizeof(input), sizeof(*input), 1};
    struct framebuffer fb = {0};
    struct memory_range ranges[2];
    size_t blocks;
    assert(!translate_map(&map, ranges, 1, &fb, &blocks));
    assert(translate_map(&map, ranges, 2, &fb, &blocks) && blocks == 2);
    input[1].pages = 2;
    assert(!translate_map(&map, ranges, 2, &fb, &blocks)); // Overlap from below.
    input[1].start = 0x5000;
    assert(!translate_map(&map, ranges, 2, &fb, &blocks)); // Overlap from above.
    input[1] = input[0];
    assert(!translate_map(&map, ranges, 2, &fb, &blocks));

    map.size = map.stride = 40;
    assert(translate_map(&map, ranges, 2, &fb, &blocks));
    map.version++;
    assert(!translate_map(&map, ranges, 2, &fb, &blocks));
    map.version = 1;
    map.size = 0;
    assert(!translate_map(&map, ranges, 2, &fb, &blocks));
    map.size = 41;
    assert(!translate_map(&map, ranges, 2, &fb, &blocks));
    map.size = map.stride = 32;
    assert(!translate_map(&map, ranges, 2, &fb, &blocks));
    map.size = map.stride = 44;
    assert(!translate_map(&map, ranges, 2, &fb, &blocks));
    map.size = map.stride = 40;
    input[0].virtual_address = 1;
    assert(!translate_map(&map, ranges, 2, &fb, &blocks));
    input[0].virtual_address = 0;
    input[0].start++;
    assert(!translate_map(&map, ranges, 2, &fb, &blocks));
    input[0].start = UINT64_MAX - 4095;
    assert(!translate_map(&map, ranges, 2, &fb, &blocks));
    input[0].start = 0;
    input[0].pages = UINT64_MAX;
    assert(!translate_map(&map, ranges, 2, &fb, &blocks));
    input[0].pages = 0;
    assert(!translate_map(&map, ranges, 2, &fb, &blocks));

    struct pmm p;
    uint8_t bits;
    ranges[0] = (struct memory_range){0, 4096, MEMORY_RESERVED};
    assert(!pmm_init(&p, ranges, 1, &bits, 1));
    ranges[1] = (struct memory_range){0, 8192, MEMORY_USABLE};
    assert(!pmm_init(&p, ranges, 2, &bits, 1));
    ranges[1].start = 4097;
    assert(!pmm_init(&p, ranges, 2, &bits, 1));
    ranges[1].start = 8192;
    assert(!pmm_init(&p, ranges, 2, &bits, 1));
}

int main(void)
{
    sparse_map();
    invalid_maps();
    puts("PASS: sparse physical memory, bitmap accounting and malformed maps");
}
