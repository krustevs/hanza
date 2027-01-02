#include "hvmm.h"
#include "irq.h"
#include "exception.h"
#include "mmu.h"
#include "platform.h"

// Private to this single-CPU experiment. Never expose these slots as an ABI.
#define SLOT_A (1ULL << 38)
#define SLOT_B (SLOT_A + PAGE_BYTES)
#define SAMPLE 0x800
#define FIRST  0x48414e5a41303031ULL
#define SECOND 0x48414e5a41303032ULL

_Static_assert(PAGE_BYTES == PMM_BLOCK_SIZE, "This probe maps one block per page");

struct tables {
    uint8_t *pool;
    size_t used, bytes;
    uint64_t limit;
};

static bool valid_page(const struct tables *t, uintptr_t va, uint64_t pa)
{
    return va && va < VA_LIMIT && pa < t->limit && !((va | pa) % PAGE_BYTES);
}

static void *reserve(struct tables *t)
{
    if (t->bytes - t->used < PAGE_BYTES)
        return NULL;
    uint64_t *page = (void *)(t->pool + t->used);
    t->used += PAGE_BYTES;
    for (size_t i = 0; i < PAGE_BYTES / sizeof(*page); i++)
        page[i] = 0;
    return page;
}

// Only walk our own four levels of 512 entries. Convert a table PA back
// to a pointer through the pinned pool, never through arbitrary RAM.
static volatile uint64_t *leaf(struct tables *t, uintptr_t va, bool create)
{
    volatile uint64_t *table = (void *)t->pool;
    for (int shift = 39; shift > 12; shift -= 9) {
        volatile uint64_t *entry = &table[(va >> shift) & 511];
        if (!*entry) {
            void *next = create ? reserve(t) : NULL;
            if (!next)
                return NULL;
            *entry = mmu_table((uintptr_t)next);
        }
        uint64_t descriptor = *entry;
        uint64_t pa = mmu_address(descriptor);
        uint64_t offset = pa - (uintptr_t)t->pool;
        if (offset < 2 * PAGE_BYTES || offset >= t->used || offset % PAGE_BYTES ||
            !mmu_matches(descriptor, mmu_table(pa)))
            return NULL;
        table = (void *)(t->pool + offset);
    }
    return &table[(va >> 12) & 511];
}

// Build only the live subset of the handoff. Include both partial end pages
// for the unaligned pool allocation containing the range list and bitmap.
static bool pin(struct tables *t, uintptr_t base, size_t bytes, enum access access)
{
    if (!bytes || base >= VA_LIMIT || bytes > VA_LIMIT - base)
        return false;
    for (uintptr_t a = base - base % PAGE_BYTES; a < base + bytes; a += PAGE_BYTES) {
        if (!valid_page(t, a, a) || !mmu_handoff_page(a, access))
            return false;
        volatile uint64_t *entry = leaf(t, a, true);
        if (!entry || *entry)
            return false;
        *entry = mmu_leaf(a, access);
    }
    return true;
}

static bool prepare(struct tables *t, const struct boot_info *info)
{
    uintptr_t pool = (uintptr_t)t->pool, data = (uintptr_t)info;
    uintptr_t ranges = (uintptr_t)info->ranges, bitmap = (uintptr_t)info->bitmap;
    if (!t->limit || !valid_page(t, pool, pool) || t->bytes != POOL_PAGES * PAGE_BYTES ||
        t->bytes > VA_LIMIT - pool || t->bytes > t->limit - pool ||
        !valid_page(t, data, data) || pool <= data || pool - data < PAGE_BYTES ||
        pool - data - PAGE_BYTES != info->stack_bytes ||
        info->stack_bytes != STACK_PAGES * PAGE_BYTES ||
        bitmap < ranges || info->range_count > (bitmap - ranges) / sizeof(*info->ranges) ||
        info->bitmap_bytes > UINTPTR_MAX - bitmap)
        return false;

    // Check the entire workspace before writing even the root.
    for (uintptr_t a = pool; a < pool + t->bytes; a += PAGE_BYTES) {
        if (!mmu_handoff_page(a, DATA_RW))
            return false;
    }
    if (!reserve(t)) // Root, followed by a private, writable exception page.
        return false;
    void *state = reserve(t);
    if (!state)
        return false;
    exception_init(state, info);
    if (!pin(t, info->image_base, info->image_bytes, IMAGE_RX) ||
        !pin(t, data, PAGE_BYTES, DATA_RO) ||
        !pin(t, data + PAGE_BYTES, info->stack_bytes + t->bytes, DATA_RW) ||
        !pin(t, ranges, bitmap + info->bitmap_bytes - ranges, DATA_RW))
        return false;

    uint64_t io = serial_mmio_page();
    const struct framebuffer *fb = &info->display;
    enum access video = framebuffer_is_mmio() ? DEVICE_RW : DATA_RW;
    if ((io && !pin(t, io, PAGE_BYTES, DEVICE_RW)) ||
        (fb->pixels && !pin(t, (uintptr_t)fb->pixels, fb->bytes, video)))
        return false;

    uintptr_t pages[3];
    unsigned count = irq_pages(pages);
    if (!count || count > 3)
        return false;
    for (unsigned i = 0; i < count; i++)
        if (pages[i] % PAGE_BYTES || !pin(t, pages[i], PAGE_BYTES, DEVICE_RW))
            return false;

    // Install intermediate tables while inactive. Runtime edits touch leaves only.
    volatile uint64_t *a = leaf(t, SLOT_A, true), *b = leaf(t, SLOT_B, true);
    return a && b && !*a && !*b;
}

// Recheck pinned identity mappings without following pointers from boot_info.
// The only possible table pages are in the bounded, still resident pool.
static bool pinned(struct tables *t, uintptr_t va, enum access access)
{
    volatile uint64_t *entry = leaf(t, va, false);
    return entry && mmu_matches(*entry, mmu_leaf(va, access));
}

const struct framebuffer *hvmm_display(uintptr_t root)
{
    size_t bytes = POOL_PAGES * PAGE_BYTES;
    if (root != mmu_root() || root <= (STACK_PAGES + 1) * PAGE_BYTES ||
        root > VA_LIMIT - bytes)
        return NULL;
    struct tables t = {.pool = (void *)root, .used = bytes};
    uintptr_t data = root - (STACK_PAGES + 1) * PAGE_BYTES;
    if (!pinned(&t, data, DATA_RO))
        return NULL;
    const struct boot_info *info = (const void *)data;
    const struct framebuffer *fb = &info->display;
    uintptr_t base = (uintptr_t)fb->pixels;
    if ((uintptr_t)info->table_pool != root || !valid_framebuffer(fb) ||
        base >= VA_LIMIT || fb->bytes > VA_LIMIT - base)
        return NULL;
    enum access video = framebuffer_is_mmio() ? DEVICE_RW : DATA_RW;
    for (uintptr_t a = base - base % PAGE_BYTES; a < base + fb->bytes; a += PAGE_BYTES)
        if (!pinned(&t, a, video))
            return NULL;
    return fb;
}

// Only the two temporary slots can change. Never overwrite a valid mapping.
static bool map(struct tables *t, uintptr_t va, uint64_t pa, enum access type)
{
    if ((va != SLOT_A && va != SLOT_B) || !valid_page(t, va, pa) ||
        (type != DATA_RW && type != DATA_RO))
        return false;
    volatile uint64_t *entry = leaf(t, va, false);
    if (!entry || *entry)
        return false;
    *entry = mmu_leaf(pa, type);
    mmu_invalidate(va);
    return true;
}

static bool unmap(struct tables *t, uintptr_t va)
{
    if (va != SLOT_A && va != SLOT_B)
        return false;
    volatile uint64_t *entry = leaf(t, va, false);
    if (!entry || !*entry)
        return false;
    *entry = 0;
    mmu_invalidate(va);
    return mmu_absent(va);
}

static bool exercise(struct tables *t, struct pmm *p, struct hvmm_report *r)
{
    size_t initial = p->free;
    if (!pmm_alloc(p, &r->first) || !pmm_alloc(p, &r->second) ||
        r->first == r->second || p->free != initial - 2 ||
        r->first == SLOT_A || r->first == SLOT_B ||
        r->second == SLOT_A || r->second == SLOT_B)
        return false;

    r->va = SLOT_A;
    r->alias = SLOT_B;
    volatile uint64_t *a = (void *)(SLOT_A + SAMPLE);
    volatile uint64_t *b = (void *)(SLOT_B + SAMPLE);
    if (!mmu_absent(SLOT_A) || !mmu_absent(SLOT_B) ||
        map(t, SLOT_A, r->first + 1, DATA_RW) || map(t, SLOT_A, t->limit, DATA_RW) ||
        map(t, SLOT_A + 1, r->first, DATA_RW) || unmap(t, (uintptr_t)t->pool) ||
        !map(t, SLOT_A, r->first, DATA_RW) || map(t, SLOT_A, r->second, DATA_RW) ||
        !map(t, SLOT_B, r->first, DATA_RO))
        return false;

    *a = FIRST;
    r->observed = *b;
    if (r->observed != FIRST || !mmu_readonly((uintptr_t)b) ||
        !unmap(t, SLOT_A) || unmap(t, SLOT_A) || !map(t, SLOT_A, r->second, DATA_RW))
        return false;

    // Reusing exactly the same VA catches stale translations. B still sees
    // the first frame until explicitly moved to the second one.
    *a = SECOND;
    if (*b != FIRST || !unmap(t, SLOT_B) || !map(t, SLOT_B, r->second, DATA_RO))
        return false;
    r->remapped = *b;
    if (r->remapped != SECOND || !unmap(t, SLOT_A) || !unmap(t, SLOT_B))
        return false;

    // On failure, stop the experiment without freeing potentially live frames.
    return pmm_free(p, r->second) && pmm_free(p, r->first) && p->free == initial;
}

bool hvmm_start(const struct boot_info *info, struct pmm *p, struct hvmm_report *r)
{
    struct tables t = {info->table_pool, 0, info->pool_bytes, mmu_physical_limit()};
    if (!prepare(&t, info))
        return false;
    void *scratch = reserve(&t);
    r->previous = mmu_root();
    r->root = (uintptr_t)t.pool;
    // Two consecutive pages for architecture tables (full IDT plus GDT).
    if (!scratch || !reserve(&t) || r->root == r->previous)
        return false;
    // Two consecutive, private stack pages after all tables. Like the
    // exception page these stay pinned in the loader-owned pool until poweroff.
    r->stacks = (uintptr_t)reserve(&t);
    if (!r->stacks || !reserve(&t) || !pinned(&t, r->stacks, DATA_RW) ||
        !pinned(&t, r->stacks + PAGE_BYTES, DATA_RW))
        return false;
    mmu_activate(r->root, scratch);
    r->active = mmu_root();
    return r->active == r->root && exercise(&t, p, r) && mmu_root() == r->root;
}
