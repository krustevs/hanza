#include "pmm.h"

static size_t blocks(const struct memory_range *r)
{
    return r->kind == MEMORY_USABLE ? (r->end - r->start) / PMM_BLOCK_SIZE : 0;
}

bool pmm_init(struct pmm *p, const struct memory_range *ranges, size_t count,
              uint8_t *bitmap, size_t bytes)
{
    if (!ranges || !bitmap || count > SIZE_MAX / sizeof(*ranges))
        return false;
    size_t total = 0;
    for (size_t i = 0; i < count; i++) {
        const struct memory_range *r = &ranges[i];
        if (r->end <= r->start || r->start % PMM_BLOCK_SIZE || r->end % PMM_BLOCK_SIZE ||
            (i && r->start < ranges[i - 1].end))
            return false;
        // Disjoint intervals in a 64-bit physical address space bound the sum.
        total += blocks(r);
    }
    if (!total || bitmap_size(total) > bytes)
        return false;
    for (size_t i = 0; i < bitmap_size(total); i++)
        bitmap[i] = 0;
    *p = (struct pmm){ranges, count, bitmap, total, total, 0};
    return true;
}

bool pmm_alloc(struct pmm *p, uint64_t *address)
{
    if (!p->free)
        return false;
    // All bits below next are busy. A free can move the search back.
    size_t first = 0, bit = p->next;
    for (size_t i = 0; i < p->count; i++) {
        const struct memory_range *r = &p->ranges[i];
        size_t limit = first + blocks(r);
        for (; bit < limit; bit++) {
            uint8_t mask = 1u << (bit % 8);
            if (p->bitmap[bit / 8] & mask)
                continue;
            p->bitmap[bit / 8] |= mask;
            p->free--;
            p->next = bit + 1;
            *address = r->start + (bit - first) * PMM_BLOCK_SIZE;
            return true;
        }
        first = limit;
    }
    return false;
}

bool pmm_free(struct pmm *p, uint64_t address)
{
    if (address % PMM_BLOCK_SIZE)
        return false;
    size_t first = 0;
    for (size_t i = 0; i < p->count; i++) {
        const struct memory_range *r = &p->ranges[i];
        if (address < r->start)
            return false;
        if (address < r->end) {
            if (r->kind != MEMORY_USABLE)
                return false;
            size_t bit = first + (address - r->start) / PMM_BLOCK_SIZE;
            uint8_t mask = 1u << (bit % 8);
            if (!(p->bitmap[bit / 8] & mask))
                return false;
            p->bitmap[bit / 8] &= ~mask;
            p->free++;
            if (bit < p->next)
                p->next = bit;
            return true;
        }
        first += blocks(r);
    }
    return false;
}
