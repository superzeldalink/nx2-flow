// Stellar Blade (0400341027e14000) in the memory of a Switch title.
//
// The game (Unreal 4.26) maps its memory itself, page by page, and ends when the kernel's is used up (some 5870 MB over Civ VII).
// Some 360 MB of the process's spare code pages (spare.c) stay idle meanwhile, and can't be mapped by a game. All it takes for
// itself goes through one object, FMallocBinned3, by its table of functions; no code of the game's calls these functions directly
// (looked for in main, build 7DD1A600). They are stood in for here: a large piece is of the spare pages while they have room.
//
// A piece aligned to a page or more, or asked for by the graphics code, stays the game's own: the graphics driver may be given it.
// It also holds the texture streamer back as memory runs low (the valve, below). The rest of what the game needs is an exefs patch
// that nx2-over-civ7's prepare.py makes; without it the game runs out of memory all the same.
// <folder>/sbmem: "off" leaves all as it is; "watch" also counts who takes what (large pieces now held; pages mapped, by caller),
// and logs once a second what the game really uses and every half minute where its threads are.
// These run on the game's threads: no C library but in nx2_sbmem_start (memcpy, memmove and memset apart).
#include <switch.h>

#include <stdio.h>
#include <string.h>

#include "nx2.h"
#include "sbpool.h"
#include "spinlock.h"

#ifdef NX2_LOADER
#define TITLE 0x0400341027e14000ull
enum { VTABLE = 0xd779bb8, V_MALLOC = 3, V_REALLOC = 5, V_FREE = 7, V_SIZE = 9 };
#define LEAST ((128ull << 10) + 1)  // (the game's own allocator maps whole pages for each piece past 128 KB; up to that they are of its pools)
#define KEEP (112ull << 20)      // (left to the loader: the largest packed file is 81 MB, and its room for them 97)
#define LOW_MEMORY_MB 700        // (with less left than this the game clears away what it no longer uses every 30 s, not 61)
#define ADDR(p) ((u64)(p) & 0x7FFFFFFFFFull)

typedef void *(*Malloc)(void *, u64, u32);
typedef void *(*Realloc)(void *, void *, u64, u32);
typedef void (*Free)(void *, void *);
typedef u8 (*Size)(void *, void *, u64 *);
static Malloc real_malloc;
static Realloc real_realloc;
static Free real_free;
static Size real_size;
static u64 image;
static int watching;
static SbPool pool;
static u32 pool_lock, tally_lock, full;

// ---------------------------------------------------------------- who asks
// The callers past the allocator's own functions and the engine's one-line ways to it.
static int own(u64 a) { return (a >= 0x87ca000 && a < 0x87f3000) || (a >= 0x8850000 && a < 0x8863000); }
static int graphics(u64 a) { return a >= 0xbb40000 && a < 0xbbd0000; }
static u32 chain(u64 back, u64 frame, u32 *out, u32 most) {
    MemoryInfo mi;
    u32 pi, n = 0;
    for (u32 k = 0; k < most; k++) out[k] = 0;
    const int known = R_SUCCEEDED(svcQueryMemory(&mi, &pi, frame)) && mi.type && (mi.perm & Perm_R);
    const u64 end = known ? mi.addr + mi.size : 0;
    u64 last = ADDR(back) - image;
    for (u32 depth = 0; depth < 24 && n < most; depth++) {
        if (last < 0xc689c20 && !own(last)) out[n++] = (u32)last;
        if ((frame & 7) || !known || frame + 16 > end) break;
        const u64 *f = (const u64 *)frame;
        last = ADDR(f[1]) - image;
        if (f[0] <= frame) break;
        frame = f[0];
    }
    return n;
}

// ---------------------------------------------------------------- what is taken, for the log ("watch")
enum { KINDS = 4096, LIVE = 16384, DEEP = 4 };
typedef struct {
    u32 from[DEEP];
    u64 bytes, times;
} Kind;
static Kind held[KINDS], mapped[KINDS];  // (large pieces now held, less as they go back; pages mapped, never less)
static u32 nheld, nmapped, missed, nlive;
static struct {
    u64 at, size;
    u32 kind;
} live[LIVE];  // (by address, the next free place after its own)
static u64 large_now, lent_now;

static u32 kind_of(Kind *t, u32 *n, const u32 *from) {
    for (u32 k = 0; k < *n; k++)
        if (!memcmp(t[k].from, from, sizeof t[k].from)) return k;
    if (*n == KINDS) return KINDS;
    memcpy(t[*n].from, from, sizeof t[*n].from);
    return (*n)++;
}
static u32 slot_of(u64 at) { return (u32)(((at >> 12) * 0x9E3779B97F4A7C15ull) >> 50); }  // (14 bits: LIVE)
static void taken(void *p, u64 size, u64 back, u64 frame, int lent) {
    u32 from[DEEP];
    chain(back, frame, from, DEEP);
    nx2_spin_lock(&tally_lock);
    const u32 k = kind_of(held, &nheld, from);
    u32 s = slot_of((u64)p), tried = 0;
    while (tried < LIVE - 1 && live[s].at) s = (s + 1) & (LIVE - 1), tried++;
    if (k < KINDS && !live[s].at && nlive < LIVE - 64) {
        live[s].at = (u64)p, live[s].size = size, live[s].kind = k;
        held[k].bytes += size, held[k].times++, large_now += size, nlive++;
        if (lent) lent_now += size;
    } else {
        missed++;
    }
    nx2_spin_unlock(&tally_lock);
}
static void gone(void *p) {
    nx2_spin_lock(&tally_lock);
    for (u32 s = slot_of((u64)p), tried = 0; tried < LIVE && live[s].at; s = (s + 1) & (LIVE - 1), tried++)
        if (live[s].at == (u64)p) {
            held[live[s].kind].bytes -= live[s].size, large_now -= live[s].size, nlive--;
            if (sb_has(&pool, (u64)p)) lent_now -= live[s].size;
            for (u32 e = s, j = (s + 1) & (LIVE - 1);; j = (j + 1) & (LIVE - 1)) {  // (those after it move up, so no place is left marked)
                if (!live[j].at || j == s) {
                    live[e].at = 0;
                    break;
                }
                const u32 home = slot_of(live[j].at);
                if (((j - home) & (LIVE - 1)) >= ((j - e) & (LIVE - 1))) live[e] = live[j], e = j;
            }
            break;
        }
    nx2_spin_unlock(&tally_lock);
}
static void said(const char *what, const Kind *t, const u32 *n, u32 lines, u64 least) {
    static Kind copy[KINDS];
    nx2_spin_lock(&tally_lock);
    u32 c = *n;
    memcpy(copy, t, c * sizeof *t);
    nx2_spin_unlock(&tally_lock);
    for (u32 r = 0; r < lines && c; r++) {
        u32 b = 0;
        for (u32 k = 1; k < c; k++)
            if (copy[k].bytes > copy[b].bytes) b = k;
        if (copy[b].bytes < least) break;
        nx2_log_async("[sbmem]   %s %u KB in %u: main+%x < %x < %x < %x\n", what, copy[b].bytes >> 10, copy[b].times, (u64)copy[b].from[0], (u64)copy[b].from[1],
                      (u64)copy[b].from[2], (u64)copy[b].from[3]);
        copy[b] = copy[--c];
    }
}
// The pages of the game's small pieces, by their size (each size has 512 MB of addresses of its own, from the base the game keeps).
enum { BINS = 0x4A };
static s64 bin_bytes[BINS], other_bytes;
static void paged(u64 at, s64 bytes) {
    const u64 base = *(const volatile u64 *)(image + 0xe34cf60), k = base && at >= base ? (at - base) >> 29 : BINS;
    __atomic_add_fetch(k < BINS ? &bin_bytes[k] : &other_bytes, bytes, __ATOMIC_RELAXED);
}
static int there(u64 at, u64 size) {
    MemoryInfo mi;
    u32 pi;
    return at > 0x10000 && !(at & 7) && R_SUCCEEDED(svcQueryMemory(&mi, &pi, at)) && mi.type && (mi.perm & Perm_R) && at + size <= mi.addr + mi.size;
}
static void said_pages(void) {
    s64 all = 0;
    for (u32 k = 0; k < BINS; k++) all += bin_bytes[k];
    nx2_log_async("[sbmem]   small pieces' pages %d MB, other pages %d MB; textures %d MB, render targets %d MB by the game's own count\n", all >> 20, other_bytes >> 20,
                  (s64)*(const volatile s32 *)(image + 0xe9ed5d8) >> 10, (s64)*(const volatile s32 *)(image + 0xe9ed918) >> 10);
    for (u32 k = 0; k < BINS; k++)
        if (bin_bytes[k] >= (24 << 20))
            nx2_log_async("[sbmem]   pages of pieces of %u bytes: %d MB\n", (u64) * (const volatile u16 *)(image + 0xe34cec0 + (BINS - 1 - k) * 2) << 4, bin_bytes[k] >> 20);
    // The graphics code's pools: six kinds of four sizes each, and what each has given out of its blocks.
    for (u32 k = 0; k < 24; k++) {
        const u64 set = image + 0xeb67c88 + (k / 4) * 0xa0 + (k % 4) * 0x28, a = *(const volatile u64 *)(set + 0x20);
        if (!there(a, 0x70)) continue;
        const u64 list = *(const volatile u64 *)(a + 0x60), n = *(const volatile u32 *)(a + 0x68);
        u64 blocks = 0;
        if (n && n < 65536 && there(list, n * 8))
            for (u64 j = 0; j < n; j++) {
                const u64 b = *(const volatile u64 *)(list + j * 8);
                if (there(b, 0x38)) blocks += *(const volatile u64 *)(b + 0x30);
            }
        if (blocks < (4ull << 20)) continue;
        nx2_log_async("[sbmem]   graphics pool %u.%u (pieces to %u KB, blocks of %u KB): %u MB in %u blocks, %u MB given out, %u KB lost to alignment\n", (u64)k / 4, (u64)k % 4,
                      (u64) * (const volatile u32 *)set >> 10, *(const volatile u64 *)(set + 8), blocks >> 20, n, *(const volatile u64 *)(a + 8) >> 20, *(const volatile u64 *)(a + 0x10) >> 10);
    }
}
static void report(u64 now) {
    static u32 busy;
    if (__atomic_exchange_n(&busy, 1, __ATOMIC_ACQUIRE)) return;
    nx2_log_async("[sbmem] mapped %u MB; large pieces %u MB (%u MB of them lent, %u of %u MB of the spare pages taken, %u at the most, no room %u times); %u not counted\n", now >> 20,
                  large_now >> 20, lent_now >> 20, pool.in_use >> 20, pool.size >> 20, pool.most >> 20, (u64)full, (u64)missed);
    said_pages();
    said("held", held, &nheld, 30, 4ull << 20);
    said("mapped", mapped, &nmapped, 45, 8ull << 20);
    __atomic_store_n(&busy, 0, __ATOMIC_RELEASE);
}
// (svc.c: pages the game had mapped, `now` all it has so)
void nx2_sbmem_unmapped(u64 at, u64 size) {
    if (watching) paged(at, -(s64)size);
}
void nx2_sbmem_mapped(u64 at_, u64 size, u64 now, u64 back, u64 frame) {
    if (!watching) return;
    paged(at_, (s64)size);
    u32 from[DEEP];
    chain(back, frame, from, DEEP);
    from[2] = from[3] = 0;  // (two callers: with four there were too many kinds)
    nx2_spin_lock(&tally_lock);
    const u32 k = kind_of(mapped, &nmapped, from);
    if (k < KINDS) mapped[k].bytes += size, mapped[k].times++;
    else missed++;
    nx2_spin_unlock(&tally_lock);
    static u64 next = 1024ull << 20;
    u64 at = __atomic_load_n(&next, __ATOMIC_RELAXED);
    const u64 step = now > (5600ull << 20) ? 32ull << 20 : now > (5000ull << 20) ? 128ull << 20 : 512ull << 20;
    if (now >= at && __atomic_compare_exchange_n(&next, &at, now + step, 0, __ATOMIC_ACQ_REL, __ATOMIC_RELAXED)) report(now);
}

// What the game's page keeper has: all it may have, what is left of that, and what is mapped with nothing in it.
int nx2_sbmem_watched;
static void kept(s64 *all, s64 *left, s64 *empty, s64 *peak) {
    *all = *(const volatile s64 *)(image + 0xdf26800), *left = *(const volatile s64 *)(image + 0xdf26fd8);
    *empty = *(const volatile s64 *)(image + 0xdf26fe0), *peak = *(const volatile s64 *)(image + 0xdf26fe8);
}
void nx2_sbmem_tick(void) {
    static s64 said_used = -1;
    static u32 ticks, ended;
    s64 all, left, empty, peak;
    kept(&all, &left, &empty, &peak);
    const s64 used = all - left - empty, moved = used > said_used ? used - said_used : said_used - used;
    if (all > 0 && (moved >= (24 << 20) || ++ticks >= 60)) {
        said_used = used, ticks = 0;
        nx2_log_async("[sbmem] the game uses %d of %d MB (%d MB not mapped, %d MB mapped and empty, %d MB at the most); picture %u; textures %d MB; levels to clear away: %d\n", used >> 20, all >> 20,
                      left >> 20, empty >> 20, peak >> 20, (u64)__atomic_load_n(&nx2_shown, __ATOMIC_RELAXED), (s64)*(const volatile s32 *)(image + 0xe9ed5d8) >> 10,
                      (s64)*(const volatile s32 *)(image + 0xeb36e58));
    }
    if (!ended && *(const volatile u8 *)(image + 0xe34beb4)) {
        ended = 1;
        nx2_log("[sbmem] THE GAME SAYS IT RAN OUT OF MEMORY: %u KB asked, alignment %u\n", *(const volatile u64 *)(image + 0xe34beb8) >> 10, (u64) * (const volatile u32 *)(image + 0xe34bec0));
        if (watching) report(nx2_game_mapped());
    }
}
// How much of its textures the game may be loading at a time (r.Streaming.MaxTempMemoryAllowed, 100 MB as the game sets it): less
// the less memory is left, none under VALVE_SHUT. A place loaded its textures all at once, 270 MB within a second, and the game
// ended itself with nothing left (the travel to the ship, 2026-12-28). With two words of the exefs patch: the streamer holds to its
// limits in a loading screen too (main+b35aafc), and no longer lets one texture through whatever is left (main+b3401fc).
// Shut for ten seconds, a little goes through while there is some room: something may be waiting for a texture.
#define VALVE_MOST 100
#define VALVE_SHUT 450  // (250, then 350: the menu, opened in the wasteland, wanted more than the 235 MB there were, 2026-12-28)
#define VALVE_LEAST 350
static s32 valve(s64 free_mb, u32 shut_for) {  // (shut_for: looks in a row it was shut, 20 a second)
    const s64 may = (free_mb - VALVE_SHUT) / 2;
    if (may >= 1) return may > VALVE_MOST ? VALVE_MOST : (s32)may;
    return shut_for >= 200 && free_mb > VALVE_LEAST ? 4 : 0;
}
static void valve_look(void) {
    static u32 shut_for, shuts;
    static s32 last = -1;
    s64 all, left, empty, peak;
    volatile s32 *const v = *(volatile s32 *volatile *)(image + 0xeb316d8);  // (the variable's two values: the game's thread's, the others')
    kept(&all, &left, &empty, &peak);
    if (!v || all <= 0) return;
    const s64 room = (left + empty) >> 20;
    const s32 now = valve(room, shut_for);
    shut_for = room < VALVE_SHUT + 2 ? shut_for + 1 : 0;
    v[0] = v[1] = now;
    if ((now == 0) != (last == 0) && shuts < 400) {
        shuts++;
        nx2_log_async("[sbmem] textures %s: %d MB left\n", now ? "load again" : "wait", room);
    }
    last = now;
}
static Thread valve_thread;
static void valve_run(void *arg) {
    (void)arg;
    for (;;) valve_look(), svcSleepThread(50000000ull);
}
static void valve_start(void) {
    Result rc = threadCreate(&valve_thread, valve_run, NULL, NULL, 0x4000, 0x20, -2);  // (before the game's loading: a few reads, 20 times a second)
    if (R_SUCCEEDED(rc)) rc = threadStart(&valve_thread);
    if (R_FAILED(rc)) nx2_log("[sbmem] no thread to watch the textures (%x)\n", (u64)rc);
}
void nx2_sbmem_stood(void) {
    s64 all, left, empty, peak;
    kept(&all, &left, &empty, &peak);
    nx2_log("[sbmem] %d of %d MB in use, %d MB mapped and empty; locks %u %u\n", (all - left - empty) >> 20, all >> 20, empty >> 20, (u64)pool_lock, (u64)tally_lock);
    if (watching && !tally_lock) report(nx2_game_mapped());
}

// ---------------------------------------------------------------- in the allocator's place
static void *lend(u64 size, u32 align, u64 back, u64 frame) {
    if (!pool.size || align >= 0x1000) return NULL;
    u32 from[6];
    const u32 n = chain(back, frame, from, 6);
    for (u32 k = 0; k < n; k++)
        if (graphics(from[k])) return NULL;
    nx2_spin_lock(&pool_lock);
    const u64 p = sb_take(&pool, size, align);
    nx2_spin_unlock(&pool_lock);
    if (p) memset((void *)p, 0, size);  // (as pages newly mapped are)
    else __atomic_add_fetch(&full, 1, __ATOMIC_RELAXED);
    return (void *)p;
}
static u64 lent_size(void *p, u64 *room) {
    nx2_spin_lock(&pool_lock);
    const u32 k = sb_find(&pool, (u64)p);
    const u64 asked = k < SB_REGIONS ? pool.r[k].asked : 0;
    if (room) *room = k < SB_REGIONS ? pool.r[k].size : 0;
    nx2_spin_unlock(&pool_lock);
    return asked;
}
static void put_back(void *p) {
    nx2_spin_lock(&pool_lock);
    const int is = sb_give(&pool, (u64)p);
    nx2_spin_unlock(&pool_lock);
    if (!is) nx2_log_async("[sbmem] %x given back: in the lent pages, and no piece's start\n", (u64)p);
}

#define CALLER (u64)__builtin_return_address(0), *(const u64 *)__builtin_frame_address(0)
static void *take(void *self, u64 size, u32 align, u64 back, u64 frame) {
    void *p = lend(size, align, back, frame);
    const int lent = p != NULL;
    if (!p) p = real_malloc(self, size, align);
    if (p && watching) taken(p, size, back, frame, lent);
    return p;
}
static void drop(void *self, void *p) {
    if (watching && !((u64)p & 0xFFF)) gone(p);
    if (sb_has(&pool, (u64)p)) put_back(p);
    else real_free(self, p);
}
// (a piece of 32 MB and more: said before it is asked for, as it may be the one that ends the game)
static void huge(u64 size, u32 align, u64 back, u64 frame) {
    u32 who[6];
    chain(back, frame, who, 6);
    nx2_log_async("[sbmem] %u MB asked in one piece, alignment %u: main+%x < %x < %x < %x < %x < %x\n", size >> 20, (u64)align, (u64)who[0], (u64)who[1], (u64)who[2], (u64)who[3],
                  (u64)who[4], (u64)who[5]);
}
static void *sb_malloc(void *self, u64 size, u32 align) {
    if (watching && size >= (32ull << 20)) huge(size, align, CALLER);
    return size < LEAST ? real_malloc(self, size, align) : take(self, size, align, CALLER);
}
static void sb_free(void *self, void *p) { drop(self, p); }
static void *sb_realloc(void *self, void *p, u64 size, u32 align) {
    if (!p) return size < LEAST ? real_realloc(self, p, size, align) : take(self, size, align, CALLER);
    const int lent = sb_has(&pool, (u64)p);
    if (!lent && size < LEAST) {
        if (watching && !((u64)p & 0xFFF)) gone(p);
        return real_realloc(self, p, size, align);
    }
    if (!size) {
        drop(self, p);
        return NULL;
    }
    u64 had = 0, room = 0;
    if (lent) {
        had = lent_size(p, &room);
        if (size <= room && size >= room / 2 && !(align && (u64)p & (align - 1))) {
            nx2_spin_lock(&pool_lock);
            const u32 k = sb_find(&pool, (u64)p);
            if (k < SB_REGIONS) pool.r[k].asked = size;
            nx2_spin_unlock(&pool_lock);
            return p;
        }
    } else if (!real_size(self, p, &had) || !had) {  // (its size isn't known: the game's own way)
        if (watching && !((u64)p & 0xFFF)) gone(p);
        void *q = real_realloc(self, p, size, align);
        if (q && watching) taken(q, size, CALLER, 0);
        return q;
    }
    void *q = lend(size, align, CALLER);
    if (!q && !lent) {
        if (watching && !((u64)p & 0xFFF)) gone(p);
        q = real_realloc(self, p, size, align);
        if (q && watching) taken(q, size, CALLER, 0);
        return q;
    }
    const int now_lent = q != NULL;
    if (!q) q = real_malloc(self, size, align);
    if (!q) return NULL;
    memcpy(q, p, had < size ? had : size);
    drop(self, p);
    if (watching && size >= LEAST) taken(q, size, CALLER, now_lent);
    return q;
}
static u8 sb_size(void *self, void *p, u64 *out) {
    if (!sb_has(&pool, (u64)p)) return real_size(self, p, out);
    u64 room = 0;
    lent_size(p, &room);
    *out = room;
    return room != 0;
}

void nx2_sbmem_start(void) {
    if (nx2_game_title_id != TITLE) return;
    const Nx2Module *m = NULL;
    for (unsigned k = 0; k < nx2_module_count; k++)
        if (!strcmp(nx2_modules[k].name, "main")) m = &nx2_modules[k];
    if (!m || m->end < VTABLE + 0x100) return;
    char text[16] = {0};
    FILE *f = fopen(nx2_file("sbmem"), "rb");
    if (f) fread(text, 1, sizeof text - 1, f), fclose(f);
    if (!strncmp(text, "off", 3)) return;
    image = (u64)nx2_host(m, 0);
    u64 *v = (u64 *)nx2_host(m, VTABLE);
    if (v[V_MALLOC] != image + 0x87f0820 || v[V_REALLOC] != image + 0x87f0980 || v[V_FREE] != image + 0x87f0f60 || v[V_SIZE] != image + 0x87f1120) {
        nx2_log("[sbmem] the game's allocator isn't where build 7DD1A600 has it: left as it is\n");
        return;
    }
    watching = !strncmp(text, "watch", 5);
    u64 all = 0, largest = 0, second = 0;
    nx2_big_spare_left(&all, &largest, &second);
    const u64 keep = nx2_spare_cache_need && nx2_spare_cache_need <= (140ull << 20) ? KEEP : nx2_spare_cache_need + KEEP;
    const u64 want = largest > keep + (16ull << 20) ? (largest - keep) & ~0xFFFFFull : 0;
    u8 *p = want ? nx2_big_alloc(want, 1) : NULL;
    if (p && !nx2_spare_has(p)) nx2_big_free(p), p = NULL;
    if (p) pool.base = (u64)p, pool.size = want;
    nx2_log("[sbmem] %u MB of the spare pages (%u MB free, %u MB in one piece, %u MB kept to unpack files) are lent to the game, at %x%s\n", pool.size >> 20, all >> 20, largest >> 20,
            keep >> 20, pool.base, watching ? "; who takes what is counted" : "");
    // (gc.LowMemory.MemoryThresholdMB, 0 as built: the engine's variable is made later and takes what is there as its value)
    if (m->end > 0xeb071a4) *(volatile s32 *)(image + 0xeb071a0) = LOW_MEMORY_MB;
    nx2_sbmem_watched = watching;
    valve_start();
    if (!p && !watching) return;
    real_malloc = (Malloc)v[V_MALLOC], real_realloc = (Realloc)v[V_REALLOC], real_free = (Free)v[V_FREE], real_size = (Size)v[V_SIZE];
    v[V_MALLOC] = (u64)sb_malloc, v[V_REALLOC] = (u64)sb_realloc, v[V_FREE] = (u64)sb_free, v[V_SIZE] = (u64)sb_size;
}
#endif
