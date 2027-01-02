#include "fdt.h"

static uint32_t word(const uint8_t *p)
{
    return (uint32_t)p[0] << 24 | (uint32_t)p[1] << 16 | (uint32_t)p[2] << 8 | p[3];
}

static uint64_t cells(const uint8_t *p, unsigned n)
{
    return n == 1 ? word(p) : ((uint64_t)word(p) << 32) | word(p + 4);
}

uint32_t fdt_size(const uint8_t *p)
{
    uint32_t size = word(p + 4);
    return word(p) == 0xd00dfeed && size >= FDT_HEADER && size <= FDT_LIMIT ? size : 0;
}

// Strings never leave the parser. A bounded name can include a unit address.
static bool match(const uint8_t *p, size_t n, const char *s, bool unit)
{
    size_t i = 0;
    while (i < n && s[i] && p[i] == s[i])
        i++;
    return !s[i] && (i == n || (unit && p[i] == '@' && i + 1 < n));
}

static bool string(const uint8_t *p, size_t n, const char *s)
{
    return n && !p[n - 1] && match(p, n - 1, s, false);
}

static bool add(struct tree *t, enum region_kind kind, uint64_t base, uint64_t bytes)
{
    if (!bytes || bytes > UINT64_MAX - base || t->count == FDT_RANGES)
        return false;
    t->ranges[t->count++] = (struct region){kind, base, bytes};
    return true;
}

enum role { ROOT, CHOSEN, POOL, CHILD, MEMORY, FRAMEBUFFER, OTHER };
struct node {
    enum role role;
    unsigned address, size, seen;
    bool children, inactive, simple, translated, restricted;
    const uint8_t *reg;
    size_t length;
    uint32_t width, height, stride;
    enum pixel_layout layout;
};

static bool property(struct tree *t, struct node *node, const uint8_t *name, size_t len,
                     const uint8_t *p, size_t n)
{
    if (node->children)
        return false;
    if (node->role == OTHER)
        return true;

    enum field { ADDRESS, SIZE, REG, COMPATIBLE, STATUS, RANGES, NO_MAP, REUSABLE,
                 FORMAT, WIDTH, HEIGHT, STRIDE, FIELD_COUNT };
    static const char *const keys[] = {
        "#address-cells", "#size-cells", "reg", "compatible", "status", "ranges",
        "no-map", "reusable", "format", "width", "height", "stride"
    };
    unsigned key = 0;
    while (key < FIELD_COUNT && !match(name, len, keys[key], false))
        key++;
    if (key == FIELD_COUNT)
        return true;
    if (node->seen & (1u << key))
        return false;
    node->seen |= 1u << key;
    if ((key == ADDRESS || key == SIZE || key >= WIDTH) && n != 4)
        return false;
    switch (key) {
    case ADDRESS: node->address = word(p); break;
    case SIZE: node->size = word(p); break;
    case REG:
        node->reg = p;
        node->length = n;
        break;
    case COMPATIBLE:
        if (!n || p[n - 1])
            return false;
        if (node->role == ROOT)
            t->virt = string(p, n, "linux,dummy-virt");
        node->simple = string(p, n, "simple-framebuffer");
        break;
    case STATUS:
        node->inactive = !string(p, n, "okay") && !string(p, n, "ok");
        break;
    case RANGES: node->translated = n != 0; break;
    case NO_MAP:
    case REUSABLE: node->restricted = true; break;
    case FORMAT:
        if (string(p, n, "x8r8g8b8"))
            node->layout = BGRX;
        if (string(p, n, "x8b8g8r8"))
            node->layout = RGBX;
        if (string(p, n, "x2r10g10b10"))
            node->layout = RGB10;
        break;
    case WIDTH: node->width = word(p); break;
    case HEIGHT: node->height = word(p); break;
    case STRIDE: node->stride = word(p); break;
    }
    return true;
}

static enum role role(const struct node *parent, const uint8_t *p, size_t n)
{
    if (parent->role == ROOT) {
        if (match(p, n, "chosen", false))
            return CHOSEN;
        if (match(p, n, "memory", true))
            return MEMORY;
        if (match(p, n, "reserved-memory", false))
            return POOL;
    }
    if (parent->role == POOL)
        return CHILD;
    if ((parent->role == CHOSEN || parent->role == ROOT) && match(p, n, "framebuffer", true))
        return FRAMEBUFFER;
    return OTHER;
}

static bool finish(struct tree *t, const struct node *node, const struct node *parent)
{
    if (node->role == OTHER)
        return true;
    if (node->role == POOL && (node->address != parent->address || node->size != parent->size))
        t->ambiguous = true;
    if (node->inactive || node->translated || node->restricted)
        t->ambiguous = true;
    if (node->role == ROOT || node->role == POOL || node->role == CHOSEN)
        return true;
    unsigned a = parent->address, s = parent->size;
    if (a < 1 || a > 2 || s < 1 || s > 2 || parent->translated)
        return false;
    size_t stride = (a + s) * 4;
    if (!node->reg) {
        t->ambiguous = true; // Includes dynamically allocated reserved-memory nodes.
        return true;
    }
    if (!node->length || node->length % stride)
        return false;
    enum region_kind kind = node->role == MEMORY ? RAM : RESERVED;
    if (node->role == FRAMEBUFFER) {
        kind = SCANOUT;
        if (!node->simple || node->length != stride)
            t->ambiguous = true;
        t->width = node->width;
        t->height = node->height;
        t->stride = node->stride;
        t->layout = node->layout;
    }
    for (size_t i = 0; i < node->length; i += stride) {
        const uint8_t *p = node->reg + i;
        if (!add(t, kind, cells(p, a), cells(p + 4 * a, s)))
            return false;
    }
    return true;
}

enum fdt_status parse_fdt(const uint8_t *p, size_t available, struct tree *t)
{
    t->count = 0;
    t->virt = t->ambiguous = false;
    t->width = t->height = t->stride = 0;
    t->layout = UNKNOWN_PIXEL;
    if (!p || available < FDT_HEADER)
        return FDT_INVALID;
    size_t total = fdt_size(p);
    if (!total || total > available)
        return FDT_INVALID;
    if (word(p + 20) != 17 || word(p + 24) != 16)
        return FDT_UNSUPPORTED;
    size_t pos = word(p + 8), names = word(p + 12), reserve = word(p + 16);
    size_t strings = word(p + 32), bytes = word(p + 36);
    // Support canonical v17 block order only. No addition before bounding an extent.
    if (reserve < FDT_HEADER || reserve % 8 || reserve > pos || pos % 4 || bytes % 4 ||
        pos > names || bytes > names - pos || names > total || strings > total - names)
        return FDT_INVALID;
    if (strings && p[names + strings - 1])
        return FDT_INVALID;
    for (;;) {
        if (pos - reserve < 16)
            return FDT_INVALID;
        uint64_t base = cells(p + reserve, 2), size = cells(p + reserve + 8, 2);
        reserve += 16;
        if (!base && !size)
            break;
        if (!add(t, MEMRESERVE, base, size))
            return FDT_INVALID;
    }

    struct node stack[32];
    unsigned depth = 0;
    bool root = false, chosen = false, pool = false;
    size_t end = pos + bytes;
    while (pos < end) {
        uint32_t token = word(p + pos);
        pos += 4;
        if (token == 1) { // FDT_BEGIN_NODE
            if (depth == 32)
                return FDT_UNSUPPORTED;
            size_t n = 0;
            while (n < end - pos && p[pos + n])
                n++;
            if (n == end - pos || (depth ? !n : (root || n)))
                return FDT_INVALID;
            struct node *node = &stack[depth];
            *node = (struct node){.role = ROOT};
            if (depth) {
                struct node *parent = node - 1;
                parent->children = true;
                node->role = role(parent, p + pos, n);
                if (node->role == POOL) {
                    if (pool)
                        return FDT_INVALID;
                    pool = true;
                }
                if (node->role == CHOSEN) {
                    if (chosen)
                        return FDT_INVALID;
                    chosen = true;
                    node->address = parent->address;
                    node->size = parent->size;
                }
            }
            root = true;
            depth++;
            pos += n + 1;
            while (pos % 4)
                if (p[pos++])
                    return FDT_INVALID;
        } else if (token == 2) { // FDT_END_NODE
            if (!depth)
                return FDT_INVALID;
            depth--;
            if (!finish(t, &stack[depth], depth ? &stack[depth - 1] : NULL))
                return FDT_UNSUPPORTED;
        } else if (token == 3) { // FDT_PROP
            if (!depth || end - pos < 8)
                return FDT_INVALID;
            size_t n = word(p + pos), off = word(p + pos + 4);
            pos += 8;
            if (off >= strings || n > end - pos)
                return FDT_INVALID;
            const uint8_t *name = p + names + off;
            size_t len = 0;
            while (len < strings - off && len <= 127 && name[len])
                len++;
            if (!len || len > 127 || len == strings - off ||
                !property(t, &stack[depth - 1], name, len, p + pos, n))
                return FDT_INVALID;
            pos += n;
            while (pos % 4)
                if (p[pos++])
                    return FDT_INVALID;
        } else if (token == 9) { // FDT_END
            return root && !depth && pos == end ? FDT_OK : FDT_INVALID;
        } else if (token != 4) { // FDT_NOP
            return FDT_INVALID;
        }
    }
    return FDT_INVALID;
}
