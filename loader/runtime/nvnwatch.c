// A Switch 2 game's own NVN, watched: the game draws through its SDK's driver (<folder>/native), and what it asks of the
// graphics processor goes by where this port can't see. A game was closed by the system between its twelfth second and
// its eighteenth with a black screen and no word (2026-11-24): to tell whether that follows its first work for the graphics
// processor, the driver's functions that hand work over (a queue's) and show a picture (a window's) are counted here as the game
// calls them, and with <folder>/nogpu there the lists of commands are never handed over and no picture is shown.
#ifdef __SWITCH2__
#include <stdio.h>
#include <string.h>

#include <switch.h>

#include "nx2.h"
#include "spinlock.h"
void nx2_log(const char *fmt, ...);

typedef u64 (*Fn4)(u64, u64, u64, u64);
typedef void *(*Loader)(const char *);
typedef void *(*GetProc)(void *, const char *);

static GetProc real_get;
static int nogpu;
enum { WATCHED = 24 };
static struct {
    char name[56];
    Fn4 real;
    u32 calls;
    int hud_open, hud_close, hud_present;
    int held;  // (not done with <folder>/nogpu there)
    int shows;  // (it shows a picture: the game's pictures a second are said by these)
} watched[WATCHED];
static u32 watched_count;

// Each watched call, as it begins and as it ends, kept in a ring that netwatch.c sends to a computer: the call a thread was in when
// the game ended is the one with a beginning and no end.
struct nx2_nvn_mark nx2_nvn_ring[NX2_NVN_RING];
u32 nx2_nvn_ring_in;
static void mark(u32 k, u32 n, u32 phase, u64 a, u64 b, u64 r) {
    const u32 at = __atomic_fetch_add(&nx2_nvn_ring_in, 1, __ATOMIC_RELAXED) % NX2_NVN_RING;
    u64 tls;
    __asm__("mrs %0, tpidrro_el0" : "=r"(tls));
    nx2_nvn_ring[at] = (struct nx2_nvn_mark){.thread = tls, .a = a, .b = b, .r = r, .call = n, .what = (u16)k, .phase = (u16)phase};
}

// The game's textures of 4 MB and more, by size, kind and who made them: how many, and how much of a pool's memory they take.
// Why: a game that sizes what it draws into for a television of 3840 by 2160 takes several GB for it at its start whatever the
// screen is (one game: 3.1 GB of pools, 60 MB of them ever written to; logs, 2026-12-09). Which textures those are, and which
// place of the game's code asks for them, says what a patch has to make smaller. Asked of the driver itself as each is made.
enum { TEXKINDS = 160, TEX_FRAMES = 8 };
static struct {
    u32 w, h, d, levels, format, target, count;
    u64 bytes, from[TEX_FRAMES];
} texkinds[TEXKINDS];
static u32 ntexkinds, tex_lock, tex_count, tex_missed;
static u64 tex_bytes;
static void *device_seen;
typedef int (*GetInt)(const void *);
typedef u64 (*GetSize)(const void *);
static void texture_seen(u64 texture, u64 builder, u64 back, u64 frame) {
    static GetInt width, height, depth, levels, format, target;
    static GetSize storage;
    static int asked;
    if (!device_seen) return;
    if (!__atomic_exchange_n(&asked, 1, __ATOMIC_ACQUIRE)) {
        width = (GetInt)real_get(device_seen, "nvnTextureGetWidth"), height = (GetInt)real_get(device_seen, "nvnTextureGetHeight");
        depth = (GetInt)real_get(device_seen, "nvnTextureGetDepth"), levels = (GetInt)real_get(device_seen, "nvnTextureGetLevels");
        format = (GetInt)real_get(device_seen, "nvnTextureGetFormat"), target = (GetInt)real_get(device_seen, "nvnTextureGetTarget");
        __atomic_store_n(&storage, (GetSize)real_get(device_seen, "nvnTextureBuilderGetStorageSize"), __ATOMIC_RELEASE);
    }
    const GetSize size_of = __atomic_load_n(&storage, __ATOMIC_ACQUIRE);
    if (!size_of || !width || !height || !depth || !levels || !format || !target) return;
    const u64 bytes = size_of((const void *)builder);
    __atomic_add_fetch(&tex_count, 1, __ATOMIC_RELAXED), __atomic_add_fetch(&tex_bytes, bytes, __ATOMIC_RELAXED);
    if (bytes < (4ull << 20)) return;
    const void *t = (const void *)texture;
    const u32 w = (u32)width(t), h = (u32)height(t), d = (u32)depth(t), l = (u32)levels(t), f = (u32)format(t), g = (u32)target(t);
    u64 from[TEX_FRAMES];
    nx2_mem_callers(back, frame, from, TEX_FRAMES);
    u32 spins = 0;
    while (__atomic_exchange_n(&tex_lock, 1, __ATOMIC_ACQUIRE)) nx2_spin_backoff(&spins);
    u32 k = 0;
    for (; k < ntexkinds; k++)
        if (texkinds[k].w == w && texkinds[k].h == h && texkinds[k].d == d && texkinds[k].levels == l && texkinds[k].format == f && texkinds[k].target == g &&
            !memcmp(texkinds[k].from, from, sizeof from))
            break;
    const int fresh = k == ntexkinds && k < TEXKINDS;
    if (fresh) {
        texkinds[k].w = w, texkinds[k].h = h, texkinds[k].d = d, texkinds[k].levels = l, texkinds[k].format = f, texkinds[k].target = g;
        memcpy(texkinds[k].from, from, sizeof from);
        ntexkinds++;
    }
    if (k < TEXKINDS) texkinds[k].count++, texkinds[k].bytes += bytes;
    else tex_missed++;
    __atomic_store_n(&tex_lock, 0, __ATOMIC_RELEASE);
    if (fresh) {
        char line[260];
        nx2_mem_callers_text(from, TEX_FRAMES, line, sizeof line);
        nx2_log_async("[nvn] a texture of %u by %u by %u, %u levels, format %u, target %u: %u KB of a pool; made from %s\n", (u64)w, (u64)h, (u64)d, (u64)l, (u64)f, (u64)g,
                bytes >> 10, line);
    }
}
void nx2_nvn_textures_said(void) {
    const u32 n = ntexkinds;
    if (!tex_count) return;
    nx2_log_async("[nvn] the game has made %u textures, %u MB of pools' memory in all; those of 4 MB and more, by size and maker (%u kinds; %u more not kept):\n",
            (u64)tex_count, tex_bytes >> 20, (u64)n, (u64)tex_missed);
    for (u32 k = 0; k < n; k++) {
        char line[260];
        nx2_mem_callers_text(texkinds[k].from, TEX_FRAMES, line, sizeof line);
        nx2_log_async("[nvn]   %u of %u by %u by %u, %u levels, format %u, target %u: %u MB in all; from %s\n", (u64)texkinds[k].count, (u64)texkinds[k].w,
                (u64)texkinds[k].h, (u64)texkinds[k].d, (u64)texkinds[k].levels, (u64)texkinds[k].format, (u64)texkinds[k].target, texkinds[k].bytes >> 20, line);
    }
}

// A picture that came later than its screen could have shown it, and what it waited for: how long the window's next picture was
// waited for since the last one (long: the graphics processor or the screen was late; short: the game's own thread was), and the
// longest of the other calls to the driver, on any thread.
static u64 late_wait, late_other;  // (ticks; the second's low 8 bits are which call)
static void late_said(u64 gap, u32 n) {
    static u64 usual, since;
    static u32 lines;  // (at most 20 in ten seconds)
    const u64 wait = __atomic_exchange_n(&late_wait, 0, __ATOMIC_RELAXED), other = __atomic_exchange_n(&late_other, 0, __ATOMIC_RELAXED);
    const u64 us = armTicksToNs(gap) / 1000;
    const u64 now = armGetSystemTick();
    if (now - since > armGetSystemTickFreq() * 10) since = now, lines = 0;
    if (usual && us > usual + usual / 2 && us > 12000 && lines < 20) {
        lines++;
        nx2_log_async("[nvn] picture %u came %u us after the last (as a rule %u): %u us of it waited for the window's; the longest other call %s, %u us\n", (u64)n, us, usual,
                      armTicksToNs(wait) / 1000, other ? watched[other & 255].name : "none", armTicksToNs(other >> 8) / 1000);
    }
    usual = usual ? (usual * 15 + (us < 50000 ? us : 50000)) / 16 : us;
}
static void late_took(u32 k, u64 ticks) {
    if (watched[k].shows) return;
    if (!strcmp(watched[k].name, "nvnWindowAcquireTexture")) {
        __atomic_add_fetch(&late_wait, ticks, __ATOMIC_RELAXED);
        return;
    }
    if (!strcmp(watched[k].name, "nvnQueueFinish")) return;  // (a movie's thread waits in it for each of its pictures)
    const u64 v = ticks << 8 | k;
    u64 was = __atomic_load_n(&late_other, __ATOMIC_RELAXED);
    while (v > was && !__atomic_compare_exchange_n(&late_other, &was, v, 0, __ATOMIC_RELAXED, __ATOMIC_RELAXED)) {}
}

// A movie's own pictures: its player ends each with nvnQueueFinish on a queue of its own, while the game shows pictures at its own
// rate whether or not the movie has a new one. How evenly they come is said for each 256 of them and as the movie's queue goes quiet,
// with the longest read of the game's files meanwhile.
enum { MOVIES = 16 };
static struct {
    u64 queue, last, longest;
    u32 n, early, late, very_late;
} movies[MOVIES];
static u32 movies_lock;
static void movie_said(u32 k) {
    const u64 read = __atomic_exchange_n(&nx2_read_longest, 0, __ATOMIC_RELAXED);
    nx2_log_async("[movie] %u pictures of the movie on queue %x: %u came within 12 ms of the last, %u after 21 to 29 ms, %u later still, the longest %u us; the longest read of the game's files %u us (%u KB)\n",
                  (u64)movies[k].n, movies[k].queue, (u64)movies[k].early, (u64)movies[k].late, (u64)movies[k].very_late, armTicksToNs(movies[k].longest) / 1000, read >> 24, read & 0xFFFFFF);
    movies[k].n = movies[k].early = movies[k].late = movies[k].very_late = 0, movies[k].longest = 0;
}
static void movie_picture(u64 queue) {
    const u64 now = armGetSystemTick(), freq = armGetSystemTickFreq();
    u32 spins = 0;
    while (__atomic_exchange_n(&movies_lock, 1, __ATOMIC_ACQUIRE)) nx2_spin_backoff(&spins);
    u32 at = 0;
    for (u32 k = 0; k < MOVIES; k++) {
        if (movies[k].queue == queue) {
            at = k;
            break;
        }
        if (movies[k].last < movies[at].last) at = k;
    }
    for (u32 k = 0; k < MOVIES; k++)  // (one that ended, or waits)
        if (movies[k].n >= 16 && now - movies[k].last > freq) movie_said(k);
    if (movies[at].queue != queue) {
        memset(&movies[at], 0, sizeof movies[at]);
        movies[at].queue = queue;
    }
    const u64 gap = now - movies[at].last;
    if (movies[at].last && gap < freq) {
        const u64 us = armTicksToNs(gap) / 1000;
        movies[at].n++;
        if (us < 12000) movies[at].early++;
        else if (us > 29000) movies[at].very_late++;
        else if (us > 21000) movies[at].late++;
        if (gap > movies[at].longest) movies[at].longest = gap;
    }
    movies[at].last = now;
    if (movies[at].n >= 256) movie_said(at);
    __atomic_store_n(&movies_lock, 0, __ATOMIC_RELEASE);
}

static u64 called(u32 k, u64 a, u64 b, u64 c, u64 d, u64 back, u64 frame) {
    const u32 n = __atomic_add_fetch(&watched[k].calls, 1, __ATOMIC_RELAXED);
    mark(k, n, 0, a, b, 0);
    // (how fast the game runs, in the log: the pictures it showed over each stretch of 256, a few hundred lines at most. A game
    // that is slow where another part of it is not says so here, with what else the log has of that moment.)
    // (and the longest wait between two pictures of the stretch: a game that stops for a moment now and then shows it here,
    // where the stretch's sum hides it)
    static u64 shown_last, shown_longest;
    if (watched[k].shows) {
        __atomic_add_fetch(&nx2_shown, 1, __ATOMIC_RELAXED);
        const u64 now = armGetSystemTick();
        if (shown_last && now - shown_last > shown_longest) shown_longest = now - shown_last;
        if (shown_last) late_said(now - shown_last, n);
        shown_last = now;
#ifdef NX2_LOADER
        nx2_bwmem_picture();
#endif
    }
    if (watched[k].shows && !(n & 255)) {
        static u64 since;
        static u32 lines;
        const u64 now = armGetSystemTick();
        // (past the first few hundred, the stretches with a picture that came late alone)
        if (since && (lines++ < 400 || (lines < 4000 && armTicksToNs(shown_longest) > 12000000))) {
            const u64 ms = armTicksToNs(now - since) / 1000000;
            // (and how much of the memory for graphics in the program's name is in use, of what the started-over title has: a
            // game that ends as it loads a new place with this at its top ended for lack of it)
            u64 most = 0, held = 0;
            svcGetInfo(&most, 31, CUR_PROCESS_HANDLE, 0), svcGetInfo(&held, 32, CUR_PROCESS_HANDLE, 0);
            nx2_log_async("[nvn] 256 pictures shown in %u ms: %u a second, the longest wait between two %u ms; memory for graphics: %u of %u MB in use\n", ms, ms ? 256000 / ms : 0,
                    armTicksToNs(shown_longest) / 1000000, held >> 20, most >> 20);
        }
        shown_longest = 0;
        since = now;
    }
    const bool sampled = n <= 6 || (n & (n - 1)) == 0;
    const bool pool = !strcmp(watched[k].name, "nvnMemoryPoolInitialize");
    if (sampled)
        nx2_log_async("[nvn] %s, call %u (%x, %x, %x, %x)%s\n", watched[k].name, (u64)n, a, b, c, d, watched[k].held ? ": not done (<folder>/nogpu)" : "");
    if (pool && nx2_ipclog) {
        const u64 *w = (const u64 *)b;
        nx2_log_async("[nvn] pool %u: builder %x %x %x %x %x %x\n", (u64)n, w[0], w[1], w[2], w[3], w[4], w[5]);
    }
    if (watched[k].held) return 0;
    // (<folder>/nvnlock: one watched call at a time, whichever thread makes it. A try: the game ended with two of them under way.)
    static u64 owner;
    static u32 depth;
    u64 me;
    __asm__("mrs %0, tpidrro_el0" : "=r"(me));
    if (nx2_nvnlock && __atomic_load_n(&owner, __ATOMIC_ACQUIRE) != me) {
        u64 none = 0;
        u32 spins = 0;
        while (!__atomic_compare_exchange_n(&owner, &none, me, 0, __ATOMIC_ACQUIRE, __ATOMIC_RELAXED)) {
            none = 0;
            nx2_spin_backoff(&spins);
        }
    }
    if (nx2_nvnlock) depth++;
#ifdef NX2_LOADER
    if (!nogpu && watched[k].hud_present)
        nx2_hud_present((void *)a, (void *)b, (u32)c, shown_last);
    if (watched[k].hud_close) nx2_hud_close((void *)a);
#endif
    const u64 began = armGetSystemTick();
    const u64 r = watched[k].real(a, b, c, d);
    late_took(k, armGetSystemTick() - began);
    if (!strcmp(watched[k].name, "nvnQueueFinish")) movie_picture(a);
#ifdef NX2_LOADER
    if (!nogpu && (r & 255) && watched[k].hud_open)
        nx2_hud_window(real_get, device_seen, (void *)a, (void *)b);
#endif
    if (nx2_nvnlock && !--depth) __atomic_store_n(&owner, 0, __ATOMIC_RELEASE);
    mark(k, n, 1, a, b, r);
    if (n <= 6 || (pool && sampled)) nx2_log_async("[nvn] %s, call %u: back (%x)\n", watched[k].name, (u64)n, r);
    if ((r & 0xFF) && !strcmp(watched[k].name, "nvnTextureInitialize")) texture_seen(a, b, back, frame);
    // (the functions that make something answer whether they could: one that couldn't is always said, with what it was asked)
    if (!(r & 0xFF) && strstr(watched[k].name, "Initialize"))
        nx2_log("[nvn] %s, call %u, COULD NOT: (%x, %x, %x, %x) gave %x\n", watched[k].name, (u64)n, a, b, c, d, r);
    return r;
}
#define ENTRY(k) \
    static u64 entry##k(u64 a, u64 b, u64 c, u64 d) { \
        return called(k, a, b, c, d, (u64)__builtin_return_address(0), *(const u64 *)__builtin_frame_address(0)); \
    }
ENTRY(0) ENTRY(1) ENTRY(2) ENTRY(3) ENTRY(4) ENTRY(5) ENTRY(6) ENTRY(7) ENTRY(8) ENTRY(9) ENTRY(10) ENTRY(11)
ENTRY(12) ENTRY(13) ENTRY(14) ENTRY(15) ENTRY(16) ENTRY(17) ENTRY(18) ENTRY(19) ENTRY(20) ENTRY(21) ENTRY(22) ENTRY(23)
static const Fn4 entries[WATCHED] = {entry0,  entry1,  entry2,  entry3,  entry4,  entry5,  entry6,  entry7,  entry8,  entry9,  entry10, entry11,
                                     entry12, entry13, entry14, entry15, entry16, entry17, entry18, entry19, entry20, entry21, entry22, entry23};

// (lazy memory, lazy.c: a pool's memory is the graphics processor's too, and the driver hands it to the kernel whole, where a page
// not mapped yet is an error and not a fault. Mapped as the pool is given it, before the driver sees it.)
typedef void (*SetStorage)(void *builder, void *memory, u64 size);
static SetStorage real_set_storage;
static int lazy_only;  // (<folder>/nvnnative with lazy memory: nothing watched but that)
static void set_storage_lazy(void *builder, void *memory, u64 size) {
    nx2_lazy_commit((u64)memory, size);
    real_set_storage(builder, memory, size);
}

static void *get_watched(void *device, const char *name) {
    void *p = real_get(device, name);
    if (device) device_seen = device;
    if (p && !strcmp(name, "nvnMemoryPoolBuilderSetStorage") && __atomic_load_n(&nx2_lazy.on, __ATOMIC_ACQUIRE)) {
        real_set_storage = (SetStorage)p;
        nx2_log_async("[nvn] the game asks for %s: its pools' memory is mapped first (lazy memory)\n", name);
        return (void *)set_storage_lazy;
    }
    if (lazy_only) return p;
    // the queue's and the window's functions that take a few whole numbers or pointers, and nothing by value in a vector register
    const int queue = !strncmp(name, "nvnQueue", 8), window = !strncmp(name, "nvnWindow", 9);
    // (and what is made of the game's own memory and data: a pool of memory, a texture, a buffer, a program of shaders)
    const int made = !strcmp(name, "nvnMemoryPoolInitialize") || !strcmp(name, "nvnTextureInitialize") || !strcmp(name, "nvnBufferInitialize") ||
                     !strcmp(name, "nvnProgramInitialize") || !strcmp(name, "nvnProgramSetShaders") || !strcmp(name, "nvnSamplerInitialize") ||
                     !strcmp(name, "nvnCommandBufferInitialize") || !strcmp(name, "nvnTextureFinalize") || !strcmp(name, "nvnMemoryPoolFinalize");
    if (!p || !(queue || window || made)) return p;
    const int work = !strcmp(name, "nvnQueueSubmitCommands") || !strcmp(name, "nvnQueuePresentTexture") || !strcmp(name, "nvnQueuePresentTextureSync") ||
                     !strcmp(name, "nvnQueueFlush") || !strcmp(name, "nvnQueueFinish") || !strcmp(name, "nvnQueueFenceSync") ||
                     !strcmp(name, "nvnQueueInitialize") || !strcmp(name, "nvnWindowInitialize") || !strcmp(name, "nvnWindowAcquireTexture") || !strcmp(name, "nvnWindowFinalize") || made;
    static u32 said;
    if (!work) {
        if (said++ < 80) nx2_log_async("[nvn] the game asks for %s\n", name);
        return p;
    }
    for (u32 k = 0; k < watched_count; k++)
        if (!strcmp(watched[k].name, name)) return (void *)entries[k];
    if (watched_count >= WATCHED) return p;
    const u32 k = watched_count++;
    strncpy(watched[k].name, name, sizeof watched[k].name - 1);
    watched[k].real = (Fn4)p;
    watched[k].held = ((nogpu & 1) && !strcmp(name, "nvnQueueSubmitCommands")) || ((nogpu & 2) && !strncmp(name, "nvnQueuePresentTexture", 22));
    watched[k].hud_open = !strcmp(name, "nvnWindowInitialize");
    watched[k].hud_close = !strcmp(name, "nvnWindowFinalize");
    watched[k].hud_present = !strcmp(name, "nvnQueuePresentTexture");
    watched[k].shows = !strncmp(name, "nvnQueuePresentTexture", 22);
    nx2_log_async("[nvn] the game asks for %s: watched%s\n", name, watched[k].held ? ", and not done (<folder>/nogpu)" : "");
    return (void *)entries[k];
}

// (recorder.c: the names of the watched calls, by their number in its records)
const char *nx2_nvn_watched_name(u32 k) { return k < watched_count ? watched[k].name : NULL; }

static void *loader_watched(const char *name) {
    static Loader real;
    if (!real) real = (Loader)nx2_symbol("nvnBootstrapLoader");
    void *p = real ? real(name) : NULL;
    nx2_log_async("[nvn] the game's own driver is asked for %s: %p\n", name, (u64)p);
    if (p && !strcmp(name, "nvnDeviceGetProcAddress")) {
        real_get = (GetProc)p;
        return (void *)get_watched;
    }
    return p;
}

// (gl2.c asks, for a game whose graphics are its own SDK's)
void *nx2_nvn_watch(const char *name) {
    if (strcmp(name, "nvnBootstrapLoader")) return NULL;
    nogpu = 0;
    FILE *f = fopen(NX2_F("nogpu"), "rb");
    // (the file says which: "submit", "present", or anything else for both)
    if (f) {
        char what[16] = {0};
        fread(what, 1, sizeof what - 1, f);
        fclose(f);
        nogpu = !strncmp(what, "submit", 6) ? 1 : !strncmp(what, "present", 7) ? 2 : 3;
    }
    // (<folder>/nvnnative: the game's driver as its SDK has it, with nothing of this in between. The watching stays the rule: the
    // log's pictures a second, its longest wait between two and the memory for graphics in use come from it, and so does what
    // a report of a game that ended says of its last call. For a game that the watching itself is in the way of; pull request
    // 17, by ptichalouf, after nx2-relink's pull request 27 by cosminneamtiu, which made the native way the rule.)
    if (!nogpu && !nx2_nvnlock) {
        f = fopen(NX2_F("nvnnative"), "rb");
        if (f) {
            static int said;
            fclose(f);
            if (!said++) nx2_log_async("[nvn] <folder>/nvnnative: the game's driver is not watched, and the log has no line of how fast the game runs\n");
            if (!nx2_lazy_want) return NULL;
            lazy_only = 1;  // (but for its pools' memory, which lazy memory maps first)
            return (void *)loader_watched;
        }
    }
    return (void *)loader_watched;
}
#endif
