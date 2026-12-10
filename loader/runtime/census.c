// Where the process's memory is, by the kernel's own map of it: said in the log at the program's start, as the game is started,
// and when the game runs short. Most of what is in use before the game has any (some 730 MB under a Switch title; logs,
// 2026-12-07) is not the loader's heap: this says what kind of memory it is, so that what can be had of it is known.
// Only the kernel is asked (no C library): it may be said on a game's thread.
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>
#include <switch.h>

#include "nx2.h"
void nx2_log_settle(void);  // log.c

static const char *const kinds[0x1B] = {
    "unmapped", "io", "normal (MapPhysicalMemory)", "code (the process's own)", "code, writable (the process's own)", "heap",
    "shared memory", "aliased (MapMemory)", "module code (MapProcessCodeMemory)", "module code, writable", "ipc buffer",
    "stack (MapMemory)", "thread-local", "transfer memory (isolated)", "transfer memory", "process memory", "reserved",
    "ipc buffer 1", "ipc buffer 3", "kernel stack", "code read-only (ControlCodeMemory)", "code writable (ControlCodeMemory)",
    "coverage", "insecure", "?", "?", "shadow stack",
};

// A module made with the SDK has its name, or the path it was built at, at the start of its read-only data: {0, length, name}.
// (Said for the process's own code, to tell a title's program from what the system or kaiHEN put there.)
static const char *module_name(u64 at, u64 size, char *to, u32 room) {
    const u32 *w = (const u32 *)at;
    if (size < 0x10 || w[0] != 0 || !w[1] || w[1] >= 0x200 || w[1] + 8 > size) return NULL;
    const char *name = (const char *)(at + 8), *base = name;
    for (u32 k = 0; k < w[1] && name[k]; k++) {
        if (name[k] < 0x20 || name[k] > 0x7E) return NULL;
        if (name[k] == '/' || name[k] == '\\') base = name + k + 1;
    }
    u32 n = 0;
    for (; n + 1 < room && base + n < name + w[1] && base[n]; n++) to[n] = base[n];
    to[n] = 0;
    return n ? to : NULL;
}

static u64 info(u32 id, Handle h) {
    u64 v = 0;
    return R_SUCCEEDED(svcGetInfo(&v, id, h, 0)) ? v : 0;
}

void nx2_mem_census(const char *when) {
    static u32 busy;
    if (__atomic_exchange_n(&busy, 1, __ATOMIC_ACQUIRE)) return;  // (one at a time: the counts are static, to keep stacks small)
    static u64 by[0x20], count[0x20], big_at[24], big_size[24];
    static u32 big_type[24], big_perm[24];
    static char big_name[24][48];
    u64 other = 0, lent = 0, device = 0, regions = 0;
    u32 nbig = 0;
    for (u32 k = 0; k < 0x20; k++) by[k] = count[k] = 0;
    for (u64 at = 0; regions < 200000; regions++) {
        MemoryInfo mi;
        u32 pi;
        if (R_FAILED(svcQueryMemory(&mi, &pi, at))) break;
        const u32 t = mi.type & 0xFF;
        if (t < 0x20) by[t] += mi.size, count[t]++;
        else other += mi.size;
        if (t == MemType_Heap || t == MemType_Normal) {
            if (mi.attr & MemAttr_IsBorrowed) lent += mi.size;
            if (mi.attr & MemAttr_IsDeviceMapped) device += mi.size;
        }
        // (the large pieces of code and the like: a title's own module with a large bss is one)
        const int listed = t == MemType_CodeStatic || t == MemType_CodeMutable || t == MemType_ModuleCodeStatic || t == MemType_ModuleCodeMutable ||
                           t == MemType_MappedMemory || t == MemType_Io || t == MemType_Insecure || t == MemType_CodeReadOnly || t == MemType_CodeWritable;
        const int own_code = t == MemType_CodeStatic || t == MemType_CodeMutable;
        if (listed && (mi.size >= (4ull << 20) || own_code) && nbig < 24) {
            big_at[nbig] = mi.addr, big_size[nbig] = mi.size, big_type[nbig] = t, big_perm[nbig] = mi.perm, big_name[nbig][0] = 0;
            if (own_code && (mi.perm & 7) == Perm_R && !module_name(mi.addr, mi.size, big_name[nbig], sizeof big_name[nbig])) big_name[nbig][0] = 0;
            nbig++;
        }
        const u64 next = mi.addr + mi.size;
        if (next <= at) break;
        at = next;
    }
    const u64 total = info(InfoType_TotalMemorySize, CUR_PROCESS_HANDLE), used = info(InfoType_UsedMemorySize, CUR_PROCESS_HANDLE);
    const u64 sr = info(InfoType_SystemResourceSizeTotal, CUR_PROCESS_HANDLE), sr_used = info(InfoType_SystemResourceSizeUsed, CUR_PROCESS_HANDLE);
    // (what the kernel counts for the process: its heap and what it mapped as it ran, its code as it was made, its main thread's
    // stack, its system resource; what is in the map of those is added here, and the rest is what the map doesn't show)
    const u64 seen = by[MemType_Normal] + by[MemType_Heap] + by[MemType_CodeStatic] + by[MemType_CodeMutable] + by[MemType_ThreadLocal] + sr;
    nx2_log("[mem] %s: the process has %u MB, %u MB in use, %u MB free; system resource %u KB (%u in use); remote memory %u MB (%u in use)\n", when,
            total >> 20, used >> 20, (total > used ? total - used : 0) >> 20, sr >> 10, sr_used >> 10, info(31, CUR_PROCESS_HANDLE) >> 20,
            info(32, CUR_PROCESS_HANDLE) >> 20);
    for (u32 t = 1; t < 0x20; t++)
        if (count[t] && t != MemType_Reserved && (by[t] >= (1ull << 20) || t == MemType_CodeStatic || t == MemType_CodeMutable))
            nx2_log("[mem]   %s: %u MB in %u pieces\n", t < 0x1B ? kinds[t] : "?", by[t] >> 20, count[t]);
    if (other) nx2_log("[mem]   of kinds past 0x1f: %u MB\n", other >> 20);
    nx2_log("[mem]   of the heap and mapped memory: %u MB lent to other mappings (code, aliases, transfer memory), %u MB mapped for the GPU\n", lent >> 20,
            device >> 20);
    nx2_log("[mem]   in use that the map shows (heap, mapped, the process's code, thread-local, system resource): %u MB; in use and not shown: %u MB\n",
            seen >> 20, (used > seen ? used - seen : 0) >> 20);
    for (u32 k = 0; k < nbig; k++)
        nx2_log("[mem]   %s at %x: %u KB, access %c%c%c%s%s\n", big_type[k] < 0x1B ? kinds[big_type[k]] : "?", big_at[k], big_size[k] >> 10,
                (u64)(big_perm[k] & Perm_R ? 'r' : '-'), (u64)(big_perm[k] & Perm_W ? 'w' : '-'), (u64)(big_perm[k] & Perm_X ? 'x' : '-'),
                big_name[k][0] ? ", the module " : "", big_name[k]);
    __atomic_store_n(&busy, 0, __ATOMIC_RELEASE);
}

// The game's large mappings (8 MB and more), with who asked: the game's own callers, past the SDK's allocator. Kept as they are
// made and said with the rest when the game runs short, by caller: how much each took and how much of that was ever written to.
// Why: a game with no table of heaps (HeapDef) sizes its heaps in its own code, and 4312 MB of the 6324 MB one such game had taken
// when it was refused more were pages never written to (log, 2026-12-08): which of its callers took them says what can be made
// smaller. A frame is read only where the kernel says there is readable memory (a register that is no frame pointer would end the
// program at the fault).
enum { BIG_MAX = 1024, BIG_FRAMES = 12 };
static struct {
    u64 at, size, from[BIG_FRAMES];
} bigs[BIG_MAX];
static u32 big_count, big_missed;

static int readable_at(u64 at, u64 size) {
    MemoryInfo mi;
    u32 pi;
    return at > 0x10000 && R_SUCCEEDED(svcQueryMemory(&mi, &pi, at)) && mi.type && (mi.perm & Perm_R) && !(mi.attr & MemAttr_IsUncached) &&
           mi.addr + mi.size >= at + size;
}

// The game's own callers of a call of its, from its return address and its frame pointer: at most `most`, the SDK's own left out
// (its allocator's are the same for every call) and what is in no module (the stub a system call goes through).
u32 nx2_mem_callers(u64 back, u64 frame, u64 *out, u32 most) {
    const u64 mask = (1ull << 39) - 1;  // (a Switch 2 game signs its return addresses)
    u32 n = 0;
    u64 last = back & mask;
    for (int depth = 0; depth < 64 && n < most; depth++) {
        const char *module = "?";
        u64 off = last;
        if (last && nx2_where(last, &module, &off) && strcmp(module, "sdk")) out[n++] = last;
        if ((frame & 7) || !readable_at(frame, 16)) break;
        const u64 *fp = (const u64 *)frame;
        last = fp[1] & mask;
        if (fp[0] <= frame || fp[0] - frame > 0x400000) {
            frame = 0;
            continue;  // (this frame's caller is still said)
        }
        frame = fp[0];
    }
    if (!n && most) out[n++] = back & mask;
    for (u32 k = n; k < most; k++) out[k] = 0;
    return n;
}

void nx2_mem_big_mapped(u64 at, u64 size, u64 back, u64 frame) {
    if (size < (8ull << 20)) return;
    const u32 k = __atomic_fetch_add(&big_count, 1, __ATOMIC_RELAXED);
    if (k >= BIG_MAX) {
        __atomic_fetch_add(&big_missed, 1, __ATOMIC_RELAXED);
        return;
    }
    nx2_mem_callers(back, frame, bigs[k].from, BIG_FRAMES);
    bigs[k].size = size;
    __atomic_store_n(&bigs[k].at, at, __ATOMIC_RELEASE);
}

// (of a stretch: how much is still heap, how much of that has a page that isn't zeros, how much can't be read)
static void touched_of(u64 from, u64 to, u64 *mapped, u64 *written, u64 *unread) {
    for (u64 p = from; p < to;) {
        u64 end = (p & ~0xFFFFFull) + 0x100000;
        if (end > to) end = to;
        MemoryInfo now;
        u32 pi;
        if (R_FAILED(svcQueryMemory(&now, &pi, p))) return;
        if (now.addr + now.size < end) end = now.addr + now.size;
        if (end <= p) return;
        if ((now.type & 0xFF) == MemType_Heap) {
            const int readable = (now.perm & Perm_R) && !(now.attr & MemAttr_IsUncached);
            for (u64 q = p; q < end; q += 0x1000) {
                *mapped += 0x1000;
                if (!readable) {
                    *unread += 0x1000;
                    continue;
                }
                const volatile u64 *v = (const volatile u64 *)q;
                u32 k = 0;
                while (k < 512 && !v[k]) k++;
                if (k < 512) *written += 0x1000;
            }
        }
        p = end;
    }
}

static char *put_text(char *p, char *end, const char *s) {
    while (*s && p < end) *p++ = *s++;
    return p;
}
static char *put_hex(char *p, char *end, u64 v) {
    char d[16];
    int n = 0;
    do d[n++] = "0123456789abcdef"[v & 15], v >>= 4;
    while (v);
    while (n && p < end) *p++ = d[--n];
    return p;
}

void nx2_mem_callers_text(const u64 *from, u32 n, char *line, u32 room) {
    char *p = line, *const end = line + room - 1;
    for (u32 f = 0; f < n && from[f]; f++) {
        const char *module = "?";
        u64 off = from[f];
        nx2_where(off, &module, &off);
        p = put_text(p, end, f ? " < " : ""), p = put_text(p, end, module), p = put_text(p, end, "+"), p = put_hex(p, end, off);
    }
    *p = 0;
}

static void bigs_said(void) {
    static u8 done[BIG_MAX];
    u32 count = __atomic_load_n(&big_count, __ATOMIC_RELAXED);
    if (count > BIG_MAX) count = BIG_MAX;
    nx2_log("[touch] the game's mappings of 8 MB and more, by who asked (%u of them; %u more than are kept):\n", (u64)count,
            (u64)__atomic_load_n(&big_missed, __ATOMIC_RELAXED));
    for (u32 k = 0; k < count; k++) {
        if (done[k] || !__atomic_load_n(&bigs[k].at, __ATOMIC_ACQUIRE)) continue;
        u64 asked = 0, mapped = 0, written = 0, unread = 0, largest = 0;
        u64 sizes[6] = {0};  // (the sizes asked, the first six that differ, and how many of each)
        u32 maps = 0, of_size[6] = {0};
        for (u32 j = k; j < count; j++) {
            if (done[j] || !bigs[j].at || memcmp(bigs[j].from, bigs[k].from, sizeof bigs[k].from)) continue;
            done[j] = 1, maps++, asked += bigs[j].size;
            if (bigs[j].size > largest) largest = bigs[j].size;
            for (u32 z = 0; z < 6; z++)
                if (!sizes[z] || sizes[z] == bigs[j].size) {
                    sizes[z] = bigs[j].size, of_size[z]++;
                    break;
                }
            touched_of(bigs[j].at, bigs[j].at + bigs[j].size, &mapped, &written, &unread);
        }
        char line[360];
        nx2_mem_callers_text(bigs[k].from, BIG_FRAMES, line, sizeof line);
        nx2_log("[touch]   %u MB asked in %u (the largest %u MB), %u MB still there, %u MB of them written to, %u MB not readable: %s\n",
                asked >> 20, (u64)maps, largest >> 20, mapped >> 20, written >> 20, unread >> 20, line);
        if (maps > 1)
            nx2_log("[touch]     their sizes, KB (and how many): %u (%u), %u (%u), %u (%u), %u (%u), %u (%u), %u (%u)\n", sizes[0] >> 10, (u64)of_size[0], sizes[1] >> 10,
                    (u64)of_size[1], sizes[2] >> 10, (u64)of_size[2], sizes[3] >> 10, (u64)of_size[3], sizes[4] >> 10, (u64)of_size[4], sizes[5] >> 10, (u64)of_size[5]);
    }
}

// How much of the memory the game has was ever written to, by window of 256 MB of the address space: a page of nothing but zeros is
// taken as one never written (the kernel gives memory zeroed). Said once, when the game runs short.
// Why: a page can't be had back once given, and memory can't be given as a page is first touched (the kernel ends the program at
// the fault; lazy.c's self-test, 2026-12-07). What a game takes and never writes to is what its table of heaps (HeapDef) can give
// back, and this says where that is: the game's heap is one stretch from where the heap region begins, after the host's part.
// Read on the thread that was refused: a page unmapped by another of the game's threads meanwhile would end the program, so each
// MB is asked of the kernel again just before it is read, and the log is on the card first.
// (a window's line: its figures, and a letter for each 4 MB of it: ' ' not mapped, '.' all zeros, '0' to '9' the tenths of its pages
// written to, '#' all of them, '?' most of it can't be read)
static void window_said(u64 win, u64 mapped, u64 written, u64 unread, const u32 *c_mapped, const u32 *c_written, const u32 *c_unread) {
    char map[65];
    for (u32 k = 0; k < 64; k++)
        map[k] = !c_mapped[k] ? ' ' : c_unread[k] * 2 > c_mapped[k] ? '?' : !c_written[k] ? '.' : c_written[k] >= c_mapped[k] - c_unread[k] ? '#' :
                 (char)('0' + (u64)c_written[k] * 10 / (c_mapped[k] - c_unread[k]));
    map[64] = 0;
    nx2_log("[touch]   %p: %u MB mapped, %u written to, %u not readable |%s|\n", win, mapped >> 20, written >> 20, unread >> 20, map);
}

void nx2_mem_touched(const char *when) {
    static u32 once;
    if (__atomic_exchange_n(&once, 1, __ATOMIC_ACQUIRE)) return;
    nx2_log_settle();  // (a game's thread: the writer thread puts the log on the card)
    const u64 window = 256ull << 20, start = armGetSystemTick();
    u64 win = ~0ull, w_mapped = 0, w_written = 0, w_unread = 0, mapped = 0, written = 0, unread = 0, regions = 0;
    static u32 c_mapped[64], c_written[64], c_unread[64];  // (pages, by 4 MB of the window)
    nx2_log("[touch] by 256 MB of the address space, a letter for each 4 MB: ' ' not mapped, '.' never written to, 0-9 tenths written to, '#' all, '?' not readable\n");
    for (u64 at = 0; regions < 400000; regions++) {
        MemoryInfo mi;
        u32 pi;
        if (R_FAILED(svcQueryMemory(&mi, &pi, at))) break;
        const u64 next = mi.addr + mi.size;
        if ((mi.type & 0xFF) == MemType_Heap) {
            for (u64 p = mi.addr; p < next;) {
                const u64 w = p & ~(window - 1);
                if (w != win) {
                    if (w_mapped) window_said(win, w_mapped, w_written, w_unread, c_mapped, c_written, c_unread);
                    win = w, w_mapped = w_written = w_unread = 0;
                    memset(c_mapped, 0, sizeof c_mapped), memset(c_written, 0, sizeof c_written), memset(c_unread, 0, sizeof c_unread);
                }
                u64 end = (p & ~0xFFFFFull) + 0x100000;
                if (end > next) end = next;
                if (end > w + window) end = w + window;
                MemoryInfo now;
                const int readable = R_SUCCEEDED(svcQueryMemory(&now, &pi, p)) && (now.type & 0xFF) == MemType_Heap && (now.perm & Perm_R) &&
                                     !(now.attr & MemAttr_IsUncached) && now.addr <= p && now.addr + now.size >= end;
                const u32 cell = (u32)((p - w) >> 22);  // (a MB is within one cell)
                for (u64 q = p; q < end; q += 0x1000) {
                    w_mapped += 0x1000, mapped += 0x1000, c_mapped[cell]++;
                    if (!readable) {
                        w_unread += 0x1000, unread += 0x1000, c_unread[cell]++;
                        continue;
                    }
                    const volatile u64 *v = (const volatile u64 *)q;
                    u32 k = 0;
                    while (k < 512 && !v[k]) k++;
                    if (k < 512) w_written += 0x1000, written += 0x1000, c_written[cell]++;
                }
                p = end;
            }
        }
        if (next <= at) break;
        at = next;
    }
    if (w_mapped) window_said(win, w_mapped, w_written, w_unread, c_mapped, c_written, c_unread);
    nx2_log("[touch] %s: of %u MB of heap and mapped memory, %u MB were ever written to and %u MB are zeros (never touched, as it seems); %u MB "
            "couldn't be read (lent, or not cached); the heap region begins at %p; %u ms\n", when, mapped >> 20, written >> 20,
            (mapped - written - unread) >> 20, unread >> 20, info(InfoType_HeapRegionAddress, CUR_PROCESS_HANDLE),
            (armGetSystemTick() - start) / 19200);
    bigs_said();
    nx2_nvn_textures_said();
    nx2_heaps_said(when);
}

// The code in the process that has no name of a module's (not the title's own program, nor the loader): what it is can be read
// from its read-only data, its symbols' names above all. Written once to the card, sdmc:/nx2-flow/host-code/: each such piece's
// read-only part whole, and the first of its code. On the main thread, at the program's start (the C library is used).
// (Under a Switch title some 220 MB of such code, and 294 MB kept beside it, are in the process: logs, 2026-12-08.)
void nx2_host_code_dump(void) {
    struct stat st;
    if (stat("sdmc:/nx2-flow/host-code", &st) == 0) return;
    if (mkdir("sdmc:/nx2-flow/host-code", 0777)) return;
    u32 files = 0, piece = 0;
    u64 bytes = 0;
    for (u64 at = 0, regions = 0; regions < 200000; regions++) {
        MemoryInfo mi;
        u32 pi;
        if (R_FAILED(svcQueryMemory(&mi, &pi, at))) break;
        const u32 t = mi.type & 0xFF;
        if (t == MemType_CodeStatic || t == MemType_CodeMutable) {
            const u32 perm = mi.perm & 7;
            char name[48];
            // (its read-only part whole, 64 MB at most; of its code and of its data the first 256 KB)
            u64 take = perm == Perm_R ? mi.size : perm == Perm_Rx || perm == Perm_Rw ? (mi.size < (256u << 10) ? mi.size : 256u << 10) : 0;
            if (take > (64ull << 20)) take = 64ull << 20;
            if (perm == Perm_R && t == MemType_CodeStatic && module_name(mi.addr, mi.size, name, sizeof name)) take = take < 4096 ? take : 4096;
            if (take) {
                char path[96];
                snprintf(path, sizeof path, "sdmc:/nx2-flow/host-code/%02u-%s-%uk.bin", (unsigned)piece, perm == Perm_R ? "r" : perm == Perm_Rx ? "x" : "w",
                         (unsigned)(mi.size >> 10));
                FILE *f = fopen(path, "wb");
                if (f) {
                    if (fwrite((const void *)mi.addr, 1, take, f) == take) files++, bytes += take;
                    fclose(f);
                }
            }
            nx2_log("[mem] host code, piece %u: at %x, %u KB, access %x, kind %x: %u KB written\n", (u64)piece, mi.addr, mi.size >> 10, (u64)perm, (u64)t, take >> 10);
            piece++;
        }
        const u64 next = mi.addr + mi.size;
        if (next <= at) break;
        at = next;
    }
    nx2_log("[mem] the process's own code, for what it is: %u files, %u KB, in sdmc:/nx2-flow/host-code\n", (u64)files, bytes >> 10);
}
