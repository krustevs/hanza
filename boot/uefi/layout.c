#include "apple.h"

bool smoke_bounds(const struct framebuffer *fb)
{
    // Check the product in pixels before converting to bytes. An aperture
    // larger than the advertised rows does not establish the real pitch.
    uintptr_t base = (uintptr_t)fb->pixels;
    return base && !(base % 4) && fb->width >= 320 && fb->height >= 200 &&
           fb->stride >= fb->width && fb->bytes <= UINTPTR_MAX - base &&
           fb->bytes <= 64 * 1024 * 1024 &&
           (uint64_t)fb->stride * fb->height <= fb->bytes / 4;
}

// Only the reviewed virtual profile has a positive case. A DT reservation
// alone has no owner, and never replaces the EFI and translation checks.
bool smoke_layout(const struct tree *t, const struct framebuffer *fb)
{
    if (!t->canonical || t->fb_list || !t->virt || t->ambiguous || t->count != 3 ||
        !smoke_bounds(fb) || !valid_framebuffer(fb) ||
        fb->width != t->width || fb->height != t->height ||
        (uint64_t)fb->stride * 4 != t->stride || (fb->bgr ? BGRX : RGBX) != t->layout)
        return false;
    uint64_t base = (uintptr_t)fb->pixels;
    unsigned ram = 0, reserved = 0, scanout = 0;
    for (size_t i = 0; i < t->count; i++) {
        const struct region *r = &t->ranges[i];
        if (r->kind == SCANOUT && r->base != base)
            return false;
        if (r->base >= base + fb->bytes || base >= r->base + r->bytes)
            continue;
        if (r->kind == RAM) {
            if (r->base > base || r->base + r->bytes < base + fb->bytes)
                return false;
            ram++;
        } else {
            if (r->base != base || r->bytes != fb->bytes)
                return false;
            if (r->kind == SCANOUT)
                scanout++;
            else if (r->kind == MEMRESERVE)
                reserved++;
            else
                return false; // Unidentified reserved-memory owner.
        }
    }
    return ram == 1 && reserved == 1 && scanout == 1;
}
