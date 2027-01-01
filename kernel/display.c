#include "display.h"
#include "platform.h"

// Ready and accident screens, five bits per row.
static const uint8_t glyphs['z' + 1][7] = {
    ['-'] = { 0,  0,  0, 31,  0,  0,  0},
    ['.'] = { 0,  0,  0,  0,  0,  6,  6},
    ['0'] = {14, 17, 19, 21, 25, 17, 14},
    ['1'] = { 4, 12,  4,  4,  4,  4, 14},
    ['2'] = {14, 17,  1,  2,  4,  8, 31},
    ['3'] = {30,  1,  1, 14,  1,  1, 30},
    ['4'] = { 2,  6, 10, 18, 31,  2,  2},
    ['5'] = {31, 16, 16, 30,  1,  1, 30},
    ['6'] = { 6,  8, 16, 30, 17, 17, 14},
    ['7'] = {31,  1,  2,  4,  8,  8,  8},
    ['8'] = {14, 17, 17, 14, 17, 17, 14},
    ['9'] = {14, 17, 17, 15,  1,  2, 12},
    ['A'] = {14, 17, 17, 31, 17, 17, 17},
    ['B'] = {30, 17, 17, 30, 17, 17, 30},
    ['C'] = {14, 17, 16, 16, 16, 17, 14},
    ['D'] = {30, 17, 17, 17, 17, 17, 30},
    ['E'] = {31, 16, 16, 30, 16, 16, 31},
    ['F'] = {31, 16, 16, 30, 16, 16, 16},
    ['G'] = {14, 17, 16, 23, 17, 17, 15},
    ['I'] = {14,  4,  4,  4,  4,  4, 14},
    ['K'] = {17, 18, 20, 24, 20, 18, 17},
    ['L'] = {16, 16, 16, 16, 16, 16, 31},
    ['N'] = {17, 25, 25, 21, 19, 19, 17},
    ['O'] = {14, 17, 17, 17, 17, 17, 14},
    ['P'] = {30, 17, 17, 30, 16, 16, 16},
    ['R'] = {30, 17, 17, 30, 20, 18, 17},
    ['S'] = {15, 16, 16, 14,  1,  1, 30},
    ['T'] = {31,  4,  4,  4,  4,  4,  4},
    ['U'] = {17, 17, 17, 17, 17, 17, 14},
    ['W'] = {17, 17, 17, 21, 21, 21, 10},
    ['X'] = {17, 17, 10,  4, 10, 17, 17},
    ['Y'] = {17, 17, 10,  4,  4,  4,  4},
    ['Z'] = {31,  1,  2,  4,  8, 16, 31},
    ['b'] = {16, 16, 30, 17, 17, 17, 30},
    ['c'] = { 0,  0, 14, 17, 16, 17, 14},
    ['f'] = { 6,  8, 30,  8,  8,  8,  8},
    ['h'] = {16, 16, 30, 17, 17, 17, 17},
    ['l'] = {12,  4,  4,  4,  4,  4, 14},
    ['m'] = { 0,  0, 26, 21, 21, 21, 21},
    ['s'] = { 0,  0, 15, 16, 14,  1, 30},
    ['t'] = { 8,  8, 30,  8,  8,  9,  6},
    ['x'] = { 0,  0, 17, 10,  4, 10, 17},
    ['H'] = {17, 17, 17, 31, 17, 17, 17},
    ['V'] = {17, 17, 17, 17, 17, 10,  4},
    ['M'] = {17, 27, 21, 21, 17, 17, 17},
    ['y'] = { 0,  0, 17, 17, 15,  1, 14},
    ['a'] = { 0,  0, 14,  1, 15, 17, 15},
    ['d'] = { 1,  1, 15, 17, 17, 17, 15},
    ['e'] = { 0,  0, 14, 17, 31, 16, 14},
    ['n'] = { 0,  0, 30, 17, 17, 17, 17},
    ['r'] = { 0,  0, 22, 25, 16, 16, 16},
    ['z'] = { 0,  0, 31,  2,  4,  8, 31},
};

static void fill(const struct framebuffer *fb, size_t x, size_t y,
                 size_t width, size_t height, uint32_t color)
{
    for (size_t row = y; row < y + height; row++)
        for (size_t col = x; col < x + width; col++)
            fb->pixels[row * fb->stride + col] = color;
}

static void text(const struct framebuffer *fb, size_t left, size_t top,
                 size_t scale, uint32_t color, const char *message)
{
    if (!scale || top + 7 * scale > fb->height)
        return;
    for (size_t i = 0; message[i] && left + (6 * i + 5) * scale <= fb->width; i++) {
        unsigned char c = message[i];
        if (c > 'z')
            continue;
        for (size_t y = 0; y < 7; y++)
            for (size_t x = 0; x < 5; x++)
                if (glyphs[c][y] & (16 >> x))
                    fill(fb, left + (6 * i + x) * scale, top + y * scale,
                         scale, scale, color);
    }
}

void show_message(const struct framebuffer *fb, const char *message, size_t length)
{
    size_t scale = fb->width / (8 * length);
    if (scale > fb->height / 16)
        scale = fb->height / 16;
    size_t width = (6 * length - 1) * scale;
    size_t left = (fb->width - width) / 2;
    size_t top = fb->height / 2 - 5 * scale;

    fill(fb, 0, 0, fb->width, fb->height, 0x101410);
    text(fb, left, top, scale, 0xf0fff0, message);
    for (size_t seconds = 8; seconds; seconds--) {
        fill(fb, left, top + 10 * scale, width, scale, 0x293329);
        fill(fb, left, top + 10 * scale, width * seconds / 8, scale, 0x82e082);
        wait_second();
    }
}

void format_hex(char out[19], uint64_t value)
{
    size_t n = 2;
    out[0] = '0';
    out[1] = 'x';
    for (int shift = 60; shift >= 0; shift -= 4) {
        unsigned digit = (value >> shift) & 15;
        if (digit || n > 2 || !shift)
            out[n++] = "0123456789abcdef"[digit];
    }
    out[n] = 0;
}

static uint32_t pixel(const struct framebuffer *fb, uint32_t rgb)
{
    return fb->bgr ? rgb : (rgb >> 16) | (rgb & 0xff00) | ((rgb & 255) << 16);
}

void show_accident(const struct framebuffer *fb, const struct exception *e)
{
    size_t s = fb->width / 210;
    if (s > fb->height / 116)
        s = fb->height / 116;
    size_t left = (fb->width - 166 * s) / 2;
    size_t top = (fb->height - 93 * s) / 2;
    uint32_t hot = pixel(fb, 0xff633f), white = pixel(fb, 0xf6f5f2);
    uint32_t grey = pixel(fb, 0xb4becb);
    char hex[19];

    fill(fb, 0, 0, fb->width, fb->height, pixel(fb, 0x10141a));
    text(fb, left, top, 2 * s, hot, "HANZA ACCIDENT");
    text(fb, left, top + 24 * s, s, white, e->reason);
    text(fb, left, top + 42 * s, s, grey, e->arch);
    text(fb, left + 54 * s, top + 42 * s, s, grey, "CODE");
    format_hex(hex, e->code);
    text(fb, left + 84 * s, top + 42 * s, s, white, hex);
    text(fb, left, top + 54 * s, s, grey, "PC");
    format_hex(hex, e->pc);
    text(fb, left + 54 * s, top + 54 * s, s, white, hex);
    if (e->has_address) {
        text(fb, left, top + 66 * s, s, grey, "ADDRESS");
        format_hex(hex, e->address);
        text(fb, left + 54 * s, top + 66 * s, s, white, hex);
    }
    text(fb, left, top + 86 * s, s, hot, "System halted.");
}
