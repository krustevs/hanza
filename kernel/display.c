#include "display.h"
#ifndef HANZA_APPLE_SMOKE
#include "platform.h"
#endif
#include "sprite.h"

// Ready and accident screens, five bits per row.
static const uint8_t glyphs['z' + 1][7] = {
    ['/'] = { 1,  1,  2,  4,  8, 16, 16},
    ['i'] = { 4,  0, 12,  4,  4,  4, 14},
    ['k'] = {16, 16, 18, 20, 24, 20, 18},
    ['o'] = { 0,  0, 14, 17, 17, 17, 14},
    ['p'] = { 0,  0, 30, 17, 30, 16, 16},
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

static uint32_t pixel(const struct framebuffer *fb, uint32_t rgb)
{
    return fb->bgr ? rgb : (rgb >> 16) | (rgb & 0xff00) | ((rgb & 255) << 16);
}

#ifdef SPRITE_WIDTH
#define ROW_BYTES ((SPRITE_WIDTH + 1) / 2)
_Static_assert(sizeof(sprite) == ROW_BYTES * SPRITE_HEIGHT, "Incomplete sprite");

static size_t fit_sprite(size_t width, size_t height)
{
    size_t x = width / SPRITE_WIDTH, y = height / SPRITE_HEIGHT;
    return x < y ? x : y;
}

static void draw_sprite(const struct framebuffer *fb, size_t left, size_t top,
                        size_t scale, bool accident)
{
    static const uint32_t colors[2][5] = {
#ifdef HANZA_APPLE_SMOKE
        {0, 0x404040, 0xbababa, 0x757575, 0xffffff},
#else
        {0, 0x244a3c, 0x35ac92, 0x22b14c, 0xffffff},
        {0, 0x80392f, 0xff633f, 0xffab58, 0xfff2de},
#endif
    };
    if (!scale || left > fb->width || top > fb->height ||
        scale > fit_sprite(fb->width - left, fb->height - top))
        return;
    for (size_t y = 0; y < SPRITE_HEIGHT; y++) {
        for (size_t x = 0; x < SPRITE_WIDTH; x++) {
            uint8_t pair = sprite[y * ROW_BYTES + x / 2];
            unsigned index = x % 2 ? pair & 15 : pair >> 4;
            if (index && index < 5)
                fill(fb, left + x * scale, top + y * scale,
                     scale, scale, pixel(fb, colors[accident][index]));
        }
    }
}
#endif

void show_message(const struct framebuffer *fb, const char *message, size_t length)
{
    size_t scale = fb->width / (8 * length);
    if (scale > fb->height / 20)
        scale = fb->height / 20;
    size_t width = (6 * length - 1) * scale;
    size_t left = (fb->width - width) / 2;
    size_t above = 0;
#ifdef HANZA_APPLE_SMOKE
    // Use only the low 24 bits common to RGBx, BGRx and X2R10G10B10.
    fill(fb, 0, 0, fb->width, fb->height, 0);
#ifdef SPRITE_WIDTH
    size_t art = fit_sprite(fb->width / 3, fb->height / 3);
    above = SPRITE_HEIGHT * art + fb->height / 14;
#endif
    size_t top = (fb->height - above - 7 * scale) / 2;
#ifdef SPRITE_WIDTH
    draw_sprite(fb, (fb->width - SPRITE_WIDTH * art) / 2, top, art, false);
#endif
    text(fb, left, top + above, scale, pixel(fb, 0xffffff), message);
#else
#ifdef SPRITE_WIDTH
    size_t art = fit_sprite(fb->width / 2, 2 * (size_t)fb->height / 5);
    above = SPRITE_HEIGHT * art + 6 * scale;
#endif
    size_t top = (fb->height - above - 12 * scale) / 2;
    fill(fb, 0, 0, fb->width, fb->height, pixel(fb, 0x071b18));
#ifdef SPRITE_WIDTH
    draw_sprite(fb, (fb->width - SPRITE_WIDTH * art) / 2, top, art, false);
#endif
    top += above;
    text(fb, left, top, scale, pixel(fb, 0xd5fff0), message);

    // One module of space between each of the eight seconds.
    size_t step = (width + scale) / 8;
    for (size_t seconds = 8; seconds; seconds--) {
        for (size_t i = 0; i < 8; i++)
            fill(fb, left + i * step, top + 11 * scale, step - scale, scale,
                 pixel(fb, i < seconds ? 0x34a68d : 0x214638));
        wait_second();
    }
#endif
}

#ifndef HANZA_APPLE_SMOKE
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

void show_accident(const struct framebuffer *fb, const struct exception *e)
{
#ifdef SPRITE_WIDTH
    size_t s = fb->width / 248;
#else
    size_t s = fb->width / 210;
#endif
    if (s > fb->height / 116)
        s = fb->height / 116;
    size_t width = 166 * s;
#ifdef SPRITE_WIDTH
    size_t art = fit_sprite(52 * s, 64 * s);
    size_t side = (16 * s) + SPRITE_WIDTH * art;
    width += side;
#endif
    size_t left = (fb->width - width) / 2;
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
#ifdef SPRITE_WIDTH
    // Diagnostics take priority. Draw the optional artwork last.
    draw_sprite(fb, left + 182 * s, (fb->height - SPRITE_HEIGHT * art) / 2, art, true);
#endif
}
#endif
