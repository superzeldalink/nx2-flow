// Metroid Prime 4 (the Switch 2 edition, 1.1.0) in the memory of a Switch title.
//
// The game is made for some 8400 MB of heap and is told of some 6100 when the homebrew menu was started over a Switch title. It
// takes all of it at its start, as one stretch, and shares it out itself. As a new game began (its menu's movie, the next one and
// the first place all there) the upscaler's piece, some 123 MB, couldn't be had, which the game doesn't check: it wrote to address 0
// (2168-0002).
//
// The process's spare code pages (spare.c) can't be joined to that stretch, but its allocator is an object with a table of
// functions, and every piece is taken and given back through it. Here those functions are stood in for: a piece the game's heap has
// no room for is of the spare pages, past what the loader needs to unpack files.
//
// A movie takes one piece of 147 MB (the decoder's memory is in it), more than there is of spare pages. After an hour of play the
// heap had no gap of that size left: the movie never began and the game waited for it without end. So the pieces the first movies
// were given are kept for the next ones, and go back to the heap only when something else finds no room anywhere.
//
// Giving back: the game finds a piece's owner in a table by the megabyte (address less the heap's start), and with no owner there
// asks the global object. The table is only as long as the heap, so it is replaced by one for every address, empty as it was.
//
// <folder>/mp4mem: "watch" only measures; a number is the smallest piece, in KB, that is tried in the spare pages first. What is
// taken is kept count of with "watch" alone: it is work on the threads that draw, at the moments a piece is taken or given back.
// These run on the game's threads: no C library but in nx2_mp4mem_start.
#include <switch.h>

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "nx2.h"
#include "spinlock.h"

#ifdef NX2_LOADER
enum { VTABLE = 0x1779648, OBJECT = 0x183c260, OWNERS = 0x183c2f0 };
enum { V_INIT = 2, V_ALLOC = 5, V_FREE = 6, V_ASK1 = 8, V_ASK2 = 9, V_STATS = 16 };
enum { REGIONS = 1024, LIVE = 4096, UNIT = 0x10000, OWNER_ENTRIES = 1 << 19 };
#define LARGE (1ull << 20)
#define CODE(p) ((u64)(p) & 0x7FFFFFFFFFull)  // (a return address without its signature)

typedef struct {
    u64 w[11];
} Stats;
typedef void *(*Alloc)(void *, u64, u64, u32, u32, void *);
typedef u64 (*Ask)(void *, void *);
typedef struct {
    u64 base, size;
    void **table;
    u64 count;
} Owners;

static int (*real_init)(void *);
static Alloc real_alloc;
static Ask real_free, real_ask1, real_ask2;
static Stats (*real_stats)(void *, u32);
static u8 *image;
static int watch_only;
static u64 first_least;  // pieces of this size and more are tried in the spare pages first (0: none)
static void **owners;

static u32 lock_word;
static void lock(void) {
    u32 spins = 0;
    while (__atomic_exchange_n(&lock_word, 1, __ATOMIC_ACQUIRE)) nx2_spin_backoff(&spins);
}
static void unlock(void) { __atomic_store_n(&lock_word, 0, __ATOMIC_RELEASE); }

// ---------------------------------------------------------------- the lent pages
static u64 pool_base, pool_size, in_use, most;
static struct {
    u64 at, size, asked;
} regions[REGIONS];
static u32 count;

static int lent(u64 p) { return pool_size && p - pool_base < pool_size; }

static void *lend(u64 size, u64 align) {
    if (!pool_size || !size || size > pool_size) return NULL;
    const u64 need = (size + UNIT - 1) & ~(u64)(UNIT - 1), a = align > UNIT ? align : UNIT;
    lock();
    u64 best = 0, best_gap = ~0ull, from = pool_base;
    u32 where = 0;
    if (count < REGIONS)
        for (u32 k = 0; k <= count; k++) {  // the tightest gap that is large enough
            const u64 to = k < count ? regions[k].at : pool_base + pool_size, at = (from + a - 1) & ~(a - 1);
            if (at + need <= to && to - from < best_gap) best = at, best_gap = to - from, where = k;
            if (k < count) from = regions[k].at + regions[k].size;
        }
    if (best) {
        for (u32 j = count; j > where; j--) regions[j] = regions[j - 1];
        regions[where].at = best, regions[where].size = need, regions[where].asked = size;
        count++, in_use += need;
        if (in_use > most) most = in_use;
    }
    unlock();
    return (void *)best;
}

static u64 give_back(u64 p) {
    lock();
    u32 k = 0;
    while (k < count && regions[k].at != p) k++;
    const int found = k < count;
    if (found) {
        in_use -= regions[k].size;
        for (count--; k < count; k++) regions[k] = regions[k + 1];
    }
    unlock();
    if (!found) nx2_log_async("[mp4mem] %x given back: in the lent pages, and no piece's start\n", p);
    return 1;
}

static u64 lent_size(u64 p) {
    u64 size = 0;
    lock();
    for (u32 k = 0; k < count; k++)
        if (regions[k].at == p) size = regions[k].asked;
    unlock();
    return size;
}

// ---------------------------------------------------------------- the movies' pieces
#define MOVIE (64ull << 20)  // (what is asked for from outside main and is at least this large)
static struct {
    u64 at, size;
    u32 used;
} kept[2];  // (as one movie ends the next is there already)

static void *kept_taken(u64 size, u64 align) {
    u64 p = 0;
    lock();
    for (u32 k = 0; k < 2 && !p; k++)
        if (kept[k].at && !kept[k].used && kept[k].size >= size && !(align && kept[k].at & (align - 1))) p = kept[k].at, kept[k].used = 1;
    unlock();
    return (void *)p;
}
static void keep(void *p, u64 size) {
    lock();
    for (u32 k = 0; k < 2; k++)
        if (!kept[k].at) {
            kept[k].at = (u64)p, kept[k].size = size, kept[k].used = 1;
            break;
        }
    unlock();
}
static int kept_back(u64 p) {
    int is = 0;
    lock();
    for (u32 k = 0; k < 2; k++)
        if (kept[k].at == p && kept[k].used) kept[k].used = 0, is = 1;
    unlock();
    return is;
}
// (one that no movie has, to the heap: 0 when there is none)
static u64 kept_let_go(void *self) {
    u64 p = 0, size = 0;
    lock();
    for (u32 k = 0; k < 2 && !p; k++)
        if (kept[k].at && !kept[k].used) p = kept[k].at, size = kept[k].size, kept[k].at = 0;
    unlock();
    if (p) real_free(self, (void *)p);
    return size;
}

// ---------------------------------------------------------------- what is taken, for the log
static struct {
    u64 at, size;
    u32 by, up;
} live[LIVE];
static u64 live_total, live_most, live_said;

static u32 in_main(u64 a) {
    a = CODE(a) - (u64)image;
    return a < 0x1a00000 ? (u32)a : 0;
}

static void noted(void *p, u64 size, u32 by, u32 up) {
    lock();
    for (u32 k = 0; k < LIVE; k++)
        if (!live[k].at) {
            live[k].at = (u64)p, live[k].size = size, live[k].by = by, live[k].up = up;
            live_total += size;
            if (live_total > live_most) live_most = live_total;
            break;
        }
    unlock();
}
static void unnoted(void *p) {
    lock();
    for (u32 k = 0; k < LIVE; k++)
        if (live[k].at == (u64)p) {
            live_total -= live[k].size, live[k].at = 0;
            break;
        }
    unlock();
}

static void said_live(void) {
    static struct {
        u64 size;
        u32 by, up, n;
    } sum[256];
    static u32 busy;
    if (__atomic_exchange_n(&busy, 1, __ATOMIC_ACQUIRE)) return;
    u32 n = 0;
    lock();
    for (u32 k = 0; k < LIVE; k++) {
        if (!live[k].at) continue;
        u32 j = 0;
        while (j < n && (sum[j].by != live[k].by || sum[j].up != live[k].up)) j++;
        if (j == 256) continue;
        if (j == n) sum[n].size = 0, sum[n].n = 0, sum[n].by = live[k].by, sum[n].up = live[k].up, n++;
        sum[j].size += live[k].size, sum[j].n++;
    }
    unlock();
    for (u32 r = 0; r < 24; r++) {
        u32 b = 0;
        for (u32 j = 1; j < n; j++)
            if (sum[j].size > sum[b].size) b = j;
        if (!n || sum[b].size < LARGE) break;
        nx2_log_async("[mp4mem]   %u KB in %u, by main+%x < main+%x\n", sum[b].size >> 10, (u64)sum[b].n, (u64)sum[b].by, (u64)sum[b].up);
        sum[b].size = 0;
    }
    __atomic_store_n(&busy, 0, __ATOMIC_RELEASE);
}

static void said(void *self, int all) {
    const Stats s = real_stats(self, 0);
    nx2_log_async("[mp4mem] heap %u MB: %u %u %u KB, %x %x %x %x %x %x %x; large %u MB (most %u); lent %u of %u MB (most %u)\n", s.w[0] >> 20, s.w[1] >> 10, s.w[2] >> 10,
                  s.w[3] >> 10, s.w[4], s.w[5], s.w[6], s.w[7], s.w[8], s.w[9], s.w[10], live_total >> 20, live_most >> 20, in_use >> 20, pool_size >> 20, most >> 20);
    if (all) said_live();
}

// ---------------------------------------------------------------- in the allocator's place
static void *alloc(void *self, u64 size, u64 align, u32 flags, u32 w4, void *x5) {
    const u64 back = (u64)__builtin_return_address(0);
    const u64 *frame = *(const u64 *const *)__builtin_frame_address(0);
    void *p = NULL;
    const int movie = size >= MOVIE && !watch_only && (u64)self == (u64)(image + OBJECT) && !in_main(back);
    if (movie && (p = kept_taken(size, align))) return p;
    if (first_least && size >= first_least) p = lend(size, align);
    if (!p) p = real_alloc(self, size, align, flags, w4, x5);
    if (movie && p && !lent((u64)p)) keep(p, size);
    if (!p && !watch_only && !(flags & 0x40)) {
        p = lend(size, align);
        for (u64 got; !p && (u64)self == (u64)(image + OBJECT) && (got = kept_let_go(self));) {
            nx2_log_async("[mp4mem] no room for %u KB: a movie's piece of %u MB goes back to the heap\n", size >> 10, got >> 20);
            p = real_alloc(self, size, align, flags, w4, x5);
        }
    }
    if (p && (!watch_only || size < LARGE)) return p;
    const u32 by = in_main(back), up = frame && !((u64)frame & 7) ? in_main(frame[1]) : 0;
    if (p) {
        noted(p, size, by, up);
    } else {
        static u32 fails;
        const u32 n = __atomic_add_fetch(&fails, 1, __ATOMIC_RELAXED);
        if (n <= 40 || !(n & (n - 1))) {
            nx2_log_async("[mp4mem] NO ROOM for %u KB (align %x, flags %x), by main+%x < main+%x (%u so far)\n", size >> 10, align, (u64)flags, (u64)by, (u64)up, (u64)n);
            said(self, watch_only && (n <= 4 || !(n & (n - 1))));
        }
        if (!watch_only) return p;
    }
    static u64 last;
    const u64 now = armGetSystemTick();
    u64 was = __atomic_load_n(&last, __ATOMIC_RELAXED);
    if (now - was > 5 * armGetSystemTickFreq() && __atomic_compare_exchange_n(&last, &was, now, 0, __ATOMIC_ACQ_REL, __ATOMIC_RELAXED)) {
        const int more = live_total > live_said + (64ull << 20);
        if (more) live_said = live_total;
        said(self, more);
    }
    return p;
}
static u64 give(void *self, void *p) {
    if (watch_only && !((u64)p & 0xFFF)) unnoted(p);
    if (lent((u64)p)) return give_back((u64)p);
    if (p && !((u64)p & 0xFFF) && kept_back((u64)p)) return 1;
    return real_free(self, p);
}
static u64 ask1(void *self, void *p) { return lent((u64)p) ? lent_size((u64)p) : real_ask1(self, p); }
static u64 ask2(void *self, void *p) { return lent((u64)p) ? lent_size((u64)p) : real_ask2(self, p); }

static int init(void *self) {
    const int r = real_init(self);
    Owners *o = (Owners *)(image + OWNERS);
    if ((u64)self == (u64)(image + OBJECT) && owners && o->table && o->base) {
        for (u64 k = 0; k < o->count; k++) owners[(o->base >> 20) + k] = o->table[k];
        o->table = owners, o->count = OWNER_ENTRIES, o->size = (u64)OWNER_ENTRIES << 20;
        __atomic_store_n(&o->base, 0, __ATOMIC_RELEASE);
    } else {
        pool_size = 0;
    }
    return r;
}

void nx2_mp4mem_start(void) {
    if (nx2_game_title_id != 0x040019a01e2f2001ull) return;
    const Nx2Module *m = NULL;
    for (unsigned k = 0; k < nx2_module_count; k++)
        if (!strcmp(nx2_modules[k].name, "main")) m = &nx2_modules[k];
    if (!m || m->end < OWNERS + sizeof(Owners)) return;
    image = nx2_host(m, 0);
    u64 *v = (u64 *)nx2_host(m, VTABLE);
    static const struct {
        u32 slot, to;
    } known[] = {{V_INIT, 0x93f458}, {V_ALLOC, 0xd064ec}, {V_FREE, 0xd06644}, {V_ASK1, 0xd06680}, {V_ASK2, 0xd066ac}, {V_STATS, 0xd0682c}};
    for (u32 k = 0; k < sizeof known / sizeof *known; k++)
        if (v[known[k].slot] != (u64)image + known[k].to) {
            nx2_log("[mp4mem] the game's allocator isn't where 1.1.0 has it: left as it is\n");
            return;
        }
    char text[32] = {0};
    FILE *f = fopen(nx2_file("mp4mem"), "rb");
    if (f) fread(text, 1, sizeof text - 1, f), fclose(f);
    watch_only = !strncmp(text, "watch", 5);
    if (!watch_only) {
        u64 all = 0, largest = 0, second = 0;
        nx2_big_spare_left(&all, &largest, &second);
        const u64 keep = nx2_spare_cache_need ? nx2_spare_cache_need : 64ull << 20;
        const u64 want = largest > keep + (24ull << 20) ? (largest - keep - (8ull << 20)) & ~(u64)(UNIT - 1) : 0;
        owners = want ? nx2_big_alloc(OWNER_ENTRIES * sizeof(void *), 1) : NULL;
        u8 *p = owners ? nx2_big_alloc(want + UNIT, 1) : NULL;
        if (p && !nx2_spare_has(p)) nx2_big_free(p), p = NULL;
        if (p) {
            memset(owners, 0, OWNER_ENTRIES * sizeof(void *));
            pool_base = ((u64)p + UNIT - 1) & ~(u64)(UNIT - 1), pool_size = want;
            first_least = strtoull(text, NULL, 10) << 10;
        }
        nx2_log("[mp4mem] %u MB of the spare pages (%u MB free, %u MB in one piece, %u MB kept to unpack files) are lent to the game, at %x; first for pieces of %u KB and more (0: none)\n",
                pool_size >> 20, all >> 20, largest >> 20, keep >> 20, pool_base, first_least >> 10);
    }
    real_init = (int (*)(void *))v[V_INIT], real_alloc = (Alloc)v[V_ALLOC], real_free = (Ask)v[V_FREE];
    real_ask1 = (Ask)v[V_ASK1], real_ask2 = (Ask)v[V_ASK2], real_stats = (Stats (*)(void *, u32))v[V_STATS];
    v[V_INIT] = (u64)init, v[V_ALLOC] = (u64)alloc, v[V_FREE] = (u64)give, v[V_ASK1] = (u64)ask1, v[V_ASK2] = (u64)ask2;
}
#endif
