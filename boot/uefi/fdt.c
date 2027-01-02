#include "fdt.h"

static uint32_t word(const uint8_t *p)
{
    return (uint32_t)p[0] << 24 | (uint32_t)p[1] << 16 | (uint32_t)p[2] << 8 | p[3];
}

static uint64_t cells(const uint8_t *p, unsigned n)
{
    return n == 1 ? word(p) : ((uint64_t)word(p) << 32) | word(p + 4);
}

static enum fdt_status reject(struct tree *t, enum fdt_status status, const char *code, size_t off)
{
    t->error = code;
    t->offset = off;
    return status;
}

enum fdt_status read_fdt_header(const uint8_t *p, size_t available, struct tree *t)
{
    t->error = NULL;
    t->depth = t->offset = 0;
    t->header = (struct fdt_header){0};
    if (!p || available < FDT_HEADER)
        return reject(t, FDT_INVALID, "header.short", 0);
    if (word(p) != 0xd00dfeed)
        return reject(t, FDT_INVALID, "header.magic", 0);
    t->header = (struct fdt_header){
        .total = word(p + 4), .version = word(p + 20), .compatible = word(p + 24),
        .reserve = word(p + 16), .structure = word(p + 8), .bytes = word(p + 36),
        .names = word(p + 12), .strings = word(p + 32)
    };
    if (t->header.total < FDT_HEADER || t->header.total > FDT_LIMIT)
        return reject(t, FDT_INVALID, "header.size", 4);
    return FDT_OK;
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

static const char *add(struct tree *t, enum region_kind kind, uint64_t base, uint64_t bytes)
{
    if (!bytes)
        return "range.empty";
    if (bytes > UINT64_MAX - base)
        return "range.overflow";
    if (t->count == FDT_RANGES)
        return "limit.ranges";
    if (kind == MEMRESERVE) {
        for (size_t i = 0; i < t->count; i++) {
            const struct region *r = &t->ranges[i];
            if (base < r->base + r->bytes && r->base < base + bytes)
                return "reserve.overlap";
        }
    }
    t->ranges[t->count++] = (struct region){kind, base, bytes};
    return NULL;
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

static const char *property(struct tree *t, struct node *node, const uint8_t *name, size_t len,
                            const uint8_t *p, size_t n)
{
    if (node->children)
        return "prop.after-child";
    if (node->role == OTHER)
        return NULL;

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
        return NULL;
    if (node->seen & (1u << key))
        return "prop.duplicate";
    node->seen |= 1u << key;
    if ((key == ADDRESS || key == SIZE || key >= WIDTH) && n != 4)
        return "prop.scalar-size";
    switch (key) {
    case ADDRESS: node->address = word(p); break;
    case SIZE: node->size = word(p); break;
    case REG:
        node->reg = p;
        node->length = n;
        break;
    case COMPATIBLE:
        if (!n || p[n - 1])
            return "prop.compatible";
        if (node->role == ROOT)
            t->virt = string(p, n, "linux,dummy-virt");
        // DTSpec 2.3.1: compatible is an ordered string list. Only exact
        // single strings are eligible for the original virtual profile.
        for (size_t i = 0; i < n;) {
            size_t start = i;
            while (i < n && p[i])
                i++;
            size_t length = i - start;
            if (i == n || !length)
                return "prop.compatible-empty";
            i++;
            if (node->role == ROOT) {
                t->j615 |= match(p + start, length, "apple,j615", false);
                t->t8122 |= match(p + start, length, "apple,t8122", false);
            }
            if (node->role == FRAMEBUFFER &&
                match(p + start, length, "simple-framebuffer", false))
                node->simple = true;
        }
        if (node->simple && !string(p, n, "simple-framebuffer"))
            t->fb_list = true;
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
    return NULL;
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

static const char *finish(struct tree *t, const struct node *node, const struct node *parent)
{
    if (node->role == OTHER)
        return NULL;
    if (node->role == POOL && (node->address != parent->address || node->size != parent->size))
        t->ambiguous = true;
    if (node->inactive || node->translated || node->restricted)
        t->ambiguous = true;
    if (node->role == ROOT || node->role == POOL || node->role == CHOSEN)
        return NULL;
    unsigned a = parent->address, s = parent->size;
    if (a < 1 || a > 2 || s < 1 || s > 2 || parent->translated)
        return "reg.cells-or-translation";
    size_t stride = (a + s) * 4;
    if (node->role == FRAMEBUFFER) {
        t->frames++;
        t->simple = node->simple;
        t->chosen = parent->role == CHOSEN;
        t->active = !node->inactive && !parent->inactive && !node->restricted;
        t->single_reg = node->length == stride;
    }
    if (!node->reg) {
        t->ambiguous = true; // Includes dynamically allocated reserved-memory nodes.
        return NULL;
    }
    if (!node->length || node->length % stride)
        return "reg.length";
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
        const char *error = add(t, kind, cells(p, a), cells(p + 4 * a, s));
        if (error)
            return error;
    }
    return NULL;
}

enum fdt_status parse_fdt(const uint8_t *p, size_t available, struct tree *t)
{
    t->count = t->frames = 0;
    t->virt = t->ambiguous = t->canonical = t->j615 = t->t8122 = false;
    t->fb_list = t->chosen = t->simple = t->active = t->single_reg = false;
    t->width = t->height = t->stride = 0;
    t->layout = UNKNOWN_PIXEL;
    enum fdt_status status = read_fdt_header(p, available, t);
    if (status != FDT_OK)
        return status;
    const struct fdt_header *h = &t->header;
    size_t total = h->total;
    if (total > available)
        return reject(t, FDT_INVALID, "header.truncated", 4);
    if (h->version < 17)
        return reject(t, FDT_UNSUPPORTED, "header.version", 20);
    if (h->compatible < 16 || h->compatible > 17 || (h->version == 17 && h->compatible != 16))
        return reject(t, FDT_UNSUPPORTED, "header.compat", 24);

    // DTSpec 5: preferred order is not a disjointness check. Bound both
    // fixed extents, then cap the variable list at the next block or EOF.
    size_t pos = h->structure, names = h->names, reserve = h->reserve;
    size_t strings = h->strings, bytes = h->bytes;
    if (pos < FDT_HEADER || pos % 4 || pos > total)
        return reject(t, FDT_INVALID, "struct.offset", 8);
    if (bytes % 4 || !bytes || bytes > total - pos)
        return reject(t, FDT_INVALID, "struct.size", 36);
    if (names < FDT_HEADER || names > total)
        return reject(t, FDT_INVALID, "strings.offset", 12);
    if (strings > total - names)
        return reject(t, FDT_INVALID, "strings.size", 32);
    size_t end = pos + bytes, names_end = names + strings;
    if (strings && pos < names_end && names < end)
        return reject(t, FDT_INVALID, "strings.overlap", 12);
    if (reserve < FDT_HEADER || reserve % 8 || reserve > total)
        return reject(t, FDT_INVALID, "reserve.offset", 16);
    if ((reserve >= pos && reserve < end) || (reserve >= names && reserve < names_end))
        return reject(t, FDT_INVALID, "reserve.offset-overlap", 16);
    size_t limit = pos > reserve ? pos : total;
    if (strings && names > reserve && names < limit)
        limit = names;
    t->canonical = h->version == 17 && reserve < pos && end <= names;
    if (strings && p[names_end - 1])
        return reject(t, FDT_INVALID, "strings.tail", names_end - 1);
    for (;;) {
        if (limit - reserve < 16)
            return reject(t, FDT_INVALID, "reserve.unterminated", 16);
        uint64_t base = cells(p + reserve, 2), size = cells(p + reserve + 8, 2);
        reserve += 16;
        if (!base && !size)
            break;
        const char *error = add(t, MEMRESERVE, base, size);
        if (error)
            return reject(t, t->count == FDT_RANGES ? FDT_UNSUPPORTED : FDT_INVALID,
                          error, reserve - 16);
    }

    struct node stack[32];
    unsigned depth = 0;
    bool root = false, chosen = false, pool = false;
    while (pos < end) {
        t->depth = depth;
        size_t at = pos;
        uint32_t token = word(p + pos);
        pos += 4;
        if (token == 1) { // FDT_BEGIN_NODE
            if (depth == 32)
                return reject(t, FDT_UNSUPPORTED, "limit.depth", at);
            size_t n = 0;
            while (n < end - pos && p[pos + n])
                n++;
            if (n == end - pos || (depth ? !n : (root || n)))
                return reject(t, FDT_INVALID, "node.name", at);
            struct node *node = &stack[depth];
            *node = (struct node){.role = ROOT};
            if (depth) {
                struct node *parent = node - 1;
                parent->children = true;
                node->role = role(parent, p + pos, n);
                if (node->role == POOL) {
                    if (pool)
                        return reject(t, FDT_INVALID, "node.pool-duplicate", at);
                    pool = true;
                }
                if (node->role == CHOSEN) {
                    if (chosen)
                        return reject(t, FDT_INVALID, "node.chosen-duplicate", at);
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
                    return reject(t, FDT_INVALID, "node.padding", pos - 1);
        } else if (token == 2) { // FDT_END_NODE
            if (!depth)
                return reject(t, FDT_INVALID, "node.unmatched-end", at);
            depth--;
            const struct node *node = &stack[depth];
            const char *error = finish(t, node, depth ? node - 1 : NULL);
            if (error)
                return reject(t, FDT_UNSUPPORTED, error, node->reg ? (size_t)(node->reg - p) : at);
        } else if (token == 3) { // FDT_PROP
            if (!depth || end - pos < 8)
                return reject(t, FDT_INVALID, "prop.header", at);
            size_t n = word(p + pos), off = word(p + pos + 4);
            pos += 8;
            if (off >= strings)
                return reject(t, FDT_INVALID, "prop.nameoff", at + 8);
            if (n > end - pos)
                return reject(t, FDT_INVALID, "prop.length", at + 4);
            const uint8_t *name = p + names + off;
            size_t len = 0;
            while (len < strings - off && len <= 127 && name[len])
                len++;
            if (!len || len > 127 || len == strings - off)
                return reject(t, FDT_INVALID, "prop.name", at + 8);
            const char *error = property(t, &stack[depth - 1], name, len, p + pos, n);
            if (error)
                return reject(t, FDT_INVALID, error, at);
            pos += n;
            while (pos % 4)
                if (p[pos++])
                    return reject(t, FDT_INVALID, "prop.padding", pos - 1);
        } else if (token == 9) { // FDT_END
            if (!root || depth || pos != end)
                return reject(t, FDT_INVALID, "token.end", at);
            return FDT_OK;
        } else if (token != 4) { // FDT_NOP
            return reject(t, FDT_INVALID, "token.unknown", at);
        }
    }
    return reject(t, FDT_INVALID, "token.missing-end", end - 4);
}
