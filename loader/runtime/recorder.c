// The recorder (<folder>/recorder): where each of the game's threads is, a hundred times a second, and the game's graphics calls as
// they begin and end, kept on the card in <folder>/recorder.dat as the game runs. A Switch 2 ends a program at a fault with no word
// to it (the retail kernel hands no fault to the program: findings.md), and the log says only what was known some moments before;
// this keeps the last minute or so of where every busy thread was, written every 50 ms, so what is in the file when the game ends
// is where it was at most that long before. Bananza ends at the same place each time on the console and not on the PC
// (2026-12-11): this is for that.
//
// How. A thread of the port's, on core 3 (the game's threads are on 0 to 2, the heap reader on 4), every 10 ms: asks the kernel how
// long each of the game's threads has run (GetInfo ThreadTickCount, which stops nothing); a thread that ran since the last look, or
// was outside a wait at it, is stopped for an instant, its registers and three callers read and it is let go (as the loader's watch
// does the main thread's); every thread so every 200 ms. A kernel that tells nothing of the others' running (the PC's emulator):
// every thread every 50 ms. The calls of the
// game's graphics driver that nvnwatch.c keeps in its ring (each one's beginning and end) are copied in too. The file is 8 MB, made
// so at the start and written over in turn: records of 48 bytes after a page of what is needed to read them (tools/recorder.py).
#ifdef __SWITCH2__
#include <stdio.h>
#include <string.h>

#include <switch.h>

#include "nx2.h"
void nx2_log(const char *fmt, ...);
extern u32 nx2_main_handle;

enum {
    HEAD = 0x1000,
    REC = 64,
    FILE_BYTES = 8 << 20,
    RECS = (FILE_BYTES - HEAD) / REC,
    BATCH = 4096,           // records kept between two writes
    EVERY_US = 10000,       // a look
    WRITE_EVERY = 5,        // looks between two writes
    MODULES = 32,
    MARKS_PER_LOOK = 16,  // the newest graphics calls kept of each look's (a game loading makes thousands a second)
    WATCHED = 24,  // (nvnwatch.c's)
};
const char *nx2_nvn_watched_name(u32 k);  // (nvnwatch.c)
typedef struct {
    u32 ms;
    u16 kind, slot;  // kind 1; slot 0: the main thread, k + 1: the game's thread k + 1 (svc.c's count)
    u32 ran_us;      // how long it ran since the last look (0: the kernel doesn't say)
    u16 svc, pad;    // the system call it is in (0xFFFF: none)
    // where it is; lr is the game's own where it is in a system call (the loader's entry keeps it on the stack); then three callers
    // up the game's chain of frames, read from its stack while it is stopped
    u64 pc, lr, sp, from[3];
} Sample;
typedef struct {
    u32 ms;
    u16 kind, what;  // kind 2; what, call, phase, thread, a, b, r: nvnwatch.c's mark
    u32 call;
    u16 phase, pad;
    u64 thread, a, b, r, pad2[2];
} Mark;
_Static_assert(sizeof(Sample) == REC && sizeof(Mark) == REC, "a record is 64 bytes");
extern char nx2_svc_stubs[];  // (svc_entry.s: the real calls, 8 bytes each; the entry before them keeps the game's x29 and x30 at
                              // sp + 144 and 152, and its frame is all that is on the stack below the game's while one is made)
typedef struct {
    char magic[8];  // "NX2REC1\0"
    u32 head, rec, recs, every_us;
    u64 freq, start_tick;
    u32 nmodules, ticks_ok;
    struct {
        char name[32];
        u64 code, code_end, data, data_end;
    } modules[MODULES];
    char watched[WATCHED][48];  // nvnwatch.c's watched calls, by the number a Mark has in "what" (written again at each write)
} Head;
_Static_assert(sizeof(Head) <= HEAD, "the head fits its page");

static Thread thread;
static FsFile file;
static u64 start, freq;
static u8 batch[BATCH * REC];
static u32 batch_n, at;  // records waiting; the next record's place in the file
static u64 last_ran[1 + NX2_THREADS];
static u8 was_busy[1 + NX2_THREADS];  // (its last look found it outside a wait)
// (the system calls a thread waits in: one found in any other is looked at again at the next look whatever the kernel says, since a
// thread that runs on and on without being switched out shows no more ticks until it is)
static int waits(u16 svc) { return svc == 0x0B || svc == 0x18 || svc == 0x1A || svc == 0x1C || svc == 0x21 || svc == 0x34; }
static int ticks_ok, any_ran;
static u32 written, writes_failed;

static void put(const void *r) {
    if (batch_n < BATCH) memcpy(batch + (size_t)batch_n++ * REC, r, REC);
}

// The registers of a thread in a stretch of the game's code (<folder>/recorder's text "hot <module> <from> <to>", offsets in hex:
// Bananza's "hot main e8f60 ec890", the job its thread 58 is in when the console ends it, 2026-12-11): when a look finds a thread
// there (where it is, its return address, or its first caller), that thread alone is looked at about every millisecond, all its
// registers each time, until it has been 50 looks outside; each look written to <folder>/regs.dat as it is taken (on the card at
// every third), so the last before an end is at most a few ms before it. 4 MB, written over in turn; the newest has the highest
// seq (tools: nx2-fit/recorder.py --regs).
enum { REGS_HEAD = 0x1000, REGS_REC = 640, REGS_BYTES = 4 << 20, REGS_RECS = (REGS_BYTES - REGS_HEAD) / REGS_REC, HOT_OUT = 50,
       HOT_MOST = 20000, HOT_US = 1000 };
typedef struct {
    u32 ms;
    u16 kind, slot;  // kind 3; slot as a Sample's
    u32 seq, psr;
    u64 tick, ran;   // the system's tick at the look; the thread's running ticks (0: the kernel doesn't say)
    u64 pc, sp;
    u32 fpcr, fpsr;
    u64 x[31];       // x0 to x28, x29 (fp), x30 (lr)
    u64 v[19][2];    // v0 to v7, v16 to v26 (the ones the code at Bananza's main+e8f60 uses), low half first
    // what x0 to x30 and pc point at, as the thread goes on right after the look: 0 not an address (under 64 KB, or above 39 bits
    // once a return address's signature is taken off); 0xFE nothing mapped there; 0xFF not asked; else access (1 read, 2 write,
    // 4 run) + 8 * the mapping's kind (the low 5 bits of MemoryType)
    u8 points[32];
} Regs;
_Static_assert(sizeof(Regs) == REGS_REC, "a register record is 640 bytes");
// What a list walked at main+3cfb28 holds (the recorder's text "... walk <from> <to>": when the followed thread is there, its x20,
// the list's owner, is read while the thread stands still): Bananza's thread 58 was found there 1 ms before each end of the game
// (2026-12-11), walking a list under a lock and following five pointers from each node's object. Each node: itself, its next, its
// object ([node+0x10]), the object's flags (+0x40) and count (+0x30) as one word, its +0x10 and +0x38, then +0x10 -> +0x70 -> +0x40
// and that one's count (+0x10) and array (+0x18), and the array's first entry's +0x10 and +0x18. NOT_READ: no memory there.
#define NOT_READ 0xBAD0BAD0BAD0BAD0ull
enum { WALK_NODES = 6, WALK_MOST = 64, WALK_DUMPS = 4 };
typedef struct {
    u32 ms;
    u16 kind, slot;  // kind 4
    u32 look;        // 0 (the walk's records come right before the register look they go with, in the file's order)
    u16 part, nodes; // its place among the walk's records; nodes in it
    u64 base, first; // x20; [x20+0x10]
    u32 ended, total;  // (in the walk's last record) 1 back at the list's head, 2 a node not readable, 3 WALK_MOST nodes; how many
    u64 n[WALK_NODES][12];
    u64 pad[3];
} Walk;
_Static_assert(sizeof(Walk) == 640, "a walk record is 640 bytes");

typedef struct {
    char magic[8];  // "NX2REG1\0"
    u32 head, rec, recs, hot_us;
    u64 freq, start_tick;
    char module[32];
    u64 hot_from, hot_to;  // where, in the process
    u64 off_from, off_to;  // and in the module
    u32 seq, periods;      // at the last head written
    u64 walk_from, walk_to;  // the walk's stretch in the module (0: none)
} RegsHead;
static FsFile regs_file;
static int hot_on;
static u64 walk_from, walk_to;  // (in the process; 0: no walk asked)
static RegsHead regs_head;
static u32 regs_seq;
static int hot(u64 a) { return a >= regs_head.hot_from && a < regs_head.hot_to; }

static Head head;
static void write_head(void) {
    for (u32 k = 0; k < WATCHED; k++) {
        const char *name = nx2_nvn_watched_name(k);
        if (name && !head.watched[k][0]) snprintf(head.watched[k], sizeof head.watched[k], "%s", name);
    }
    fsFileWrite(&file, 0, &head, sizeof head, FsWriteOption_None);
}

static void write_out(void) {
    write_head();
    for (u32 k = 0; k < batch_n;) {
        u32 n = batch_n - k;
        if (n > RECS - at) n = RECS - at;
        const Result rc = fsFileWrite(&file, HEAD + (s64)at * REC, batch + (size_t)k * REC, (u64)n * REC, FsWriteOption_Flush);
        if (R_FAILED(rc) && writes_failed++ < 3) nx2_log("[recorder] a write to recorder.dat was refused: %x\n", (u64)rc);
        k += n, at = (at + n) % RECS, written += n;
    }
    batch_n = 0;
}

// (the game's own return address and frame of a thread stopped in a system call: the loader's entry keeps them on its stack)
static void game_lr_fp(const ThreadContext *c, u64 hi, u64 *lr, u64 *fp) {
    const u64 stubs = (u64)nx2_svc_stubs;
    *lr = c->lr, *fp = c->fp;
    if (c->pc.x >= stubs && c->pc.x < stubs + 0xC0 * 8 && c->sp + 160 <= hi) *fp = *(const u64 *)(c->sp + 144), *lr = *(const u64 *)(c->sp + 152);
}

static u8 points_at(u64 a) {
    a &= (1ull << 39) - 1;
    if (a < 0x10000) return 0;
    MemoryInfo mi;
    u32 pi;
    if (R_FAILED(svcQueryMemory(&mi, &pi, a))) return 0xFF;
    if ((mi.type & 0xFF) == MemType_Unmapped) return 0xFE;
    return (u8)((mi.perm & 7) | ((mi.type & 0x1F) << 3));
}

static int look_at(int k, u32 look, u32 ms, Sample *out);

// (a read of the game's memory only where the map says there is readable, cached memory: the region asked for is kept)
static u64 read_lo, read_hi;
static u64 read64(u64 a) {
    a &= (1ull << 39) - 1;
    if (a & 7) return NOT_READ;
    if (a < read_lo || a + 8 > read_hi) {
        MemoryInfo mi;
        u32 pi;
        read_lo = read_hi = 0;
        if (R_FAILED(svcQueryMemory(&mi, &pi, a)) || (mi.type & 0xFF) == MemType_Unmapped || !(mi.perm & Perm_R) || (mi.attr & MemAttr_IsUncached))
            return NOT_READ;
        read_lo = mi.addr, read_hi = mi.addr + mi.size;
        if (a + 8 > read_hi) return NOT_READ;
    }
    return *(volatile const u64 *)a;
}
static u64 read32(u64 a) {
    const u64 w = read64(a & ~7ull);
    return w == NOT_READ ? NOT_READ : (a & 4 ? w >> 32 : w & 0xFFFFFFFFu);
}
static u64 deref(u64 a, u64 off) { return a == NOT_READ ? NOT_READ : read64(a + off); }

// (read while the thread stands still, into walks[]; written after it goes on: a write to the card takes some ms)
enum { WALK_RECS = (WALK_MOST + WALK_NODES - 1) / WALK_NODES + 1 };
static Walk walks_read[WALK_RECS];
static u32 walks_n;
static void walk_read(u16 slot, u64 base) {
    walks_n = 0;
    Walk w;
    memset(&w, 0, sizeof w);
    w.kind = 4, w.slot = slot, w.base = base, w.first = read64(base + 0x10);
    const u64 head = base + 8;
    u64 node = w.first;
    u32 total = 0, ended = 0;
    while (!ended) {
        if (node == head) {
            ended = 1;
        } else if (node == NOT_READ || read64(node) == NOT_READ) {
            ended = 2;
        } else if (total >= WALK_MOST) {
            ended = 3;
        } else {
            u64 *v = w.n[w.nodes++];
            const u64 obj = read64(node + 0x10);
            const u64 p10 = deref(obj, 0x10), c1 = deref(p10, 0x70), c2 = deref(c1, 0x40), arr = deref(c2, 0x18);
            const u64 flags = obj == NOT_READ ? NOT_READ : read32(obj + 0x40), count = obj == NOT_READ ? NOT_READ : read32(obj + 0x30);
            v[0] = node, v[1] = read64(node + 8), v[2] = obj;
            v[3] = flags == NOT_READ || count == NOT_READ ? NOT_READ : (flags | count << 32);
            v[4] = p10, v[5] = deref(obj, 0x38), v[6] = c1, v[7] = c2;
            v[8] = c2 == NOT_READ ? NOT_READ : read32(c2 + 0x10), v[9] = arr;
            v[10] = arr == NOT_READ ? NOT_READ : read32(arr + 0x10), v[11] = deref(arr, 0x18);
            total++;
            node = v[1];
        }
        if (w.nodes == WALK_NODES || ended) {
            if (ended) w.ended = ended, w.total = total;
            w.ms = (u32)((armGetSystemTick() - start) * 1000 / freq);
            if (walks_n < WALK_RECS) walks_read[walks_n++] = w;
            w.part++, w.nodes = 0;
            memset(w.n, 0, sizeof w.n);
        }
    }
}
static void walk_write(void) {
    for (u32 k = 0; k < walks_n; k++) {
        const u32 place = ++regs_seq % REGS_RECS;
        fsFileWrite(&regs_file, REGS_HEAD + (s64)place * REGS_REC, &walks_read[k], sizeof walks_read[k], FsWriteOption_None);
    }
    walks_n = 0;
}

static void hot_follow(u32 t, u16 slot) {
    u32 outside = 0, n = 0, failed = 0, missed = 0, walks = 0;  // (failed: in a row; missed: in all)
    while (outside < HOT_OUT && n < HOT_MOST && failed < HOT_OUT) {
        // (every tenth look, the game's other threads that ran, as the recorder's own looks do: which one was where at the end)
        if (n % 10 == 9) {
            Sample other;
            for (int k = -1; k < NX2_THREADS; k++)
                if (k + 1 != slot) look_at(k, n / 10, (u32)((armGetSystemTick() - start) * 1000 / freq), &other);
            write_out();
        }
        if (R_FAILED(svcSetThreadActivity(t, ThreadActivity_Paused))) {
            failed++, missed++;
            svcSleepThread((u64)HOT_US * 1000);
            continue;
        }
        ThreadContext c;
        const Result got = svcGetThreadContext3(&c, t);
        u64 lr = 0, from0 = 0;
        if (R_SUCCEEDED(got)) {
            MemoryInfo mi;
            u32 pi;
            if (R_SUCCEEDED(svcQueryMemory(&mi, &pi, c.sp)) && (mi.perm & Perm_R)) {
                const u64 hi = mi.addr + mi.size;
                u64 fp;
                game_lr_fp(&c, hi, &lr, &fp);
                if (fp >= c.sp && fp + 16 <= hi && !(fp & 7)) from0 = ((const u64 *)fp)[1];
            } else
                lr = c.lr;
        }
        // (in the list's walk, once out of the stretch: the list read while the thread stands still, a few times a stretch)
        const int walking = R_SUCCEEDED(got) && walk_from && c.pc.x >= walk_from && c.pc.x < walk_to && walks < WALK_DUMPS;
        if (walking) walks++, walk_read(slot, c.cpu_gprs[20].x);
        svcSetThreadActivity(t, ThreadActivity_Runnable);
        if (walking) walk_write();  // (then the look's registers, flushed: both on the card)
        if (R_FAILED(got)) {
            failed++, missed++;
            svcSleepThread((u64)HOT_US * 1000);
            continue;
        }
        failed = 0;
        outside = hot(c.pc.x) || hot(lr) || hot(from0) ? 0 : outside + 1;
        const u64 now = armGetSystemTick();
        Regs r = {.ms = (u32)((now - start) * 1000 / freq), .kind = 3, .slot = slot, .seq = ++regs_seq, .psr = c.psr, .tick = now,
                  .pc = c.pc.x, .sp = c.sp, .fpcr = c.fpcr, .fpsr = c.fpsr};
        if (ticks_ok) svcGetInfo(&r.ran, InfoType_ThreadTickCount, t, (u64)-1);
        for (int k = 0; k < 29; k++) r.x[k] = c.cpu_gprs[k].x;
        r.x[29] = c.fp, r.x[30] = c.lr;
        for (int k = 0; k < 19; k++) memcpy(r.v[k], &c.fpu_gprs[k < 8 ? k : k + 8], 16);
        for (int k = 0; k < 31; k++) r.points[k] = points_at(r.x[k]);
        r.points[31] = points_at(r.pc);
        const u32 place = regs_seq % REGS_RECS;
        // (on the card at every third look in the stretch; at every look once out of it: Bananza ended 1 ms after it left, 2026-12-11)
        fsFileWrite(&regs_file, REGS_HEAD + (s64)place * REGS_REC, &r, sizeof r, outside || n % 3 == 2 ? FsWriteOption_Flush : FsWriteOption_None);
        n++;
        svcSleepThread((u64)HOT_US * 1000);
    }
    regs_head.seq = regs_seq, regs_head.periods++;
    fsFileWrite(&regs_file, 0, &regs_head, sizeof regs_head, FsWriteOption_Flush);
    nx2_log("[recorder] a thread of the game's (its slot %u) in %s+%x..%x: %u looks of its registers, to regs.dat (%u not had)\n", (u64)slot,
            regs_head.module, regs_head.off_from, regs_head.off_to, (u64)n, (u64)missed);
}

// One look at the game's thread k (-1: the main thread): put in the batch, and in *out, if it was looked at (1).
static int look_at(int k, u32 look, u32 ms, Sample *out) {
    const u32 t = k < 0 ? nx2_main_handle : nx2_threads[k];
    if (!t) return 0;
    u64 ran = 0;
    if (ticks_ok) {
        u64 ticks = 0;
        if (R_FAILED(svcGetInfo(&ticks, InfoType_ThreadTickCount, t, (u64)-1))) return 0;  // (ended, or closed)
        ran = ticks - last_ran[k + 1];
        if (ran) last_ran[k + 1] = ticks, any_ran = 1;
        // (looked at: one that ran, one that was outside a wait at the last look, and every one every 20th look)
        if (!ran && !was_busy[k + 1] && look % 20) return 0;
    } else if (look % 5) {
        return 0;  // (no counts from the kernel: every thread, every fifth look)
    }
    if (R_FAILED(svcSetThreadActivity(t, ThreadActivity_Paused))) return 0;
    ThreadContext c;
    const Result got = svcGetThreadContext3(&c, t);
    Sample r = {.ms = ms, .kind = 1, .slot = (u16)(k + 1), .svc = 0xFFFF};
    if (R_SUCCEEDED(got)) {
        r.pc = c.pc.x, r.lr = c.lr, r.sp = c.sp;
        // (the stack is read only inside the mapping the stack pointer is in, above it, and while the thread is stopped)
        MemoryInfo mi;
        u32 pi;
        if (R_SUCCEEDED(svcQueryMemory(&mi, &pi, c.sp)) && (mi.perm & Perm_R)) {
            const u64 lo = c.sp, hi = mi.addr + mi.size;
            u64 fp = c.fp;
            const u64 stubs = (u64)nx2_svc_stubs;
            if (c.pc.x >= stubs && c.pc.x < stubs + 0xC0 * 8 && c.sp + 160 <= hi) {
                r.svc = (u16)((c.pc.x - stubs) / 8);
                fp = *(const u64 *)(c.sp + 144), r.lr = *(const u64 *)(c.sp + 152);
            }
            for (int f = 0; f < 3 && fp >= lo && fp + 16 <= hi && !(fp & 7); f++) {
                const u64 *frame = (const u64 *)fp;
                r.from[f] = frame[1];
                if (frame[0] <= fp) break;
                fp = frame[0];
            }
        }
    }
    svcSetThreadActivity(t, ThreadActivity_Runnable);
    if (R_FAILED(got)) return 0;
    was_busy[k + 1] = !waits(r.svc);
    const u64 us = freq ? ran * 1000000 / freq : 0;
    r.ran_us = us > 0xFFFFFFFFu ? 0xFFFFFFFFu : (u32)us;
    put(&r);
    *out = r;
    return 1;
}

static void run(void *arg) {
    (void)arg;
    // (the whole file written once with zeros: a record of zeros is none, and the card's free space holds whatever it held)
    memset(batch, 0, sizeof batch);
    for (u64 off = 0; off < FILE_BYTES; off += sizeof batch)
        fsFileWrite(&file, off, batch, FILE_BYTES - off < sizeof batch ? FILE_BYTES - off : sizeof batch, FsWriteOption_None);
    if (hot_on)
        for (u64 off = 0; off < REGS_BYTES; off += sizeof batch)
            fsFileWrite(&regs_file, off, batch, REGS_BYTES - off < sizeof batch ? REGS_BYTES - off : sizeof batch, FsWriteOption_None);
    memcpy(head.magic, "NX2REC1", 8);
    head.head = HEAD, head.rec = REC, head.recs = RECS, head.every_us = EVERY_US, head.freq = freq, head.start_tick = start, head.ticks_ok = ticks_ok;
    for (unsigned k = 0; k < nx2_module_count && head.nmodules < MODULES - 1; k++) {
        const Nx2Module *m = &nx2_modules[k];
        if (!m->text) continue;
        __typeof__(head.modules[0]) *o = &head.modules[head.nmodules++];
        snprintf(o->name, sizeof o->name, "%s", m->name ? m->name : "?");
        o->code = (u64)m->text, o->code_end = (u64)m->text + m->data_off;
        o->data = (u64)m->data, o->data_end = (u64)m->data + (m->end - m->data_off);
    }
    {  // (the port's own code, which a game's thread is in when it calls the system or the port answers for it)
        MemoryInfo mi;
        u32 pi;
        if (R_SUCCEEDED(svcQueryMemory(&mi, &pi, (u64)&run))) {
            __typeof__(head.modules[0]) *o = &head.modules[head.nmodules++];
            snprintf(o->name, sizeof o->name, "nx2-flow");
            o->code = mi.addr, o->code_end = mi.addr + mi.size;
        }
    }
    if (hot_on) {
        hot_on = 0;
        for (u32 k = 0; k < head.nmodules; k++)
            if (!strcmp(head.modules[k].name, regs_head.module)) {
                regs_head.hot_from = head.modules[k].code + regs_head.off_from, regs_head.hot_to = head.modules[k].code + regs_head.off_to;
                hot_on = regs_head.off_to > regs_head.off_from;
                if (walk_to) walk_from += head.modules[k].code, walk_to += head.modules[k].code, regs_head.walk_from = walk_from - head.modules[k].code,
                             regs_head.walk_to = walk_to - head.modules[k].code;
            }
        memcpy(regs_head.magic, "NX2REG1", 8);
        regs_head.head = REGS_HEAD, regs_head.rec = REGS_REC, regs_head.recs = REGS_RECS, regs_head.hot_us = HOT_US;
        regs_head.freq = freq, regs_head.start_tick = start;
        fsFileWrite(&regs_file, 0, &regs_head, sizeof regs_head, FsWriteOption_Flush);
        nx2_log("[recorder] the registers of a thread in %s+%x..%x, about every %u us while it is there, go to regs.dat%s\n", regs_head.module,
                regs_head.off_from, regs_head.off_to, (u64)HOT_US, hot_on ? "" : ": NOT, no such module");
    }
    write_head();
    nx2_log("[recorder] recorder.dat: room for %u records of %u bytes, written over in turn (some %u s of a game that keeps ten threads busy)\n",
            (u64)RECS, (u64)REC, (u64)(RECS / 1000));

    u32 ring_out = __atomic_load_n(&nx2_nvn_ring_in, __ATOMIC_RELAXED);
    for (u32 look = 0;; look++) {
        const u32 ms = (u32)((armGetSystemTick() - start) * 1000 / freq);
        // (the driver's calls begun and ended since the last look: the newest of them, and how many more there were, in a record of
        // "what" 0xFFFE whose "call" is that count)
        const u32 in = __atomic_load_n(&nx2_nvn_ring_in, __ATOMIC_RELAXED);
        if (in - ring_out > MARKS_PER_LOOK) {
            const Mark r = {.ms = ms, .kind = 2, .what = 0xFFFE, .call = in - ring_out - MARKS_PER_LOOK};
            put(&r);
            ring_out = in - MARKS_PER_LOOK;
        }
        for (; ring_out != in && batch_n < BATCH - (1 + NX2_THREADS); ring_out++) {
            const struct nx2_nvn_mark *m = &nx2_nvn_ring[ring_out % NX2_NVN_RING];
            const Mark r = {.ms = ms, .kind = 2, .what = m->what, .call = m->call, .phase = m->phase, .thread = m->thread, .a = m->a,
                            .b = m->b, .r = m->r};
            put(&r);
        }
        // (each of the game's threads that ran since the last look: where it is now)
        for (int k = -1; k < NX2_THREADS; k++) {
            Sample r;
            if (!look_at(k, look, ms, &r)) continue;
            if (hot_on && (hot(r.pc) || hot(r.lr) || hot(r.from[0]))) {
                write_out();
                hot_follow(k < 0 ? nx2_main_handle : nx2_threads[k], (u16)(k + 1));
            }
        }
        // (a kernel that says 0 of every thread but the one that asks, as the PC's emulator does: every thread, every fifth look)
        if (ticks_ok && look == 100 && !any_ran) {
            ticks_ok = head.ticks_ok = 0;
            nx2_log("[recorder] the kernel says no thread of the game's has run in a second: every thread is looked at, every 50 ms\n");
        }
        if (look % WRITE_EVERY == WRITE_EVERY - 1 || batch_n >= BATCH - 2 * (1 + NX2_THREADS)) write_out();
        svcSleepThread((u64)EVERY_US * 1000);
    }
}

// Started as the game is (loader.c), when <folder>/recorder is there.
void nx2_recorder_start(void) {
    FILE *on = fopen(NX2_F("recorder"), "rb");
    if (!on) return;
    {
        char text[96] = {0};
        char mod[32] = {0};
        unsigned long long from = 0, to = 0, wfrom = 0, wto = 0;
        fread(text, 1, sizeof text - 1, on);
        const int got = sscanf(text, "hot %31s %llx %llx walk %llx %llx", mod, &from, &to, &wfrom, &wto);
        if (got >= 3 && to > from) {
            snprintf(regs_head.module, sizeof regs_head.module, "%s", mod);
            regs_head.off_from = from, regs_head.off_to = to;
            hot_on = 1;
            if (got == 5 && wto > wfrom) walk_from = wfrom, walk_to = wto;  // (offsets for now: made addresses with the module's place)
        }
    }
    fclose(on);
    FsFileSystem *fs = fsdevGetDeviceFileSystem("sdmc");
    const char *path = NX2_F("recorder.dat");
    if (!strncmp(path, "sdmc:", 5)) path += 5;
    char p[FS_MAX_PATH];
    snprintf(p, sizeof p, "%s", path);
    Result rc = fs ? 0 : 1;
    if (fs) {
        // log.c moved the previous capture. If it couldn't, leave the old file in place.
        rc = fsFsCreateFile(fs, p, FILE_BYTES, 0);
        if (R_SUCCEEDED(rc)) rc = fsFsOpenFile(fs, p, FsOpenMode_Write, &file);
    }
    if (R_FAILED(rc)) {
        nx2_log("[recorder] <folder>/recorder is there, and recorder.dat couldn't be made (%x): nothing is recorded\n", (u64)rc);
        return;
    }
    if (hot_on) {  // (regs.dat: made whole now, zeros, as recorder.dat is in its thread)
        const char *rp = NX2_F("regs.dat");
        if (!strncmp(rp, "sdmc:", 5)) rp += 5;
        char q[FS_MAX_PATH];
        snprintf(q, sizeof q, "%s", rp);
        Result r2 = fsFsCreateFile(fs, q, REGS_BYTES, 0);
        if (R_SUCCEEDED(r2)) r2 = fsFsOpenFile(fs, q, FsOpenMode_Write, &regs_file);
        if (R_FAILED(r2)) {
            hot_on = 0;
            nx2_log("[recorder] regs.dat couldn't be made (%x): no registers are recorded\n", (u64)r2);
        }
    }
    freq = armGetSystemTickFreq(), start = armGetSystemTick();
    u64 ticks = 0;
    ticks_ok = R_SUCCEEDED(svcGetInfo(&ticks, InfoType_ThreadTickCount, CUR_THREAD_HANDLE, (u64)-1));
    int core = 3;
    if (R_FAILED(threadCreate(&thread, run, NULL, NULL, 0x8000, 0x1C, 3))) {
        core = -2;
        if (R_FAILED(threadCreate(&thread, run, NULL, NULL, 0x8000, 0x2C, -2))) {
            nx2_log("[recorder] its thread couldn't be made: nothing is recorded\n");
            fsFileClose(&file);
            return;
        }
    }
    if (R_FAILED(threadStart(&thread))) {
        nx2_log("[recorder] its thread couldn't be started: nothing is recorded\n");
        return;
    }
    nx2_log("[recorder] <folder>/recorder is there: every %u ms, where each of the game's threads that ran is (%s), and the graphics "
            "calls, go to recorder.dat; its thread is on %s; start tick %x\n", (u64)(EVERY_US / 1000),
            ticks_ok ? "the kernel says which ran" : "the kernel doesn't say which ran: every thread, every 50 ms",
            core == 3 ? "core 3 at priority 28" : "the default core at priority 44", start);
}
#else
void nx2_recorder_start(void) {}
#endif
