#ifndef HANZA_TEST_TREE_H
#define HANZA_TEST_TREE_H

// Synthetic virt ramfb description for the disposable EDK II guest and host tests.
#include <stdint.h>
#include <stddef.h>

struct fixture {
    uint8_t data[1024];
    size_t pos, first_property, stride, frame, strings, compatible, status, second_reg;
};

static void put32(uint8_t *p, uint32_t n)
{
    for (unsigned i = 0; i < 4; i++)
        p[i] = n >> (24 - 8 * i);
}

static void emit(struct fixture *f, uint32_t n)
{
    put32(f->data + f->pos, n);
    f->pos += 4;
}

static void literal(struct fixture *f, const char *s)
{
    do {
        f->data[f->pos++] = *s;
    } while (*s++);
    while (f->pos % 4)
        f->data[f->pos++] = 0;
}

static void begin(struct fixture *f, const char *s)
{
    emit(f, 1);
    literal(f, s);
}

static void prop(struct fixture *f, unsigned offset, unsigned n)
{
    emit(f, 3);
    emit(f, n);
    emit(f, offset);
}

static void scalar(struct fixture *f, unsigned offset, unsigned n)
{
    prop(f, offset, 4);
    emit(f, n);
}

enum fixture_kind { VIRTUAL, EXTRA_RESERVED, APPLE_LIST, FB_LIST, PADDED_BOARD };

static void string_prop(struct fixture *f, unsigned offset, const char *s, size_t bytes)
{
    prop(f, offset, bytes);
    for (size_t i = 0; i < bytes; i++)
        f->data[f->pos++] = s[i];
    while (f->pos % 4)
        f->data[f->pos++] = 0;
}

static void fixture(struct fixture *f, uint64_t base, enum fixture_kind kind)
{
    static const char names[] = "#address-cells\0#size-cells\0compatible\0reg\0width\0height\0stride\0"
                                "format\0ranges\0status\0no-map\0reusable\0model";
    int padded = kind == PADDED_BOARD, apple = kind == APPLE_LIST || padded;
    uint64_t reserved = padded ? 0x41000000 : base;
    f->pos = 40;
    emit(f, reserved >> 32);
    emit(f, reserved);
    emit(f, 0);
    emit(f, 0x300000);
    if (padded) {
        emit(f, 0);
        emit(f, 0x42000000);
        emit(f, 0);
        emit(f, 0x10000);
    }
    for (unsigned i = 0; i < 4; i++)
        emit(f, 0);
    size_t structure = f->pos;
    begin(f, "");
    f->first_property = f->pos;
    if (padded) {
        // Recreate the offset and depth only. The physical property is unknown.
        string_prop(f, 99, "test-board", sizeof("test-board"));
        f->data[f->pos - 1] = 0x5a;
    }
    scalar(f, 0, 2);
    scalar(f, 15, 2);
    static const char board[] = "apple,j615\0apple,t8122\0apple,arm-platform";
    if (apple)
        string_prop(f, 27, board, sizeof(board));
    else
        string_prop(f, 27, "linux,dummy-virt", sizeof("linux,dummy-virt"));
    begin(f, "memory@40000000");
    prop(f, 38, 16);
    emit(f, 0);
    emit(f, 0x40000000);
    emit(f, 0);
    emit(f, 0x20000000);
    emit(f, 2);
    if (kind == EXTRA_RESERVED || padded) {
        begin(f, "reserved-memory");
        scalar(f, 0, 2);
        scalar(f, 15, 2);
        prop(f, 69, 0);
        begin(f, padded ? "pool" : "display");
        if (padded) {
            f->data[f->pos - 3] = 1;
            f->data[f->pos - 1] = 2;
            f->status = f->pos;
            string_prop(f, 76, "disabled", sizeof("disabled"));
            f->data[f->pos - 2] = 3;
            prop(f, 83, 0);
        }
        prop(f, 38, padded ? 32 : 16);
        emit(f, base >> 32);
        emit(f, base);
        emit(f, 0);
        emit(f, 0x300000);
        if (padded) {
            f->second_reg = f->pos;
            emit(f, 0);
            emit(f, 0x44000000);
            emit(f, 0);
            emit(f, 0x2000);
            emit(f, 2);
            begin(f, "dynamic");
            string_prop(f, 76, "okay", sizeof("okay"));
            prop(f, 90, 0);
        }
        emit(f, 2);
        emit(f, 2);
    }
    begin(f, "chosen");
    if (apple) {
        scalar(f, 0, 2);
        scalar(f, 15, 2);
        prop(f, 69, 0);
    }
    begin(f, "framebuffer");
    f->compatible = f->pos;
    static const char list[] = "apple,simple-framebuffer\0simple-framebuffer";
    if (apple || kind == FB_LIST)
        string_prop(f, 27, list, sizeof(list));
    else
        string_prop(f, 27, "simple-framebuffer", sizeof("simple-framebuffer"));
    prop(f, 38, 16);
    f->frame = f->pos;
    emit(f, base >> 32);
    emit(f, base);
    emit(f, 0);
    emit(f, padded ? 2880 * 1800 * 4 : 0x300000);
    scalar(f, 42, padded ? 2880 : 800);
    scalar(f, 48, padded ? 1800 : 600);
    scalar(f, 55, padded ? 2880 * 4 : 3200);
    f->stride = f->pos - 4;
    if (apple)
        string_prop(f, 62, "x2r10g10b10", sizeof("x2r10g10b10"));
    else
        string_prop(f, 62, "x8r8g8b8", sizeof("x8r8g8b8"));
    emit(f, 2);
    emit(f, 2);
    emit(f, 2);
    emit(f, 9);
    f->strings = f->pos;
    for (size_t i = 0; i < sizeof(names); i++)
        f->data[f->pos++] = names[i];
    put32(f->data, 0xd00dfeed);
    put32(f->data + 4, f->pos);
    put32(f->data + 8, structure);
    put32(f->data + 12, f->strings);
    put32(f->data + 16, 40);
    put32(f->data + 20, 17);
    put32(f->data + 24, 16);
    put32(f->data + 28, 0);
    put32(f->data + 32, sizeof(names));
    put32(f->data + 36, f->strings - structure);
}

#endif
