// texhalf.c: a Switch 2 game's textures without their largest level, made so as the game loads them (<folder>/texhalf).
//
// For a game whose texture pool is too small on this console (Ocarina of Time: its pool full right after a save is loaded,
// in the emulator with the console's memory; actors went missing and a load failed). The game reads a texture file (BNTX 4.1.1,
// platform "Ounc") into memory, has the SDK relocate it (nn::util::RelocationTable::Relocate), and only then reads its textures'
// descriptions to take room in its pool and copy them there. The import is answered here: before the SDK's own runs, each plain
// 2D texture of the file whose sides are both min_side or more loses its largest level, in place.
//
// In the GPU's block-linear form, level 1 of a W x H texture is laid exactly as level 0 of a W/2 x H/2 one (each level's block
// height is the base's, made smaller for small levels), so the smaller texture is the old one's bytes from level 1 on. Only
// its description changes (size, levels, block height, its levels' places), the data is moved down over the level taken out,
// and the file's relocation table follows the data's new end. A file is changed only when every texture in it is laid exactly
// as this model says (its table of levels and its size); a file that isn't is left as it is. The same as
// nx2-fit/adhoc/oot/texmip.py, which made the files the emulator showed right (the title) and that halved the pool's
// use at the first scene; the workspace's nx2-fit/adhoc/oot/texhalf_test.py checks this against that, file by file.
//
// The SDK may relocate a file again after unrelocating it: a file done here is marked in its relocation table's word at +0x0C,
// which the SDK's Relocate and Unrelocate don't read (they read +4, +8 and the sections from +0x10), and isn't done twice.
//
// In Auto, <folder>/texhalf enables reduction. Its text may give the smallest side that is cut (default 512).
// "release" after it ("512 release"): the memory a cut file no longer uses is given back to the process (see give_back).
// "two=1024" after it: a texture of both sides 1024 or more loses its two largest levels (a quarter of its sides).
// OoT only: "512 cucco" keeps the hatch item's body and shared fur textures at full resolution.
// The calls run on the game's threads: no C library there (see log.c); only loops of this file's own and nx2_log.
#ifdef NX2_TEXHALF_TEST  // (built on the PC by the workspace's texhalf_test.py: the file's work alone)
#include <stddef.h>
#include <stdint.h>
typedef uint8_t u8;
typedef uint16_t u16;
typedef uint32_t u32;
typedef uint64_t u64;
#else
#include <switch.h>

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "nx2.h"
#endif

#define SIG_BNTX 0x58544E42u  // "BNTX"
#define SIG_OUNC 0x636E754Fu  // "Ounc"
#define SIG_BRTD 0x44545242u  // "BRTD"
#define SIG_BRTI 0x49545242u  // "BRTI"
#define SIG_RLT 0x544C525Fu   // "_RLT"
#define MARK 0x464C4148u      // "HALF": done here
#define MOST 64               // textures in one file, at most (more: the file is left as it is)

__attribute__((unused)) static u32 min_side = 512;
__attribute__((unused)) static void (*sdk_relocate)(void *table);
__attribute__((unused)) static u64 files_done, textures_done, before_bytes, after_bytes, files_left, baked_kept;
// (<folder>/texhalf "dry": each file is checked and what would be cut is counted and said, nothing written: how much smaller a
// game's textures would be, its pictures left as they are. Bananza, 2026-12-11: its later stages need more memory than it has.
// A file relocated again is counted again.)
__attribute__((unused)) static int dry;
__attribute__((unused)) static u64 files_dry;
// (<folder>/texhalf "release", see give_back)
__attribute__((unused)) static int release;
__attribute__((unused)) static u64 released_bytes, release_refused;

static u16 r16(const u8 *p) { return (u16)(p[0] | p[1] << 8); }
static u32 r32(const u8 *p) { return (u32)p[0] | (u32)p[1] << 8 | (u32)p[2] << 16 | (u32)p[3] << 24; }
static u64 r64(const u8 *p) { return r32(p) | (u64)r32(p + 4) << 32; }
static void w16(u8 *p, u32 v) { p[0] = (u8)v, p[1] = (u8)(v >> 8); }
static void w32(u8 *p, u32 v) { p[0] = (u8)v, p[1] = (u8)(v >> 8), p[2] = (u8)(v >> 16), p[3] = (u8)(v >> 24); }
static void w64(u8 *p, u64 v) { w32(p, (u32)v), w32(p + 4, (u32)(v >> 32)); }
static u64 cdiv(u64 a, u64 b) { return (a + b - 1) / b; }
static u64 align_up(u64 a, u64 b) { return cdiv(a, b) * b; }

// (the loops below are ours, not memmove's: the compiler is told not to make library calls of them)
__attribute__((optimize("no-tree-loop-distribute-patterns"))) static void move_down(u8 *to, const u8 *from, u64 n) {
    if (to == from) return;
    u64 k = 0;
    // Texture levels are normally aligned. Load a whole 64-byte block before
    // writing it since the destination can overlap the source at a lower address.
    if ((((u64)to | (u64)from) & 15) == 0) {
        typedef u8 Vec __attribute__((vector_size(16), may_alias));
        for (; k + 64 <= n; k += 64) {
            const Vec *src = (const Vec *)(from + k);
            Vec *dst = (Vec *)(to + k);
            const Vec a = src[0], b = src[1], c = src[2], d = src[3];
            dst[0] = a, dst[1] = b, dst[2] = c, dst[3] = d;
        }
    }
    if ((((u64)to | (u64)from) & 7) == 0)
        for (; k + 8 <= n; k += 8) *(u64 *)(to + k) = *(const u64 *)(from + k);
    for (; k < n; k++) to[k] = from[k];
}
__attribute__((optimize("no-tree-loop-distribute-patterns"))) static void zero(u8 *to, u64 n) {
    for (u64 k = 0; k < n; k++) to[k] = 0;
}

// a format (its number >> 8): bytes of a block, the block's width and height in texels; 0 if not one known here
static int format(u32 fmt, u32 *bpb, u32 *bw, u32 *bh) {
    static const u8 astc[][2] = {{4, 4}, {5, 4}, {5, 5}, {6, 5}, {6, 6}, {8, 5}, {8, 6}, {8, 8}, {10, 5}, {10, 6}, {10, 8}, {10, 10}, {12, 10}, {12, 12}};
    const u32 t = fmt >> 8;
    *bw = *bh = 1;
    switch (t) {
    case 0x02: *bpb = 1; return 1;
    case 0x07: case 0x09: case 0x0a: *bpb = 2; return 1;
    case 0x0b: case 0x0c: case 0x0e: case 0x0f: *bpb = 4; return 1;
    case 0x1a: case 0x1d: *bpb = 8, *bw = *bh = 4; return 1;
    case 0x1b: case 0x1c: case 0x1e: case 0x1f: case 0x20: *bpb = 16, *bw = *bh = 4; return 1;
    }
    if (t >= 0x2d && t <= 0x3a) {
        *bpb = 16, *bw = astc[t - 0x2d][0], *bh = astc[t - 0x2d][1];
        return 1;
    }
    return 0;
}

static u32 level_bhl(u32 bh, u32 h, u32 l, u32 bhl) {
    const u32 hl = (h >> l) ? (h >> l) : 1;
    const u64 rows = cdiv(hl, bh);
    while (bhl > 0 && cdiv(rows, 8) <= (1u << (bhl - 1))) bhl--;
    return bhl;
}
static u64 level_size(u32 bpb, u32 bw, u32 bh, u32 w, u32 h, u32 l, u32 bhl) {
    const u32 wl = (w >> l) ? (w >> l) : 1, hl = (h >> l) ? (h >> l) : 1;
    return align_up(cdiv(wl, bw) * bpb, 64) * align_up(cdiv(hl, bh), 8u << level_bhl(bh, h, l, bhl));
}

#ifdef NX2_LOADER
static int keep_cucco;

// Before relocation BRTI +0x60 is a file offset to a length-prefixed name, not a pointer.
// The hatch item shares its model with PocketCucco and its fur texture with Cojiro.
static const char *cucco_texture(const u8 *file, u64 brtd, u64 at) {
    static const char *const names[] = {
        "Mt_Item_PocketCucco_Body_AO", "Mt_Item_PocketCucco_Body_Nrm", "Mt_Item_PocketCucco_Body_Rgh",
        "Mt_Item_PocketCucco_Body_Alb.00", "Mt_Item_PocketCucco_Body_Alb.01", "Mt_Item_PocketCucco_Body_Alb.02",
        "Mt_Fur_Item_CojiroCucco_Tgt",
    };
    if (at >= brtd || brtd - at < 2) return NULL;
    const u32 len = r16(file + at);
    if (!len || len > brtd - at - 2) return NULL;
    for (u32 i = 0; i < sizeof names / sizeof names[0]; i++) {
        const char *name = names[i];
        u32 k = 0;
        while (k < len && name[k] && file[at + 2 + k] == (u8)name[k]) k++;
        if (k == len && !name[k]) return name;
    }
    return NULL;
}
#endif

// A scene's baked light ("RBake_..." in the ModuleSystem games: Splatoon Raiders has 300, up to 8192 x 8192), which the game
// copies into an atlas of its own. Raiders' ground, which is lit by it, was a flat yellow with reduction on, when these were
// a level smaller (2026-12-15). Left whole.
// (at: the file offset of the texture's length-prefixed name, as BRTI +0x60 is before relocation)
static int baked_light(const u8 *file, u64 brtd, u64 at) {
    static const char prefix[] = "RBake_";
    const u32 n = sizeof prefix - 1;
    if (at >= brtd || brtd - at < 2 + n || r16(file + at) < n) return 0;
    for (u32 k = 0; k < n; k++)
        if (file[at + 2 + k] != (u8)prefix[k]) return 0;
    return 1;
}

// A texture of both sides this or more loses its two largest levels, not one (0: none does). <folder>/texhalf "two=<side>".
u32 nx2_texhalf_two;

typedef struct {
    u8 *brti;
    u32 mips, fmt, w, h, bhl, size, alignment, cut;
    u64 mipat, first;  // the table of its levels' places; where its data begins
} Tex;

// The file at f, before its relocation: its textures made smaller where they may be. -> the relocation table's new place, or
// null when nothing was changed (then nothing was written).
u8 *nx2_texhalf_file(u8 *f, u32 smallest) {
    if (r32(f) != SIG_BNTX || r32(f + 4) != 0 || r32(f + 0x20) != SIG_OUNC || (r16(f + 0x14) & 1)) return NULL;
    const u32 rlt = r32(f + 0x18), fsize = r32(f + 0x1c);
    if (rlt < 0x40 || rlt + 0x40 > fsize || r32(f + rlt) != SIG_RLT || r32(f + rlt + 0xc) == MARK) return NULL;
    const u32 count = r32(f + 0x24);
    const u64 info = r64(f + 0x28), brtd = r64(f + 0x30);
    if (!count || count > MOST || info + 8ull * count > rlt || brtd + 0x10 > rlt || r32(f + brtd) != SIG_BRTD) return NULL;
    if (r32(f + rlt + 4) != rlt || r32(f + rlt + 8) != 2 || r32(f + rlt + 0x10 + 0x18 + 8) != brtd || brtd + r64(f + brtd + 8) != rlt) return NULL;
    const u64 data0 = brtd + 0x10;
    Tex t[MOST];
    u32 order[MOST];
    for (u32 i = 0; i < count; i++) {
        const u64 o = r64(f + info + 8ull * i);
        if (o + 0xa0 > brtd || r32(f + o) != SIG_BRTI) return NULL;
        u8 *b = f + o;
        Tex *x = &t[i];
        x->brti = b, x->mips = r16(b + 0x16), x->fmt = r32(b + 0x1c), x->w = r32(b + 0x24), x->h = r32(b + 0x28), x->bhl = r32(b + 0x34);
        x->size = r32(b + 0x50), x->alignment = r32(b + 0x54), x->mipat = r64(b + 0x70), x->cut = 0;
        u32 bpb, bw, bh;
        // (laid as the model says: one layer, one depth, its levels one after another from the first, their sum its size)
        if (!x->mips || x->mips > 17 || x->mipat + 8ull * x->mips > brtd || !format(x->fmt, &bpb, &bw, &bh) || r32(b + 0x2c) != 1 || r32(b + 0x30) != 1)
            return NULL;
        x->first = r64(f + x->mipat);
        u64 at = x->first;
        for (u32 k = 0; k < x->mips; k++) {
            if (r64(f + x->mipat + 8ull * k) != at) return NULL;
            at += level_size(bpb, bw, bh, x->w, x->h, k, x->bhl);
        }
        if (at - x->first != x->size || x->alignment > 0x200) return NULL;
        // (cut: a plain 2D texture, block-linear, one sample, of more than one level, both sides at least the smallest cut)
        // (cut: the levels it loses, 0 for none)
        x->cut = b[0x11] == 2 && r32(b + 0x5c) == 1 && r16(b + 0x12) == 0 && r32(b + 0x18) == 1 && x->mips >= 2 && x->w >= smallest && x->h >= smallest;
        if (x->cut && nx2_texhalf_two && x->mips >= 3 && x->w >= nx2_texhalf_two && x->h >= nx2_texhalf_two) x->cut = 2;
        // Mario Kart World's tiles of its terrain maps (Map_Grass_..., 512 by 512) have something above the
        // low byte of this word (0x403, 0x304), and what it says is not known: such a texture is left whole.
        if (x->cut && (r32(b + 0x34) >> 8)) x->cut = 0;
        if (x->cut && baked_light(f, brtd, r64(b + 0x60))) {
            x->cut = 0;
#if !defined(NX2_TEXHALF_CAVE) && !defined(NX2_TEXHALF_TEST)
            if (__atomic_add_fetch(&baked_kept, 1, __ATOMIC_RELAXED) == 1)
                nx2_log("[texhalf] baked light (RBake_...) is left at its full size: the first is %u x %u\n", (u64)x->w, (u64)x->h);
#endif
        }
#ifdef NX2_LOADER
        if (keep_cucco && x->cut) {
            const char *name = cucco_texture(f, brtd, r64(b + 0x60));
            if (name) {
                x->cut = 0;
                nx2_log_async("[texhalf] full resolution: %s (%u x %u)\n", name, (u64)x->w, (u64)x->h);
            }
        }
#endif
        if (x->cut) x->bhl = level_bhl(bh, x->h, x->cut, x->bhl);
        order[i] = i;
    }
    for (u32 i = 1; i < count; i++)  // (by where their data is)
        for (u32 j = i; j > 0 && t[order[j]].first < t[order[j - 1]].first; j--) {
            const u32 s = order[j];
            order[j] = order[j - 1], order[j - 1] = s;
        }
    u64 at = data0;
    u32 any = 0;
    for (u32 i = 0; i < count; i++) {
        const Tex *x = &t[order[i]];
        if (align_up(at, x->alignment ? x->alignment : 1) != x->first) return NULL;
        at = x->first + x->size;
        any |= x->cut != 0;
    }
    // (the relocation table follows the data on 4 KB; in files that say a smaller alignment of their own, as many of Mario Kart
    // World's do with 512 bytes, on that)
    u64 end_align = 0x1000;
    if (align_up(at, end_align) != rlt) {
        const u32 shift = f[0x0e];
        if (shift < 9 || shift > 11) return NULL;
        end_align = 1ull << shift;
        if (align_up(at, end_align) != rlt) return NULL;
    }
    if (!any) return NULL;
#if !defined(NX2_TEXHALF_CAVE) && !defined(NX2_TEXHALF_TEST)
    if (dry) {
        u64 before = 0, after = 0, cuts = 0;
        for (u32 i = 0; i < count; i++) {
            if (!t[i].cut) continue;
            const u64 taken = r64(f + t[i].mipat + 8ull * t[i].cut) - t[i].first;
            before += t[i].size, after += t[i].size - taken, cuts++;
        }
        const u64 tex = __atomic_add_fetch(&textures_done, cuts, __ATOMIC_RELAXED);
        const u64 b = __atomic_add_fetch(&before_bytes, before, __ATOMIC_RELAXED), a = __atomic_add_fetch(&after_bytes, after, __ATOMIC_RELAXED);
        const u64 n = __atomic_add_fetch(&files_dry, 1, __ATOMIC_RELAXED);
        if (n <= 3 || n % 250 == 0)
            nx2_log("[texhalf] only counted: %u files, %u textures that would be made smaller: %u MB of them -> %u MB\n", n, tex, b >> 20, a >> 20);
        return NULL;
    }
#endif
    // The checks have passed: from here the file is written. The data is moved down, one texture after another.
    u64 pos = data0;
    u64 before = 0, after = 0, cuts = 0;
    for (u32 i = 0; i < count; i++) {
        Tex *x = &t[order[i]];
        u8 *b = x->brti;
        const u64 start = align_up(pos, x->alignment ? x->alignment : 1);
        zero(f + pos, start - pos);
        if (x->cut) {
            // Every offset was checked against the block layout above. Rebase
            // the levels that stay onto the new start, reading ahead of what is written.
            const u64 second = r64(f + x->mipat + 8ull * x->cut);  // (the first level that stays)
            const u64 taken = second - x->first;
            const u32 w = (x->w >> x->cut) ? (x->w >> x->cut) : 1, h = (x->h >> x->cut) ? (x->h >> x->cut) : 1, mips = x->mips - x->cut;
            const u64 n = x->size - taken;
            move_down(f + start, f + second, n);
            w16(b + 0x16, mips);
            w32(b + 0x24, w), w32(b + 0x28, h), w32(b + 0x2c, 1);
            w32(b + 0x34, x->bhl);
            w32(b + 0x50, (u32)n);
            u8 *levels = f + x->mipat;
            for (u32 k = 0; k < mips; k++)
                w64(levels + 8ull * k, start + (r64(levels + 8ull * (k + x->cut)) - second));
            for (u32 k = mips; k < x->mips; k++) w64(levels + 8ull * k, 0);
            before += x->size, after += n, cuts++;
            pos = start + n;
        } else {
            move_down(f + start, f + x->first, x->size);
            for (u32 k = 0; k < x->mips; k++) w64(f + x->mipat + 8ull * k, r64(f + x->mipat + 8ull * k) - x->first + start);
            pos = start + x->size;
        }
    }
    const u64 new_rlt = align_up(pos, end_align);
    zero(f + pos, new_rlt - pos);
    move_down(f + new_rlt, f + rlt, fsize - rlt);
    u8 *r = f + new_rlt;
    w32(r + 4, (u32)new_rlt);
    w32(r + 0x10 + 0x18 + 0xc, (u32)(new_rlt - brtd));  // (section 1, the BRTD on: its size)
    w32(r + 0xc, MARK);
    w64(f + brtd + 8, new_rlt - brtd);
    w32(f + 0x18, (u32)new_rlt);
    w32(f + 0x1c, (u32)(new_rlt + (fsize - rlt)));
#ifndef NX2_TEXHALF_CAVE  // (built into a game's own code for the emulator, whose pages there can't be written: no counts)
    __atomic_add_fetch(&textures_done, cuts, __ATOMIC_RELAXED);
    __atomic_add_fetch(&before_bytes, before, __ATOMIC_RELAXED);
    __atomic_add_fetch(&after_bytes, after, __ATOMIC_RELAXED);
#else
    (void)before, (void)after, (void)cuts;
#endif
    return r;
}

#ifndef NX2_TEXHALF_TEST
#ifdef NX2_LOADER
// A game that maps each file's memory by itself (MapPhysicalMemory) and has the textures used where the file is keeps all of that
// memory, however small the cut made the file: Splatoon Raiders' 3.3 GB of files were as large with reduction on as without, and
// it ran short of memory either way (2026-12-15). With <folder>/texhalf "release", the whole pages between a cut file's new end
// and its old one go back to the process. Nothing of the file is there any more: the textures' memory (the pool the SDK makes of
// the BRTD block, by the size written there) and the relocation table are below. Only plain memory of that kind is given back,
// by the kernel's own word (it refuses a heap's and what a driver holds); the game's unmapping of the whole stretch, when it
// frees the file, passes over the gap. A game that keeps a freed file's memory for the next one would find the gap: hence asked
// for by a game's folder, not done for all.
static void give_back(const u8 *f, u32 was, u32 is) {
    const u64 from = ((u64)f + is + 0xFFF) & ~0xFFFull, to = ((u64)f + was) & ~0xFFFull;
    if (((u64)f & 0xFFF) || is >= was || to <= from) return;
    if (nx2_lend_has((u64)f)) return;  // (a file in the pages the loader lent, lend.c: not the kernel's to take back)
    MemoryInfo mi;
    u32 pi;
    u32 rc = svcQueryMemory(&mi, &pi, from);
    if (!rc && ((mi.type & 0xFF) != MemType_Heap || mi.attr || mi.perm != Perm_Rw || mi.addr > from || mi.addr + mi.size < to)) rc = 0xFFFF;
    if (!rc) rc = svcUnmapPhysicalMemory((void *)from, to - from);
    if (!rc) {
        __atomic_add_fetch(&released_bytes, to - from, __ATOMIC_RELAXED);
        return;
    }
    const u64 n = __atomic_add_fetch(&release_refused, 1, __ATOMIC_RELAXED);
    if (n <= 3) nx2_log("[texhalf] %x bytes at %x were not given back: %x (ffff: not memory the game mapped by itself)\n", to - from, from, (u64)rc);
    if (n == 64 && !__atomic_load_n(&released_bytes, __ATOMIC_RELAXED)) {
        __atomic_store_n(&release, 0, __ATOMIC_RELAXED);
        nx2_log("[texhalf] no file's memory could be given back in 64 tries: not tried any more\n");
    }
}
#endif

static void relocate(void *table) {
    u8 *t = (u8 *)table;
    if (r32(t) == SIG_RLT) {
        u8 *f = t - r32(t + 4);
        const u32 was = r32(f + 0x1c);
        u8 *moved = nx2_texhalf_file(f, min_side);
        if (moved) {
            t = moved;
            const u64 n = __atomic_add_fetch(&files_done, 1, __ATOMIC_RELAXED);
#ifdef NX2_LOADER
            if (__atomic_load_n(&release, __ATOMIC_RELAXED)) give_back(f, was, r32(f + 0x1c));
#else
            (void)was;
#endif
            if (n <= 3 || n % 1000 == 0)
                nx2_log("[texhalf] %u files, %u textures made smaller: %u MB of them -> %u MB (%u texture files left as they were)\n", n,
                        __atomic_load_n(&textures_done, __ATOMIC_RELAXED), __atomic_load_n(&before_bytes, __ATOMIC_RELAXED) >> 20,
                        __atomic_load_n(&after_bytes, __ATOMIC_RELAXED) >> 20, __atomic_load_n(&files_left, __ATOMIC_RELAXED));
            if ((n <= 3 || n % 1000 == 0) && __atomic_load_n(&released_bytes, __ATOMIC_RELAXED))
                nx2_log("[texhalf]   %u MB of these files' memory given back to the process so far (not given back: %u files')\n",
                        __atomic_load_n(&released_bytes, __ATOMIC_RELAXED) >> 20, __atomic_load_n(&release_refused, __ATOMIC_RELAXED));
        } else if (!dry && r32(t - r32(t + 4)) == SIG_BNTX) {
            __atomic_add_fetch(&files_left, 1, __ATOMIC_RELAXED);
        }
    }
    sdk_relocate(t);
}

#ifdef NX2_LOADER
void nx2_game_setting(const char *key, char *to, u64 room);  // game.c

// Called while binding the SDK import, before any texture is processed.
static int texture_mode(void) {
    char value[16];
    nx2_game_setting("texture_reduction", value, sizeof value);
    if (!strcmp(value, "on")) return 1;
    if (!strcmp(value, "off")) return -1;
    FILE *f = fopen("sdmc:/nx2-flow/menu.cfg", "rb");
    if (!f) return 0;
    int mode = 0;
    char line[256];
    while (fgets(line, sizeof line, f)) {
        if (sscanf(line, " texture_reduction = %15s", value) == 1)
            mode = !strcmp(value, "on") ? 1 : !strcmp(value, "off") ? -1 : 0;
    }
    fclose(f);
    return mode;
}
#endif

void *nx2_texhalf_override(const char *name) {
    if (strcmp(name, "_ZN2nn4util15RelocationTable8RelocateEv")) return NULL;
    // (asked as the modules are bound: the C library may run here)
    int mode = 0;
#ifdef NX2_LOADER
    mode = texture_mode();
    if (mode < 0) {
        nx2_log("[texhalf] texture reduction off in settings\n");
        return NULL;
    }
#endif
    FILE *f = fopen(nx2_file("texhalf"), "rb");
    if (!f && !nx2_auto_oot && !mode) return NULL;
    char text[64] = {0};
    if (f) {
        fread(text, 1, sizeof text - 1, f);
        fclose(f);
    }
    dry = text[0] == 'd' && text[1] == 'r' && text[2] == 'y';
    char *end;
    const unsigned long side = strtoul(text + (dry ? 3 : 0), &end, 10);
#ifdef NX2_LOADER
    keep_cucco = !dry && nx2_game_title_id == 0x0400486024dec000ull &&
                 (!strcmp(end, " cucco") || !strcmp(end, " cucco\n") || !strcmp(end, " cucco\r\n"));
#endif
#ifdef NX2_LOADER
    release = !dry && strstr(end, "release") != NULL;
#endif
    const char *two = strstr(end, "two=");
    const unsigned long two_side = two ? strtoul(two + 4, NULL, 10) : 0;
    if (side >= 16 && side <= 16384) min_side = (u32)side;
    nx2_texhalf_two = two_side >= 32 && two_side <= 16384 && two_side >= min_side ? (u32)two_side : 0;
    sdk_relocate = (void (*)(void *))nx2_symbol(name);
    if (!sdk_relocate) {
        nx2_log("[texhalf] no module defines %s: textures are left as they are\n", name);
        return NULL;
    }
    if (dry)
        nx2_log("[texhalf] <folder>/texhalf says dry: textures of both sides %u or more that would lose their largest level are counted, none changed\n",
                (u64)min_side);
    else
        nx2_log("[texhalf] textures of both sides %u or more lose their largest level as the game loads them\n", (u64)min_side);
    if (nx2_texhalf_two) nx2_log("[texhalf] <folder>/texhalf says two=%u: those of both sides %u or more lose their two largest levels\n", (u64)nx2_texhalf_two, (u64)nx2_texhalf_two);
#ifdef NX2_LOADER
    if (release) nx2_log("[texhalf] <folder>/texhalf says release: the pages a cut file no longer uses are given back to the process\n");
    if (keep_cucco) nx2_log("[texhalf] OoT Cucco item texture test enabled\n");
#endif
    return (void *)relocate;
}
#endif
