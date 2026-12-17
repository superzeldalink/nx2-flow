// The process's own spare code pages that the loader has no use for, lent to the game for its large pieces (<folder>/lend).
//
// A Switch title started on a Switch 2 has some 500 MB of its own code that nothing runs (spare.c); the loader keeps its large
// pieces there, and once the game is in place most of that is free and stays so: 300 MB of 413 with Splatoon Raiders, which
// meanwhile ran out of the kernel's memory loading a field (2026-12-15). That memory is the process's already: the kernel has
// none of it to give, and a game can't map it. It can be handed to the game where the game asks its SDK for an address region
// (nn::os::AllocateAddressRegion) and has pages mapped there (AllocateMemoryPages): a game of this kind does that for each file
// it loads, and frees the region whole.
//
// Here a region of LEND_LEAST bytes or more is a stretch of the lent pool while that has room, and the SDK's own otherwise, as
// every smaller one is. "Mapping pages" into a lent region clears them, as newly mapped memory is clear, and takes nothing from
// the kernel. What is left to the loader is what it kept for the files it unpacks as they are read (game.c), in one piece.
//
// Not known on a console (2026-12-15): whether the graphics driver takes these pages for a memory pool as it takes the kernel's
// (a game makes pools of its files where they are). The loader's own pool for its HUD is in memory of this kind, and is taken.
//
// The calls run on the game's threads: no C library there (see log.c). nx2_lend_override runs as the modules are bound, where it may.
#include <switch.h>

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "nx2.h"

enum { LEND_MAX = 512, LEND_ALIGN = 0x10000 };
#define LEND_LEAST (6ull << 20)   // (a texture file of 2048 by 2048 is 5.6 MB at most: those stay the kernel's, where texhalf.c gives pages back)
// Left to the loader for the files unpacked as they are read (its own measure is their room and 32 MB): this much of the
// largest piece, or, where a second piece is large enough for them by itself, a little of the largest for what isn't foreseen.
#define LEND_KEEP (120ull << 20)
#define LEND_KEEP_LITTLE (24ull << 20)

static int asked, on;
static u64 pool_base, pool_size;
static struct {
    u64 at, size;
} regions[LEND_MAX];
static u32 count;
static u64 in_use, most, placed, no_room;
static int lock_word;
static u32 (*sdk_allocate_region)(u64 *, u64);
static u32 (*sdk_free_region)(u64);
static u32 (*sdk_allocate_pages)(u64, u64);
static u32 (*sdk_free_pages)(u64, u64);

static void lock(void) {
    while (__atomic_exchange_n(&lock_word, 1, __ATOMIC_ACQUIRE)) svcSleepThread(0);
}
static void unlock(void) { __atomic_store_n(&lock_word, 0, __ATOMIC_RELEASE); }

static void zero(u64 at, u64 size) {
    for (u64 *p = (u64 *)at, *end = (u64 *)(at + size); p < end; p++) *p = 0;
}

int nx2_lend_has(u64 p) { return on && p >= pool_base && p < pool_base + pool_size; }

static u32 allocate_region(u64 *out, u64 size) {
    if (!on || !out || size < LEND_LEAST || size > pool_size) return sdk_allocate_region(out, size);
    const u64 need = (size + LEND_ALIGN - 1) & ~(u64)(LEND_ALIGN - 1);
    lock();
    u64 at = pool_base;
    u32 k = 0;
    for (; k < count; k++) {  // the first gap that is large enough
        if (regions[k].at - at >= need) break;
        at = regions[k].at + regions[k].size;
    }
    const int fits = count < LEND_MAX && at + need <= pool_base + pool_size;
    u64 n = 0, used = 0;
    if (fits) {
        for (u32 j = count; j > k; j--) regions[j] = regions[j - 1];
        regions[k].at = at, regions[k].size = need;
        count++;
        in_use += need;
        if (in_use > most) most = in_use;
        n = ++placed, used = in_use;
    } else {
        no_room++;
    }
    unlock();
    if (!fits) return sdk_allocate_region(out, size);
    *out = at;
    if (n <= 8 || !(n & (n - 1)))
        nx2_log("[lend] a region of %u KB is in the lent pages at %x (%u so far; %u of %u MB lent out now, %u the most; %u found no room and are the kernel's)\n",
                size >> 10, at, n, used >> 20, pool_size >> 20, most >> 20, no_room);
    return 0;
}

static u32 free_region(u64 address) {
    if (!nx2_lend_has(address)) return sdk_free_region(address);
    lock();
    u32 k = 0;
    while (k < count && regions[k].at != address) k++;
    if (k == count) {
        unlock();
        nx2_log("[lend] FreeAddressRegion of %x: in the lent pages, and not a region's start\n", address);
        return 0x0E03u;  // (os's "invalid parameter")
    }
    in_use -= regions[k].size;
    for (; k + 1 < count; k++) regions[k] = regions[k + 1];
    count--;
    unlock();
    return 0;
}

static u32 allocate_pages(u64 address, u64 size) {
    if (!nx2_lend_has(address)) return sdk_allocate_pages(address, size);
    if (size > pool_size || address - pool_base > pool_size - size) {
        nx2_log("[lend] AllocateMemoryPages of %x bytes at %x: past the end of the lent pages\n", size, address);
        return 0x0E03u;
    }
    zero(address, size);  // (as memory the kernel maps is)
    return 0;
}

static u32 free_pages(u64 address, u64 size) {
    if (!nx2_lend_has(address)) return sdk_free_pages(address, size);
    (void)size;
    return 0;
}

// (as the modules are bound: the pool is taken once, when the first of these calls is asked for)
static void begin(void) {
    asked = 1;
    FILE *f = fopen(nx2_file("lend"), "rb");
    if (!f) return;
    char text[32] = {0};
    fread(text, 1, sizeof text - 1, f);
    fclose(f);
    u64 mb = strtoul(text, NULL, 10);
    sdk_allocate_region = nx2_symbol("_ZN2nn2os21AllocateAddressRegionEPmm");
    sdk_free_region = nx2_symbol("_ZN2nn2os17FreeAddressRegionEm");
    sdk_allocate_pages = nx2_symbol("_ZN2nn2os19AllocateMemoryPagesEmm");
    sdk_free_pages = nx2_symbol("_ZN2nn2os15FreeMemoryPagesEmm");
    if (!sdk_allocate_region || !sdk_free_region || !sdk_allocate_pages || !sdk_free_pages) {
        nx2_log("[lend] <folder>/lend: the SDK has no address regions of this kind, nothing is lent\n");
        return;
    }
    u64 all = 0, largest = 0, second = 0;
    nx2_big_spare_left(&all, &largest, &second);
    // OoT's unpacked NUP needs only 36 MiB including the margin. Its second piece (92 MiB) can
    // hold that by itself. Only a specific request may use the measured reserve instead of 120 MiB.
    const int cache_fits = mb && nx2_spare_cache_need && second >= nx2_spare_cache_need;
    const u64 keep = second >= LEND_KEEP || cache_fits ? LEND_KEEP_LITTLE : LEND_KEEP;
    const u64 can = largest > keep + (16ull << 20) ? largest - keep : 0;
    u64 want = mb ? mb << 20 : can;
    if (want > can) want = can;
    want &= ~(u64)(LEND_ALIGN - 1);
    u8 *p = want >= (16ull << 20) ? nx2_big_alloc(want + LEND_ALIGN, 1) : NULL;
    if (p && !nx2_spare_has(p)) nx2_big_free(p), p = NULL;
    if (!p) {
        nx2_log("[lend] <folder>/lend: nothing is lent, the spare pages have %u MB free and %u MB in one piece (%u MB of that are kept for the files unpacked as they are read)\n",
                all >> 20, largest >> 20, keep >> 20);
        return;
    }
    pool_base = ((u64)p + LEND_ALIGN - 1) & ~(u64)(LEND_ALIGN - 1);
    pool_size = want;
    on = 1;
    nx2_log("[lend] <folder>/lend: %u MB of the process's spare pages, at %x, are lent to the game for its pieces of %u MB and more (the spare pages had %u MB free: %u MB in one piece, %u MB in the next)\n",
            pool_size >> 20, pool_base, LEND_LEAST >> 20, all >> 20, largest >> 20, second >> 20);
}

void *nx2_lend_override(const char *name) {
    static const struct {
        const char *name;
        void *with;
    } calls[] = {
        {"_ZN2nn2os21AllocateAddressRegionEPmm", allocate_region},
        {"_ZN2nn2os17FreeAddressRegionEm", free_region},
        {"_ZN2nn2os19AllocateMemoryPagesEmm", allocate_pages},
        {"_ZN2nn2os15FreeMemoryPagesEmm", free_pages},
    };
    for (u32 k = 0; k < sizeof calls / sizeof *calls; k++)
        if (!strcmp(name, calls[k].name)) {
            if (!asked) begin();
            return on ? calls[k].with : NULL;
        }
    return NULL;
}
