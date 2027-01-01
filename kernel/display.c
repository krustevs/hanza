#include "boot.h"
#include "platform.h"

// Only the glyphs used by the entry message, five bits per row.
static const uint8_t glyphs['z' + 1][7] = {
    ['H'] = {17, 17, 17, 31, 17, 17, 17},
    ['a'] = { 0,  0, 14,  1, 15, 17, 15},
    ['d'] = { 1,  1, 15, 17, 17, 17, 15},
    ['e'] = { 0,  0, 14, 17, 31, 16, 14},
    ['k'] = {16, 16, 17, 18, 28, 18, 17},
    ['l'] = {12,  4,  4,  4,  4,  4, 14},
    ['n'] = { 0,  0, 30, 17, 17, 17, 17},
    ['r'] = { 0,  0, 22, 25, 16, 16, 16},
    ['t'] = { 0,  8, 30,  8,  8,  9,  6},
    ['z'] = { 0,  0, 31,  2,  4,  8, 31},
};

static void fill(const struct framebuffer *fb, size_t x, size_t y,
                 size_t width, size_t height, uint32_t color)
{
    for (size_t row = y; row < y + height; row++)
        for (size_t col = x; col < x + width; col++)
            fb->pixels[row * fb->stride + col] = color;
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
    for (size_t i = 0; i < length; i++) {
        unsigned char c = message[i];
        if (c > 'z')
            continue;
        for (size_t y = 0; y < 7; y++)
            for (size_t x = 0; x < 5; x++)
                if (glyphs[c][y] & (16 >> x))
                    fill(fb, left + (6 * i + x) * scale, top + y * scale,
                         scale, scale, 0xf0fff0);
    }
    for (size_t seconds = 8; seconds; seconds--) {
        fill(fb, left, top + 10 * scale, width, scale, 0x293329);
        fill(fb, left, top + 10 * scale, width * seconds / 8, scale, 0x82e082);
        wait_second();
    }
}
