// Who takes the memory of the game's heaps: each large piece taken from a heap of the common kind, by the game's code that asked
// for it, and each piece a heap couldn't give. Kept in <folder>/allocs.txt. Only when <folder>/allocs is there.
//
// Why. A game of this engine (sead) gives each of its modules a heap of the size its table says (HeapDef), and the module takes
// most of it at its start for pools of fixed sizes: the heap is then cut down to what was taken. So a heap's free list says next
// to nothing, and what is never used is inside pools that look taken (3140 MB of 4816 never written to in a run of 2026-12-09,
// with 123 MB of them free). Which pool is whose, and what sets its size, is what this says: the heap's name, the size asked, the
// game's own callers, whether the piece was all the heap had left (a pool made that way follows the table; one of a fixed size
// ends the game at its start when the table gives its heap less), and how much of it is still nothing but zeros (heaps.c reads it).
//
// How. A heap's table of functions has the one that takes a piece at +0x30 (size, alignment) and the one that says the largest
// piece it could give at +0x90 (alignment); read from the game's program and tried with it in an emulator, 2026-12-09. The first
// is changed for the function here, which calls the game's own and notes what it was asked. It runs on the game's threads: no C
// library there (see log.c), and nothing is written to the card from it.
#ifdef NX2_LOADER
#include <stdio.h>
#include <string.h>

#include <switch.h>

#include "nx2.h"
#include "spinlock.h"

enum { KINDS = 1024, FRAMES = 6, NAMED = 40, LARGE = 1 << 20, SAID = 40 };
typedef struct {
    u64 size, heap, last, most;  // (the size asked; the heap and the piece of the last one; the largest piece the heap had before the first)
    u64 zeros, failed_heap;      // (failed_heap is zero if this kind failed on different heaps)
    u64 from[FRAMES];
    u32 count, failed;
    s32 align;
    char name[NAMED];
} Kind;
static Kind kinds[KINDS];
static u32 nkinds, missed, lock, said, failures_said, changed;
static u64 fails;  // (every piece a heap couldn't give, of any size)

typedef u64 (*Take)(u64, u64, u64, u64);
typedef u64 (*Most)(u64, u64);
static Take real;

static void name_of(u64 heap, char *out) {
    out[0] = 0;
    const u64 at = *(const volatile u64 *)(heap + 0x20);
    MemoryInfo mi;
    u32 pi;
    if (at < 0x10000 || R_FAILED(svcQueryMemory(&mi, &pi, at)) || !mi.type || !(mi.perm & Perm_R) || (mi.attr & MemAttr_IsUncached)) return;
    const u64 end = mi.addr + mi.size;
    u32 k = 0;
    for (; k < NAMED - 1 && at + k < end; k++) {
        const u8 c = *(const volatile u8 *)(at + k);
        if (!c) break;
        out[k] = c < 0x20 || c == 0x7F ? '?' : (char)c;
    }
    out[k] = 0;
}

// One piece asked of a heap: `r` what the heap gave (0: it couldn't), `most` the largest piece it had before.
void nx2_allocs_noted(u64 heap, u64 size, s32 align, u64 r, u64 most, u64 back, u64 frame) {
    if (!r && __atomic_add_fetch(&fails, 1, __ATOMIC_RELAXED) > 4096 && size < LARGE) return;  // (a storm of them: counted, no more)
    u64 from[FRAMES];
    char name[NAMED];
    nx2_mem_callers(back, frame, from, FRAMES);
    name_of(heap, name);
    u32 spins = 0;
    while (__atomic_exchange_n(&lock, 1, __ATOMIC_ACQUIRE)) nx2_spin_backoff(&spins);
    u32 k = 0;
    for (; k < nkinds; k++)
        if (kinds[k].size == size && !memcmp(kinds[k].from, from, sizeof from) && !strcmp(kinds[k].name, name)) break;
    const int fresh = k == nkinds && k < KINDS;
    if (fresh) {
        memset(&kinds[k], 0, sizeof kinds[k]);
        kinds[k].size = size, kinds[k].align = align, kinds[k].most = most, kinds[k].zeros = ~0ull;
        memcpy(kinds[k].from, from, sizeof from);
        memcpy(kinds[k].name, name, sizeof name);
        nkinds++;
    }
    if (k < KINDS) {
        if (r)
            kinds[k].count++, kinds[k].heap = heap, kinds[k].last = r, kinds[k].zeros = ~0ull;
        else {
            if (!kinds[k].failed) kinds[k].failed_heap = heap;
            if (kinds[k].failed_heap != heap) kinds[k].failed_heap = 0;
            kinds[k].failed++;
        }
    } else
        missed++;
    // A run of equal-sized requests can fail only on the last one. Give the first
    // failure of each kind its own log entry even if startup used up the success budget.
    const int say = r ? fresh && size >= (32u << 20) && said < SAID
                      : k < KINDS && kinds[k].failed == 1 && failures_said < SAID;
    if (say) {
        if (r) said++;
        else failures_said++;
    }
    changed = 1;
    __atomic_store_n(&lock, 0, __ATOMIC_RELEASE);
    if (say) {
        char line[200];
        nx2_mem_callers_text(from, FRAMES, line, sizeof line);
        if (r)
            nx2_log("[alloc] %u KB of the game's heap \"%s\"%s: asked by %s\n", size >> 10, name, most && size + 0x1000 >= most ? " (all it had left)" : "", line);
        else
            nx2_log("[alloc] THE GAME'S HEAP \"%s\" COULDN'T GIVE %u KB (alignment %d; its largest free piece was %u KB): asked by %s\n", name, size >> 10,
                    (s64)align, most >> 10, line);
    }
}

// Only one unresolved large request. A class that ever succeeded can be a normal retry loop.
// Copy its identity under the same lock as the counters. No game memory is read here.
int nx2_allocs_miss(Nx2FitMiss *out) {
    if (!__atomic_load_n(&fails, __ATOMIC_RELAXED)) return 0;
    u32 spins = 0;
    while (__atomic_exchange_n(&lock, 1, __ATOMIC_ACQUIRE)) nx2_spin_backoff(&spins);
    const Kind *one = NULL;
    for (u32 k = 0; !missed && k < nkinds; k++) {
        const Kind *c = &kinds[k];
        if (!c->failed || c->size < LARGE) continue;
        if (one || c->count || !c->failed_heap || !c->most || c->most >= c->size) {
            one = NULL;
            break;
        }
        one = c;
    }
    if (one) {
        *out = (Nx2FitMiss){one->failed_heap, one->size, one->most, one->failed, {0}};
        memcpy(out->name, one->name, sizeof out->name);
    }
    __atomic_store_n(&lock, 0, __ATOMIC_RELEASE);
    return one != NULL;
}

static u64 taken(u64 heap, u64 size, u64 align, u64 d) {
    // (the largest piece it has, asked before: only for a large one. Its own function, with its own lock)
    u64 most = 0;
    const int big = size >= LARGE;
    if (big) most = ((Most) * (const u64 *)(*(const u64 *)heap + 0x90))(heap, (u64)(u32)align);
    const u64 r = real(heap, size, align, d);
    if (big || !r) nx2_allocs_noted(heap, size, (s32)align, r, most, (u64)__builtin_return_address(0), *(const u64 *)__builtin_frame_address(0));
    return r;
}

// The heaps' table of functions is known (heaps.c, from the game's first heap): its function that takes a piece is watched from here on.
void nx2_allocs_watch(u64 vtable) {
    if (real) return;
    u64 *slot = (u64 *)(vtable + 0x30);
    MemoryInfo mi;
    u32 pi;
    const char *m = "?", *m2 = "?";
    if (R_FAILED(svcQueryMemory(&mi, &pi, (u64)slot)) || (mi.perm & Perm_Rw) != Perm_Rw || (u64)slot + 0x68 > mi.addr + mi.size) {
        nx2_log("[alloc] the heaps' table of functions at %x can't be written to: what is taken from the game's heaps is not noted\n", vtable);
        return;
    }
    u64 was = *slot, off = was, most = slot[12], off2 = most;
    if (!nx2_where(was, &m, &off) || !nx2_where(most, &m2, &off2)) {
        nx2_log("[alloc] the heaps' functions at %x are in no module of the game's (%x, %x): what is taken from the game's heaps is not noted\n", vtable, was, most);
        return;
    }
    real = (Take)was;
    __atomic_store_n(slot, (u64)taken, __ATOMIC_RELEASE);
    nx2_log("[alloc] <folder>/allocs is there: each piece of 1 MB and more taken from a heap of the game's is noted, by who asked (%s+%x watched; in "
            "<folder>/allocs.txt)\n", m, off);
}

// (heaps.c's thread) How much of each large piece is still nothing but zeros: `zeros` reads a stretch of the game's heap, ~0 if it can't.
void nx2_allocs_checked(u64 (*zeros)(u64 from, u64 to)) {
    for (u32 k = 0; k < __atomic_load_n(&nkinds, __ATOMIC_ACQUIRE); k++) {
        u32 spins = 0;
        while (__atomic_exchange_n(&lock, 1, __ATOMIC_ACQUIRE)) nx2_spin_backoff(&spins);
        const u64 at = kinds[k].last, size = kinds[k].size;
        __atomic_store_n(&lock, 0, __ATOMIC_RELEASE);
        if (!at || size < (4u << 20)) continue;
        const u64 z = zeros(at, at + size);
        spins = 0;
        while (__atomic_exchange_n(&lock, 1, __ATOMIC_ACQUIRE)) nx2_spin_backoff(&spins);
        if (kinds[k].last == at) kinds[k].zeros = z, changed = 1;
        __atomic_store_n(&lock, 0, __ATOMIC_RELEASE);
    }
}

// (heaps.c's thread) <folder>/allocs.txt, the largest first; only if something changed since it was last written.
void nx2_allocs_written(void) {
    static Kind copy[KINDS];
    static u16 order[KINDS];
    if (!real || !__atomic_exchange_n(&changed, 0, __ATOMIC_ACQ_REL)) return;
    u32 spins = 0;
    while (__atomic_exchange_n(&lock, 1, __ATOMIC_ACQUIRE)) nx2_spin_backoff(&spins);
    const u32 n = nkinds, lost = missed;
    memcpy(copy, kinds, n * sizeof copy[0]);
    __atomic_store_n(&lock, 0, __ATOMIC_RELEASE);
    for (u32 k = 0; k < n; k++) {  // (by size, the largest first: put in its place among those before it)
        u32 j = k;
        for (; j > 0 && copy[order[j - 1]].size < copy[k].size; j--) order[j] = order[j - 1];
        order[j] = (u16)k;
    }
    FILE *f = fopen(nx2_file("allocs.new.txt"), "wb");
    if (!f) return;
    fprintf(f, "nx2-flow allocs 1\n");
    fprintf(f, "game %016llx told %u\n", (unsigned long long)nx2_game_title_id, nx2_told_mb);
    fprintf(f, "kinds %u more %u couldnt %llu\n", n, lost, (unsigned long long)__atomic_load_n(&fails, __ATOMIC_RELAXED));
    fprintf(f, "# size\ttimes\tcouldn't\talignment\tthe heap's largest piece before\tzeros in the last\tthe last at\tits heap at\theap\tasked by\n");
    for (u32 i = 0; i < n; i++) {
        const Kind *c = &copy[order[i]];
        char line[200];
        nx2_mem_callers_text(c->from, FRAMES, line, sizeof line);
        fprintf(f, "%llu\t%u\t%u\t%d\t%llu\t", (unsigned long long)c->size, c->count, c->failed, c->align, (unsigned long long)c->most);
        if (c->zeros == ~0ull)
            fprintf(f, "-");
        else
            fprintf(f, "%llu", (unsigned long long)c->zeros);
        fprintf(f, "\t%llx\t%llx\t%s\t%s\n", (unsigned long long)c->last, (unsigned long long)c->heap, c->name, line);
    }
    const int good = !ferror(f);
    fclose(f);
    if (good) {
        remove(nx2_file("allocs.txt"));
        rename(nx2_file("allocs.new.txt"), nx2_file("allocs.txt"));
    }
}
#endif
