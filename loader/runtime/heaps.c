// The game's own heaps, measured as the game runs: each heap of its tree by name, how large it is, and how much of it was never
// in use at any look. Kept in <folder>/heaps.txt, from which a table of heaps that fits the console is made (nx2-fit/fit.py).
//
// Why. A game of this engine (sead: a table of heaps, HeapDef, read at its start) cuts one heap of several GB into named heaps of
// fixed sizes, made for a console with more memory than a program has here. What a heap never uses can be given back only by a
// smaller figure in the table at the next start, and which heaps those are can't be seen from outside: pages never written to
// don't say whose they are, and a block taken and not written to looks free. Two tables made by guess ended the game at its start
// (2026-12-08). The heaps say it themselves: each is an object at the start of its memory (name +0x20, start +0x28, size +0x30,
// parent +0x38, its children's list +0x40), and the common kind keeps a list of its free blocks (+0xb0; a block's size at +0x18).
// Read from the game's own program (its heap's dump function), 2026-12-09.
//
// Only read, never written, and only inside the game's heap, each address asked of the kernel first (a piece lent to the system
// can't be read). The game changes these lists as they are read: a look that doesn't hold together is dropped, the next one counts.
//
// Two figures for each heap, and the table is made from the lesser (fit.py). A look a second misses what is taken and given back
// between two looks; so, once a minute, the free blocks of 1 MB and more are read through as well: the longest run of pages of
// nothing but zeros in them was never written to by anything (the kernel gives memory zeroed, and the heaps here don't fill
// theirs: 4553 MB of zeros in a run of 2026-12-09). That alone would miss a block taken and never written to; the looks see
// those that last. Neither is a proof.
// <folder>/noheaps: none of this.
//
// From the measurement, a table that fits is made here as well (fit.c), once the game has been refused a mapping: this file says
// when that was and what the game had mapped then, and tells fit.c of each look and of the game's end.
#ifdef NX2_LOADER
#include <stdio.h>
#include <string.h>
#include <unistd.h>

#include <switch.h>

#include "nx2.h"

void nx2_heap_game(u64 *base, u64 *size);  // svc.c: the game's heap, as it stands

// (320 were full before a game's large heaps were made: 229 small ones that came and went, a run of 2026-12-09. 2048 were full when
// another game loaded a stage, and 1039 heaps under the stage's own were not read: a run of 2026-12-10)
// (not more rows than the loader's own memory had with 8192 of the rows before <folder>/heapsay: a larger loader leaves a game
// less, and a game told a fixed figure then has less than 64 MB beside its heap. The most seen in use: 3717)
enum { HEAPS = 7936, NAME = 48 };
typedef struct {
    u64 at, start, size, parent, vtable;
    u64 free_now, hole_now, blocks_now;  // (the common kind: its free bytes, its largest free block, how many free blocks)
    u64 free_least, hole_least;          // (the least of them over the looks that held together)
    u64 fresh_now, fresh_least;          // (the longest run of never-written pages in its free blocks, at the last check and the least)
    u64 words[6];                        // (+0xb0 to +0xd8, as last read: for the kinds not read here)
    u32 depth, exp, looks, gone;
    u32 seen, checks;                    // (the looks it was in the tree at; the checks of its free blocks' pages)
    u32 last;                            // (the look it was last in the tree at)
    u32 said_n;                          // (<folder>/heapsay: the lines said of what it holds)
    u64 said;                            // (and the word that was last said of it)
    char name[NAME];
} Heap;
static Heap heaps[HEAPS];
static u32 nheaps, looks_done, looks_torn, rows_reused, rows_missed;
static u64 lo, hi;  // the game's heap: nothing is read outside it
static u64 root_at, started;
static u32 end_asked, end_done;
static u32 fresh_done, fresh_ms, fresh_mb;  // (the checks of free blocks' pages: how many, and the last one's time and MB read)
static u64 short_mapped;                    // (bytes the game had mapped beside its heap at its first refused mapping; 0: none refused)
static u32 short_look, short_is, end_look, thread_up;

// The game's first refused mapping (a thread of the game's: only kept here).
void nx2_heaps_short(u64 mapped) {
    if (__atomic_exchange_n(&short_is, 1, __ATOMIC_ACQ_REL)) return;
    short_look = looks_done;
    __atomic_store_n(&short_mapped, mapped ? mapped : 1, __ATOMIC_RELEASE);
}

static int readable_until(u64 at, u64 limit, u64 *end) {
    if (limit > hi) limit = hi;
    *end = limit;
    if (at < lo || at >= limit) return 0;
    MemoryInfo mi;
    u32 pi;
    if (R_FAILED(svcQueryMemory(&mi, &pi, at))) return 0;
    u64 r = mi.addr + mi.size;
    if (r > limit) r = limit;
    if (r <= at) return 0;
    *end = r;
    return at >= mi.addr && (mi.type & 0xFF) == MemType_Heap && (mi.perm & Perm_R) && !(mi.attr & MemAttr_IsUncached);
}
static int can(u64 at, u64 n) {
    if (at < lo || at > hi || n > hi - at) return 0;
    u64 end;
    return readable_until(at, at + n, &end) && end == at + n;
}
static int rd(u64 at, u64 *v) {
    if ((at & 7) || !can(at, 8)) return 0;
    *v = *(const volatile u64 *)at;
    return 1;
}

// (a name: wherever the game keeps it, its program's read-only data as a rule)
static void name_read(u64 at, char *out) {
    out[0] = 0;
    u32 k = 0;
    for (; k < NAME - 1; k++) {
        const u64 pos = at + k;
        MemoryInfo mi;
        u32 pi;
        if (pos < 0x10000 || R_FAILED(svcQueryMemory(&mi, &pi, pos)) || !mi.type || !(mi.perm & Perm_R) || (mi.attr & MemAttr_IsUncached)) break;
        if (pos < mi.addr || pos - mi.addr >= mi.size) break;
        const u8 c = *(const volatile u8 *)pos;
        if (!c) break;
        out[k] = c < 0x20 || c == 0x7F ? '?' : (char)c;
    }
    out[k] = 0;
}

// The first heap of the tree: an object at the start of its own memory, with no parent, whose table of functions is in one of the
// game's modules; the largest such. Looked for at each page of the game's heap (`step` 0x1000), or at each word of its start.
static u64 root_find(u64 base, u64 size, u64 step) {
    u64 best = 0, best_size = 0;
    for (u64 p = base; p < base + size;) {
        MemoryInfo mi;
        u32 pi;
        if (R_FAILED(svcQueryMemory(&mi, &pi, p)) || mi.addr + mi.size <= p) break;
        u64 end = mi.addr + mi.size;
        if (end > base + size) end = base + size;
        if ((mi.type & 0xFF) == MemType_Heap && (mi.perm & Perm_R) && !(mi.attr & MemAttr_IsUncached)) {
            for (u64 q = (p + step - 1) & ~(step - 1); q + 0x100 <= end;) {
                const u64 next = (q & ~0xFFFFFull) + 0x100000;
                u64 probe_end = (next < end ? next : end) + 0x100;
                if (probe_end > end) probe_end = end;
                u64 r;
                if (!readable_until(q, probe_end, &r)) {
                    q = r;
                    continue;
                }
                for (; q + 0x100 <= r && q < next && q < end; q += step) {
                    const volatile u64 *w = (const volatile u64 *)q;
                    if (w[5] != q || w[7]) continue;
                    const u64 sz = w[6];
                    if (sz < (64ull << 20) || sz > base + size - q) continue;
                    const char *m = "?";
                    u64 o = w[0];
                    if (!nx2_where(w[0], &m, &o)) continue;
                    if (sz > best_size) best = q, best_size = sz;
                }
                if (q < next && q < end) q = r;
                else if (q > next && q < end) q = next;
            }
        }
        p = end;
    }
    return best;
}

// The common kind (sead's ExpHeap): its list of free blocks, read whole. 0: not that kind, or the list didn't hold together.
// `big_at`, `big_size`, `big_n` (or none): its free blocks of 1 MB and more, the BIG largest of them if there are more.
enum { BIG = 24 };
// (`lists`: where in the heap's own record its two lists are, the free blocks' first.)
static int exp_look_at(Heap *h, u64 lists, u64 *big_at, u64 *big_size, u32 *big_n) {
    u32 bigs = 0;
    const u64 at = h->at, from = h->start, to = h->start + h->size;
    u64 w[6];
    for (u32 k = 0; k < 6; k++)
        if (!rd(at + lists + 8 * k, &w[k])) return 0;
    const u64 free_list = at + lists, used_list = at + lists + 0x18;
    const s64 off = (s32)(w[2] >> 32), used_off = (s32)(w[5] >> 32);
    if (off < 0 || off > 0x40 || used_off < 0 || used_off > 0x40) return 0;
    for (u32 k = 0; k < 5; k++) {  // (the lists' ends point at themselves or into the heap)
        if (k == 2) continue;
        const u64 v = w[k], self = k < 2 ? free_list : used_list;
        if (v != self && (v < from || v >= to)) return 0;
    }
    u64 node = w[1], free = 0, hole = 0, blocks = 0;
    while (node != free_list) {
        if (++blocks > 2000000) return 0;
        const u64 block = node - (u64)off;
        u64 size, next;
        if (block < from || block + 0x20 > to || !rd(block + 0x18, &size) || size > h->size || !rd(node + 8, &next)) return 0;
        free += size;
        if (size > hole) hole = size;
        if (big_at && size >= (1u << 20)) {
            u32 k = bigs;
            if (bigs < BIG)
                bigs++;
            else {  // (in place of the smallest kept, if this one is larger)
                k = 0;
                for (u32 j = 1; j < BIG; j++)
                    if (big_size[j] < big_size[k]) k = j;
                if (big_size[k] >= size) k = BIG;
            }
            if (k < BIG) big_at[k] = block + 0x20, big_size[k] = size;
        }
        node = next;
    }
    h->free_now = free, h->hole_now = hole, h->blocks_now = blocks;
    if (free < h->free_least) h->free_least = free;
    if (hole < h->hole_least) h->hole_least = hole;
    if (big_n) *big_n = bigs;
    return 1;
}
// Where the lists are is the same for every heap of a game, and found at the first heap that reads whole, which is the game's
// first heap (the tree is walked from it): +0xB0, or +0xD0 in a later sead (a game's function for a heap's free size, main+157f8a4,
// walks the list at +0xD0 with the link's place at +0xE4; with +0xB0 alone every one of its 788 heaps read as "another kind", and
// nothing of them could be measured: heaps.txt, 2026-12-09). The record's layout up to there, and a block's, are the same.
// (With the later layout only heaps of the first heap's own class are read: that game's heaps of another class keep two pointers
// into themselves at the same place, which would pass for a list's ends.)
static u64 exp_lists, exp_class;
static int exp_look(Heap *h, u64 *big_at, u64 *big_size, u32 *big_n) {
    for (u32 k = 0; k < 6; k++)
        if (!rd(h->at + 0xB0 + 8 * k, &h->words[k])) return 0;
    if (exp_lists == 0xB0) return exp_look_at(h, 0xB0, big_at, big_size, big_n);
    if (exp_lists) return h->vtable == exp_class && exp_look_at(h, exp_lists, big_at, big_size, big_n);
    if (exp_look_at(h, 0xB0, big_at, big_size, big_n)) return exp_lists = 0xB0, 1;
    if (!h->depth && exp_look_at(h, 0xD0, big_at, big_size, big_n)) return exp_class = h->vtable, exp_lists = 0xD0, 1;
    return 0;
}

// The longest run of pages of nothing but zeros in a stretch of the heap (whole pages of it only). Each MB is asked of the kernel
// again just before it is read: the game may lend a piece of its heap meanwhile (a thread's stack is mapped away from it).
static u64 zero_run(u64 from, u64 to) {
    u64 best = 0, run = 0;
    from = (from + 0xFFF) & ~0xFFFull, to &= ~0xFFFull;
    for (u64 p = from; p < to;) {
        u64 end = (p & ~0xFFFFFull) + 0x100000;
        if (end > to) end = to;
        if (!(p & 0xFFFFFF)) svcSleepThread(0);  // (each 16 MB: a thread of the game's that waits for this core goes first)
        for (u64 q = p; q < end;) {
            u64 chunk_end = (q & ~0xFFFFFull) + 0x100000;
            if (chunk_end > end) chunk_end = end;
            u64 r;
            if (!readable_until(q, chunk_end, &r)) {
                run = 0, q = r;
                continue;
            }
            for (; q < r; q += 0x1000) {
                const volatile u64 *v = (const volatile u64 *)q;
                u32 k = 0;
                while (k < 512 && !v[k]) k++;
                if (k < 512)
                    run = 0;
                else if ((run += 0x1000) > best)
                    best = run;
            }
        }
        p = end;
    }
    return best;
}

// (for allocs.c) The bytes of pages of nothing but zeros in a stretch of the game's heap; ~0 if none of it could be read.
static u64 zero_pages(u64 from, u64 to) {
    u64 zeros = 0, read = 0;
    from = (from + 0xFFF) & ~0xFFFull, to &= ~0xFFFull;
    for (u64 p = from; p < to;) {
        u64 end = (p & ~0xFFFFFull) + 0x100000;
        if (end > to) end = to;
        if (!(p & 0xFFFFFF)) svcSleepThread(0);
        for (u64 q = p; q < end;) {
            u64 chunk_end = (q & ~0xFFFFFull) + 0x100000;
            if (chunk_end > end) chunk_end = end;
            u64 r;
            if (!readable_until(q, chunk_end, &r)) {
                q = r;
                continue;
            }
            for (; q < r; q += 0x1000) {
                const volatile u64 *v = (const volatile u64 *)q;
                u32 k = 0;
                while (k < 512 && !v[k]) k++;
                if (k == 512) zeros += 0x1000;
                read += 0x1000;
            }
        }
        p = end;
    }
    return read ? zeros : ~0ull;
}

// A check of every heap's free blocks' pages (some 2 GB/s on the console: a second or so for what this game never touches).
static void fresh_pass(void) {
    static u64 at[BIG], size[BIG];
    const u64 start = armGetSystemTick();
    u64 read = 0;
    for (u32 i = 0; i < nheaps; i++) {
        Heap *h = &heaps[i];
        if (h->gone || !h->exp) continue;
        u32 n = 0;
        if (!exp_look(h, at, size, &n)) continue;  // (its list as it is now, not as it was at the look)
        u64 best = 0;
        for (u32 k = 0; k < n; k++) {
            if (at[k] < h->start || size[k] > h->size || at[k] + size[k] > h->start + h->size) continue;
            const u64 r = zero_run(at[k], at[k] + size[k]);
            read += size[k];
            if (r > best) best = r;
        }
        h->fresh_now = best;
        if (best < h->fresh_least) h->fresh_least = best;
        h->checks++;
    }
    fresh_done++;
    fresh_ms = (u32)(armTicksToNs(armGetSystemTick() - start) / 1000000ull), fresh_mb = (u32)(read >> 20);
}

// <folder>/heapsay: the heaps whose name begins with one of the words in the file (one a line, 8 at most) have their coming, what
// they hold and their going said in the log as it happens, with the look and the second; a line that begins with '>' names one
// heap of which is said, each time it grows by 8 MB, how far the heaps inside it reach. (An actor's heap that is made and ended
// within seconds is otherwise only a row "seen 2" in heaps.txt, and nothing ties it to the log's other lines: a game's player,
// 2026-12-10. Of a heap of the kind not read here the first word kept is taken as where its use ends: it was so for those.)
enum { SAY = 8 };
static char say[SAY][24], say_parent[NAME];
static u32 say_n;
static u64 say_far;
static int said_name(const char *name) {
    for (u32 k = 0; k < say_n; k++) {
        u32 c = 0;
        while (say[k][c] && name[c] == say[k][c]) c++;
        if (!say[k][c]) return 1;
    }
    return 0;
}
static u64 seconds(void) { return armTicksToNs(armGetSystemTick() - started) / 1000000000ull; }
static void say_read(void) {
    FILE *f = fopen(NX2_F("heapsay"), "rb");
    if (!f) return;
    char line[64];
    while (fgets(line, sizeof line, f)) {
        u32 n = 0;
        while (line[n] && line[n] != 10 && line[n] != 13) n++;
        line[n] = 0;
        if (line[0] == '>' && n > 1 && n < NAME) memcpy(say_parent, line + 1, n);
        else if (n && n < 24 && say_n < SAY && line[0] != '>') memcpy(say[say_n++], line, n + 1);
    }
    fclose(f);
    nx2_log("[heaps] <folder>/heapsay is there: %u beginnings of names are followed in the log, and what is inside \"%s\"\n", (u64)say_n, say_parent);
}

static Heap *entry(u64 at, u64 start, u64 size, u64 parent, u64 vtable, u64 name_at, u32 depth) {
    for (u32 k = 0; k < nheaps; k++)
        if (heaps[k].at == at && heaps[k].start == start && heaps[k].size == size && heaps[k].parent == parent) return &heaps[k];
    Heap *h = &heaps[nheaps];
    if (nheaps >= HEAPS) {
        // (the table is full: the smallest heap that has not been in the tree for three looks makes room, if it is smaller than
        // this one or under 1 MB. A game makes and ends small heaps all the time, and its large ones may come late.)
        h = NULL;
        for (u32 k = 0; k < nheaps; k++)
            if (heaps[k].last + 3 <= looks_done && (!h || heaps[k].size < h->size)) h = &heaps[k];
        if (!h || (h->size >= size && h->size >= (1u << 20))) return NULL;
        rows_reused++;
    }
    memset(h, 0, sizeof *h);
    h->at = at, h->start = start, h->size = size, h->parent = parent, h->vtable = vtable, h->depth = depth;
    h->free_least = h->hole_least = h->fresh_least = ~0ull;
    name_read(name_at, h->name);
    if (say_n && said_name(h->name))
        nx2_log("[heaps] look %u, %u s: \"%s\" is there: %u KB at %x, in the heap at %x\n", (u64)looks_done + 1, seconds(), h->name, size >> 10, start, parent);
    if (h == &heaps[nheaps]) __atomic_store_n(&nheaps, nheaps + 1, __ATOMIC_RELEASE);
    return h;
}

// One look at the whole tree, from its first heap down.
static void look(void) {
    static u64 queue[HEAPS];
    static u32 depth[HEAPS];
    u32 head = 0, tail = 0, torn = 0;
    for (u32 k = 0; k < nheaps; k++) heaps[k].gone = 1;
    queue[tail] = root_at, depth[tail++] = 0;
    while (head < tail) {
        const u64 at = queue[head];
        const u32 d = depth[head++];
        u64 w[11];
        int whole = 1;
        for (u32 k = 0; k < 11 && whole; k++) whole = rd(at + 8 * k, &w[k]);
        if (!whole) {
            torn++;
            continue;
        }
        const u64 start = w[5], size = w[6];
        if (!size || start < lo || start > hi || size > hi - start + 0x1000) {
            torn++;
            continue;
        }
        Heap *h = entry(at, start, size, w[7], w[0], w[4], d);
        if (!h) rows_missed++;
        if (h) {
            const int back = h->seen && h->last != looks_done;  // (in the tree again after a look it was not in)
            h->gone = 0, h->seen++, h->last = looks_done + 1;
            if (exp_look(h, NULL, NULL, NULL))
                h->exp = 1, h->looks++;
            else if (h->exp)
                torn++;
            if (say_n && said_name(h->name)) {
                if (back) nx2_log("[heaps] look %u, %u s: \"%s\" (%u KB at %x) is there again\n", (u64)looks_done + 1, seconds(), h->name, size >> 10, start);
                if (!h->exp && h->words[0] != h->said && h->words[0] >= start && h->words[0] <= start + size && h->said_n < 24) {
                    h->said = h->words[0], h->said_n++;
                    nx2_log("[heaps] look %u, %u s: \"%s\" (%u KB at %x) holds %u KB\n", (u64)looks_done + 1, seconds(), h->name, size >> 10, start,
                            (h->words[0] - start) >> 10);
                }
            }
        }
        // its children: a list whose end is at +0x40 (the one before, the next), then how many and where a child's link is in it
        const u64 list = at + 0x40;
        const s64 off = (s32)(w[10] >> 32);
        u64 node = w[9];
        for (u32 n = 0; node != list && n < HEAPS && off > 0 && off < 0x100; n++) {
            const u64 child = node - (u64)off;
            u64 child_parent, next;
            if (child < lo || child >= hi || !rd(child + 0x38, &child_parent) || child_parent != at || !rd(node + 8, &next)) {
                torn++;
                break;
            }
            if (tail < HEAPS) queue[tail] = child, depth[tail++] = d + 1;
            node = next;
        }
    }
    if (say_n)
        for (u32 k = 0; k < nheaps; k++)
            if (heaps[k].gone && heaps[k].last == looks_done && said_name(heaps[k].name))
                nx2_log("[heaps] look %u, %u s: \"%s\" (%u KB at %x) is gone; it was there at %u looks%s\n", (u64)looks_done + 1, seconds(), heaps[k].name,
                        heaps[k].size >> 10, heaps[k].start, (u64)heaps[k].seen, torn ? " (this look did not hold together)" : "");
    if (say_parent[0])
        for (u32 k = 0; k < nheaps; k++) {
            if (heaps[k].gone || strcmp(heaps[k].name, say_parent)) continue;
            u64 held = 0, far = 0;
            u32 n = 0;
            for (u32 c = 0; c < nheaps; c++)
                if (!heaps[c].gone && heaps[c].parent == heaps[k].at && heaps[c].start >= heaps[k].start) {
                    held += heaps[c].size, n++;
                    if (heaps[c].start + heaps[c].size - heaps[k].start > far) far = heaps[c].start + heaps[c].size - heaps[k].start;
                }
            if (far >= say_far + (8u << 20) || (!say_far && far)) {
                say_far = far;
                nx2_log("[heaps] look %u, %u s: \"%s\" (%u KB) has %u heaps inside it of %u KB together; the furthest ends %u KB in\n", (u64)looks_done + 1,
                        seconds(), heaps[k].name, heaps[k].size >> 10, (u64)n, held >> 10, far >> 10);
            }
            break;
        }
    looks_done++;
    if (torn) looks_torn++;
}

static void vtable_text(u64 vtable, char *out, u32 room) {
    const char *m = "?";
    u64 o = vtable;
    nx2_where(vtable, &m, &o);
    snprintf(out, room, "%s+%llx", m, (unsigned long long)o);
}

// (in the order of the tree: a heap, then its children)
static u32 ordered(u32 *order) {
    u32 n = 0;
    const u32 count = nheaps;
    u8 put[HEAPS];
    memset(put, 0, sizeof put);
    for (u32 k = 0; k < count; k++) {  // (each heap with no parent in the table, then what hangs from it)
        if (put[k]) continue;
        int has = 0;
        for (u32 j = 0; j < count && !has; j++) has = j != k && heaps[j].at == heaps[k].parent && heaps[k].parent;
        if (has) continue;
        u32 from = n;
        order[n++] = k, put[k] = 1;
        while (from < n) {  // (breadth first below it; then sorted by the walk itself: a parent always comes before its children)
            const u32 p = order[from++];
            for (u32 j = 0; j < count; j++)
                if (!put[j] && heaps[j].parent == heaps[p].at) order[n++] = j, put[j] = 1;
        }
    }
    return n;
}

static void file_write(void) {
    static int first = 1;
    if (first) {  // (the run before this one's is kept beside it: a run that ends at its start doesn't lose what a long one found)
        first = 0;
        remove(nx2_file("heaps.prev.txt"));
        rename(nx2_file("heaps.txt"), nx2_file("heaps.prev.txt"));
    }
    FILE *f = fopen(nx2_file("heaps.new.txt"), "wb");
    if (!f) return;
    fprintf(f, "nx2-flow heaps 2\n");
    fprintf(f, "game %016llx told %u\n", (unsigned long long)nx2_game_title_id, nx2_told_mb);
    fprintf(f, "heap %llx %llu\n", (unsigned long long)lo, (unsigned long long)(hi - lo));
    fprintf(f, "looks %u torn %u seconds %llu\n", looks_done, looks_torn, (unsigned long long)(armTicksToNs(armGetSystemTick() - started) / 1000000000ull));
    fprintf(f, "checks %u ms %u mb %u\n", fresh_done, fresh_ms, fresh_mb);
    fprintf(f, "rows %u of %u reused %u missed %u\n", nheaps, (u32)HEAPS, rows_reused, rows_missed);
    {  // (for the fit, here and on the PC: the table the game used, what its table keeps apart, when it ran short, how it ended)
        char name[160];
        u32 size = 0;
        u64 sum = 0;
        if (nx2_fit_table_known(name, sizeof name, &size, &sum)) fprintf(f, "table %s %u %llx\n", name, size, (unsigned long long)sum);
        if (nx2_game_apart_mb) fprintf(f, "apart %u\n", nx2_game_apart_mb);
        const u64 mapped = __atomic_load_n(&short_mapped, __ATOMIC_ACQUIRE);
        if (mapped) fprintf(f, "short %llu look %u\n", (unsigned long long)mapped, short_look);
        if (end_look) fprintf(f, "end %u\n", end_look);
    }
    fprintf(f, "# at\tdepth\tparent\tstart\tsize\ttable\tkind\tlooks\tgone\tfree now\thole now\tfree least\thole least\tblocks\tseen\tchecks\tfresh now\tfresh "
               "least\twords\tname\n");
    static u32 order[HEAPS];
    const u32 n = ordered(order);
    for (u32 i = 0; i < n; i++) {
        const Heap *h = &heaps[order[i]];
        char vt[48];
        vtable_text(h->vtable, vt, sizeof vt);
        fprintf(f, "%llx\t%u\t%llx\t%llx\t%llu\t%s\t%s\t%u\t%u\t%llu\t%llu\t%llu\t%llu\t%llu\t%u\t%u\t%llu\t%llu\t%llx %llx %llx %llx %llx %llx\t%s\n",
                (unsigned long long)h->at, h->depth, (unsigned long long)h->parent, (unsigned long long)h->start, (unsigned long long)h->size, vt,
                h->exp ? "exp" : "other", h->looks, h->gone, (unsigned long long)h->free_now, (unsigned long long)h->hole_now,
                (unsigned long long)(h->looks ? h->free_least : 0), (unsigned long long)(h->looks ? h->hole_least : 0), (unsigned long long)h->blocks_now,
                h->seen, h->checks, (unsigned long long)h->fresh_now, (unsigned long long)(h->checks ? h->fresh_least : 0), (unsigned long long)h->words[0],
                (unsigned long long)h->words[1], (unsigned long long)h->words[2], (unsigned long long)h->words[3], (unsigned long long)h->words[4],
                (unsigned long long)h->words[5], h->name);
    }
    const int good = !ferror(f);
    fclose(f);
    if (good) {
        remove(nx2_file("heaps.txt"));
        rename(nx2_file("heaps.new.txt"), nx2_file("heaps.txt"));
    }
}

// For fit.c: the heaps as the file has them, in its order; and, once the game has been refused a mapping, the table for the next start.
static void fit_made(int last) {
    const u64 mapped = __atomic_load_n(&short_mapped, __ATOMIC_ACQUIRE);
    Nx2FitMiss miss;
    // A real mapping shortage always takes precedence. Missing or recycled rows also
    // make it impossible to rule out a second heap with the same name.
    if (mapped || rows_missed || rows_reused || looks_torn || !nx2_allocs_miss(&miss)) {
        nx2_fit_cancel_balance();
        if (!mapped) return;
    }
    static Nx2FitHeap m[HEAPS];
    static u32 order[HEAPS];
    const u32 n = mapped ? ordered(order) : nheaps;
    for (u32 i = 0; i < n; i++) {
        const Heap *h = &heaps[mapped ? order[i] : i];
        m[i] = (Nx2FitHeap){h->at, h->parent, h->size, h->looks ? h->hole_least : 0, h->checks ? h->fresh_least : 0, h->exp, h->looks, h->checks, h->gone, h->seen, h->name};
    }
    const u32 elapsed = (u32)(armTicksToNs(armGetSystemTick() - started) / 1000000000ull);
    if (mapped)
        nx2_fit_propose(m, n, looks_torn, looks_done, elapsed, mapped, nx2_game_apart_mb, nx2_told_mb, nx2_told_from, last);
    else
        nx2_fit_balance(m, n, &miss, looks_done, elapsed);
}

// The table as it stands, in the log. Nothing of the game's is read here: it may be said from a thread of the game's.
void nx2_heaps_said(const char *when) {
    const u32 count = __atomic_load_n(&nheaps, __ATOMIC_ACQUIRE);
    if (!count) {
        nx2_log("[heaps] %s: no heaps of the game's are known (no tree of the kind this reads, or not yet)\n", when);
        return;
    }
    nx2_log("[heaps] %s: %u heaps of the game's after %u looks (%u of them didn't hold together) and %u checks of their free blocks' pages (the last: %u MB "
            "in %u ms); those of 1 MB and more, a child under its parent:\n", when, (u64)count, (u64)looks_done, (u64)looks_torn, (u64)fresh_done, (u64)fresh_mb,
            (u64)fresh_ms);
    static u32 order[HEAPS];
    static u32 busy;
    if (__atomic_exchange_n(&busy, 1, __ATOMIC_ACQUIRE)) return;
    const u32 n = ordered(order);
    for (u32 i = 0; i < n; i++) {
        const Heap *h = &heaps[order[i]];
        if (h->size < (1u << 20)) continue;
        static const char dots[] = "........";
        const char *indent = dots + (h->depth < 8 ? 8 - h->depth : 0);
        if (h->exp && h->looks)
            nx2_log("[heaps]   %s%s: %u KB at %x; free %u KB now, never less than %u KB; its largest free block %u KB now, never less than %u KB; never "
                    "written to, in one piece of a free block: %u KB at the least (%u checks)%s\n", indent, h->name, h->size >> 10, h->start, h->free_now >> 10,
                    h->free_least >> 10, h->hole_now >> 10, h->hole_least >> 10, (h->checks ? h->fresh_least : 0) >> 10, (u64)h->checks,
                    h->gone ? " (gone since)" : "");
        else
            nx2_log("[heaps]   %s%s: %u KB at %x; another kind of heap (words %x %x %x %x)%s\n", indent, h->name, h->size >> 10, h->start, h->words[0],
                    h->words[1], h->words[2], h->words[3], h->gone ? " (gone since)" : "");
    }
    __atomic_store_n(&busy, 0, __ATOMIC_RELEASE);
}

static Thread thread;
static void run(void *arg) {
    (void)arg;
    started = armGetSystemTick();
    say_read();
    u64 base = 0, size = 0;
    for (u32 tries = 0;; tries++) {
        for (u32 tenth = 0; tenth < 10; tenth++) {
            if (__atomic_load_n(&end_asked, __ATOMIC_ACQUIRE)) {  // (the game ended itself before any heap of its own was found)
                nx2_fit_died(0, __atomic_load_n(&short_is, __ATOMIC_ACQUIRE) != 0);
                nx2_patch_died(tries, __atomic_load_n(&short_is, __ATOMIC_ACQUIRE) != 0);
                __atomic_store_n(&end_done, 1, __ATOMIC_RELEASE);
                return;
            }
            svcSleepThread(100000000ull);
        }
        nx2_patch_looked(tries);  // (changes to the game's code on trial, fit.c: a game with no heaps of the kind read here has them tried too)
        nx2_fit_ran(tries);       // (and a table of heaps on trial)
        nx2_heap_game(&base, &size);
        if (size) {
            lo = base, hi = base + size;
            // (at a page's start, as an arena's first object is; if none is found so in half a minute, at any word of the first 256 MB)
            root_at = tries < 30 ? root_find(base, size, 0x1000) : root_find(base, size < (256ull << 20) ? size : 256ull << 20, 8);
            if (root_at) break;
        }
        if (tries == 120)
            nx2_log("[heaps] no tree of heaps of the kind this reads was found in the game's heap (%u MB at %x) in two minutes: still looking each second\n", size >> 20, base);
    }
    {
        u64 w[12] = {0};
        for (u32 k = 0; k < 12; k++) rd(root_at + 8 * k, &w[k]);
        char name[NAME], vt[48];
        name_read(w[4], name);
        vtable_text(w[0], vt, sizeof vt);
        nx2_log("[heaps] the game's first heap is at %x (%u MB into its heap): \"%s\", %u MB, its functions at %s; its children's list: %x %x %x\n", root_at,
                (root_at - lo) >> 20, name, w[6] >> 20, vt, w[8], w[9], w[10]);
        FILE *on = fopen(nx2_file("allocs"), "rb");  // (who takes the heaps' memory: allocs.c)
        if (on) {
            fclose(on);
            if (w[0]) nx2_allocs_watch(w[0]);
        }
    }
    // (<folder>/heapsoften: the file at every look for the first five minutes, not every 10 or 30 s: a game that ends before the
    // next writing leaves the reading from up to 30 s before, which says nothing of what it was doing when it ended. 2026-12-11)
    u32 often = 0;
    {
        FILE *o = fopen(nx2_file("heapsoften"), "rb");
        if (o) {
            fclose(o), often = 300;
            nx2_log("[heaps] <folder>/heapsoften is there: heaps.txt is written at every look for the first %u looks\n", (u64)often);
        }
    }
    u32 short_seen = 0;
    const u32 patch_seconds = (u32)(armTicksToNs(armGetSystemTick() - started) / 1000000000ull);  // (the game's run before its first heap was found)
    for (u32 n = 0;; n++) {
        u64 now_base = 0, now_size = 0;
        nx2_heap_game(&now_base, &now_size);
        if (now_base == lo && now_size) hi = lo + now_size;
        look();
        nx2_fit_looked(looks_done);
        nx2_patch_looked(patch_seconds + n);
        // (the free blocks' pages: 10, 25 and 45 seconds on, then each minute, and at once when the game is first refused a mapping:
        // a run of 2026-12-09 was refused one after 39 s, before the first check, and nothing could be said of its heaps)
        const u32 short_now = __atomic_load_n(&short_is, __ATOMIC_ACQUIRE);
        const int first_short = short_now && !short_seen;
        short_seen = short_now;
        if (n == 10 || n == 25 || n % 60 == 45 || first_short) fresh_pass();
        // (the large pieces taken, how much of each is still zeros: a minute and a half on, when the game's start is over, then each
        // five minutes, and when it is first refused a mapping. Some GB read each time: not more often)
        if (n == 90 || n % 300 == 150 || first_short) nx2_allocs_checked(zero_pages);
        if (n == 50 || n % 300 == 299) nx2_heaps_said(n == 50 ? "fifty seconds on" : "five minutes on");
        if ((n < often) || (n < 60 ? n % 10 == 9 : n % 30 == 29) || first_short) file_write(), fit_made(0), nx2_allocs_written();
        // (a second between looks, in tenths: the end of the game asks for one more look and the file at once, nx2_heaps_end)
        for (u32 tenth = 0; tenth < 10; tenth++) {
            if (__atomic_load_n(&end_asked, __ATOMIC_ACQUIRE)) {
                nx2_fit_died(looks_done, __atomic_load_n(&short_is, __ATOMIC_ACQUIRE) != 0);  // (first: a fitted table on trial is taken back at the next start, whatever else gets done)
                nx2_patch_died(patch_seconds + n, __atomic_load_n(&short_is, __ATOMIC_ACQUIRE) != 0);
                end_look = looks_done ? looks_done : 1;
                look();
                fresh_pass();
                file_write();
                fit_made(1);
                nx2_allocs_written();
                __atomic_store_n(&end_done, 1, __ATOMIC_RELEASE);
                return;
            }
            svcSleepThread(100000000ull);
        }
    }
}

// The game ends itself (a thread of the game's: nothing of the C library here). The thread that measures looks once more, checks
// the free blocks' pages and writes the file (and the table for the next start, fit.c); waited for, ten seconds at the most, then
// the table is said as it stands.
void nx2_heaps_end(const char *when) {
    if (!__atomic_load_n(&thread_up, __ATOMIC_ACQUIRE) || __atomic_exchange_n(&end_asked, 1, __ATOMIC_ACQ_REL)) return;
    for (u32 k = 0; k < 1000 && !__atomic_load_n(&end_done, __ATOMIC_ACQUIRE); k++) svcSleepThread(10000000ull);
    if (root_at) nx2_heaps_said(when);
}

void nx2_heaps_watch(void) {
    FILE *off = fopen(nx2_file("noheaps"), "rb");
    if (off) {
        fclose(off);
        nx2_log("[heaps] <folder>/noheaps is there: the game's heaps are not measured\n");
        return;
    }
    // (On core 4, below every thread of the game's: a look over some 2700 heaps took about 0.3 s of a core each second, and on the
    // process's default core (0 to 2, where the game's own threads are) at the game's own priority (44, its main thread's) the game
    // waited for it: Ocarina of Time showed a wait of 45 ms or more between two pictures in most stretches of 256, a stutter the user
    // saw; log, 2026-12-10. A game's threads get cores 0 to 2 unless they ask for more; the process may use 0 to 5. Where that
    // can't be had, as before.)
    int where = 4;
    if (R_FAILED(threadCreate(&thread, run, NULL, NULL, 0x10000, 0x3B, 4))) {
        where = -1;
        if (R_FAILED(threadCreate(&thread, run, NULL, NULL, 0x10000, 0x2C, -2))) return;
    }
    if (R_FAILED(threadStart(&thread))) {
        nx2_log("[heaps] the reader of the game's heaps couldn't be started: the game's heaps are not measured\n");
        return;
    }
    __atomic_store_n(&thread_up, 1, __ATOMIC_RELEASE);
    nx2_log("[heaps] the reader of the game's heaps runs %s\n", where == 4 ? "on core 4, below every thread of the game's (priority 59)" : "on the default core at priority 44 (core 4 at priority 59 was refused)");
}
#endif
