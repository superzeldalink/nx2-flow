// Breath of the Wild's Switch 2 Edition (04007ef00011e001, 1.9.0): how full its own heaps are, in the log.
//
// Its heaps have fixed sizes, cut by a patch to fit in the memory of a Switch title, and it doesn't say when one is full: textures
// stay flat, objects are missing, or it ends. So their room is said here, about every ten seconds when it changed.
// This runs on the thread that shows the pictures: no C library.
#include <switch.h>

#include "nx2.h"

#ifdef NX2_LOADER
#define TITLE 0x04007ef00011e001ull
// (the globals and the places in the objects are those of main 417ADA05F4C747CD9A2B408FF581A526)
enum { ROOTS = 0x1f20e78, RESOURCES = 0x1f939a0, PLACEMENT = 0x1f926b8, FIXED = 0x1f42288 };
enum { SMALL = 0x9c09a8 + 0x20, LARGE = 0x9c0aa8 + 0x20, TEXTURES = 0x9c0910 + 0x3b8 };
enum { STORE_USED = 0x5db8, STORE_FREE = 0x5dc0 };

static const Nx2Module *game;
static int state;  // (0: not looked yet, 1: this game, 2: not)

static u64 word(u64 at) {  // (0 when there is nothing to read)
    static struct {
        u64 from, to;
    } known[8];
    static u32 next;
    if (!at || at & 7) return 0;
    for (u32 k = 0; k < 8; k++)
        if (at >= known[k].from && at + 8 <= known[k].to) return *(const volatile u64 *)at;
    MemoryInfo mi;
    u32 pi;
    if (R_FAILED(svcQueryMemory(&mi, &pi, at)) || !mi.type || !(mi.perm & Perm_R) || at + 8 > mi.addr + mi.size) return 0;
    known[next & 7].from = mi.addr, known[next & 7].to = mi.addr + mi.size, next++;
    return *(const volatile u64 *)at;
}
static u64 global(u64 a) { return word((u64)nx2_host(game, a)); }

typedef struct {
    u64 size, free;
} Room;
// (sead::Heap: its size, and the function that adds up its free blocks, under the heap's own lock)
static Room room(u64 heap) {
    Room r = {0, 0};
    const u64 table = word(heap);
    const u64 low = (u64)nx2_host(game, game->data_off), code = (u64)nx2_host(game, 0);
    if (table < low || table > low + (game->end - game->data_off)) return r;
    const u64 f = word(table + 0x78);
    if (f < code || f > code + game->data_off) return r;
    r.size = word(heap + 0x40) >> 20;
    r.free = ((u64(*)(u64))f)(heap) >> 20;
    return r;
}

// each picture shown
void nx2_bwmem_picture(void) {
    if (state == 2) return;
    if (!state) {
        for (unsigned k = 0; k < nx2_module_count; k++)
            if (nx2_modules[k].name[0] == 'm' && nx2_modules[k].name[1] == 'a' && nx2_modules[k].name[2] == 'i') game = &nx2_modules[k];
        // (the start of the function that takes a piece of the texture store)
        state = nx2_game_title_id == TITLE && game && game->end > RESOURCES && *(const u32 *)nx2_host(game, 0x11c7018) == 0xf96ede69 ? 1 : 2;
        if (state == 2) return;
    }
    static u32 n;
    static u64 most, least = ~0ull, said_at, was[6];
    const u64 res = global(RESOURCES), store = res ? word(res + TEXTURES) : 0;
    if (!store) return;
    const u64 used = word(store + STORE_USED), left = word(store + STORE_FREE);
    if (used > most) most = used;
    if (left < least) least = left;
    if (++n % 64) return;
    const u64 now = armGetSystemTick(), second = armGetSystemTickFreq();
    if (now - said_at < 10 * second) return;
    const Room l = room(word(res + LARGE)), s = room(word(res + SMALL)), root = room(word(global(ROOTS)));
    const u64 placement = global(PLACEMENT), fixed = global(FIXED);
    const Room p = room(placement ? word(placement + 0x198) : 0), f = room(fixed ? word(fixed + 0x30) : 0), t = room(fixed ? word(fixed + 0x280) : 0);
    const u64 is[6] = {left >> 20, l.free, s.free, p.free, f.free, t.free};
    int changed = now - said_at > 120 * second;
    for (u32 k = 0; k < 6; k++) changed |= (is[k] > was[k] ? is[k] - was[k] : was[k] - is[k]) >= 8;
    if (!changed) return;
    said_at = now;
    for (u32 k = 0; k < 6; k++) was[k] = is[k];
    nx2_log_async("[bwmem] free MB: textures %u of %u (least %u); large %u of %u, small %u of %u\n", left >> 20, (used + left) >> 20, least >> 20, l.free, l.size, s.free, s.size);
    nx2_log_async("[bwmem]   placed objects %u of %u, fixed %u of %u, texture arrays %u of %u, root %u of %u\n", p.free, p.size, f.free, f.size, t.free, t.size, root.free, root.size);
    least = left, most = used;
}
#endif
