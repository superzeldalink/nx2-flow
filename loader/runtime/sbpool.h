// The pieces of one stretch of memory, given out and taken back: the tightest gap first (sbmem.c; tried on a PC by itself).
// The caller holds the lock.
#pragma once
#include <stdint.h>
#include <string.h>
enum { SB_REGIONS = 4096, SB_UNIT = 0x1000 };
typedef struct {
    uint64_t at, size, asked;
} SbRegion;
typedef struct {
    uint64_t base, size, in_use, most;
    uint32_t count;
    SbRegion r[SB_REGIONS];  // (in order of address)
} SbPool;

static inline int sb_has(const SbPool *p, uint64_t a) { return p->size && a - p->base < p->size; }
static inline uint32_t sb_find(const SbPool *p, uint64_t a) {  // the region that begins at `a`, or SB_REGIONS
    uint32_t lo = 0, hi = p->count;
    while (lo < hi) {
        const uint32_t mid = (lo + hi) / 2;
        if (p->r[mid].at < a) lo = mid + 1;
        else hi = mid;
    }
    return lo < p->count && p->r[lo].at == a ? lo : SB_REGIONS;
}
static inline uint64_t sb_take(SbPool *p, uint64_t size, uint64_t align) {
    if (!size || size > p->size || p->count >= SB_REGIONS) return 0;
    if (align < SB_UNIT) align = SB_UNIT;
    if (align & (align - 1)) return 0;
    const uint64_t need = (size + SB_UNIT - 1) & ~(uint64_t)(SB_UNIT - 1);
    if (p->size - p->in_use < need) return 0;
    uint64_t best = 0, best_gap = ~0ull, from = p->base;
    uint32_t where = 0;
    for (uint32_t k = 0; k <= p->count; k++) {
        const uint64_t to = k < p->count ? p->r[k].at : p->base + p->size, at = (from + align - 1) & ~(align - 1);
        if (at <= to && to - at >= need && to - from < best_gap) best = at, best_gap = to - from, where = k;
        if (k < p->count) from = p->r[k].at + p->r[k].size;
    }
    if (!best) return 0;
    memmove(&p->r[where + 1], &p->r[where], (p->count - where) * sizeof p->r[0]);
    p->r[where].at = best, p->r[where].size = need, p->r[where].asked = size;
    p->count++, p->in_use += need;
    if (p->in_use > p->most) p->most = p->in_use;
    return best;
}
static inline int sb_give(SbPool *p, uint64_t a) {
    const uint32_t k = sb_find(p, a);
    if (k == SB_REGIONS) return 0;
    p->in_use -= p->r[k].size, p->count--;
    memmove(&p->r[k], &p->r[k + 1], (p->count - k) * sizeof p->r[0]);
    return 1;
}
