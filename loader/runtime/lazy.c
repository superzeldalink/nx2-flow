// Lazy memory (game.cfg's "lazy=on", or <folder>/lazy): the game's heap is a stretch of address space with no memory behind it, and
// memory is put there one chunk at a time, when the game first touches it. Ported from Ounce2NX (src/common/commit.c,
// src/runtime/commit_boot.c, commit_asm.s and gate.c; MIT), without its reclaim of all-zero pages.
//
// Why. A Switch 2 game asks for its heap in one piece (SetHeapSize), sized by what it is told the console has, and a heap is real
// memory from that moment, all of it. Started over a title that has less memory than the game was made for (a Switch title: some
// 3.2 GB in the compatibility mode, where a Switch 2 title has some 9 GB), a game told of what is there sizes its heaps too small,
// and one told of more is refused its heap. Most games ask for far more than they ever touch: with this they are told of the
// console's figure, get a heap of that size at once, and use real memory only for the pages they write.
//
// How.
//  - The heap is put at the top of the alias region (the only part of the address space where MapPhysicalMemory maps), and the game
//    is told its alias region ends where the heap begins, its heap region is the heap (svc.c: GetInfo, QueryMemory, SetHeapSize).
//  - A thread that touches a chunk not yet mapped takes a data abort. The kernel hands it to the program's start (fault_entry.s),
//    whose first look is lazy_entry.s: inside the heap, the chunk is mapped (MapPhysicalMemory) and the thread resumes at the same
//    instruction (ReturnFromException). Anything else goes on to the fault's log, as before.
//  - The kernel answers unmapped memory in a system call's arguments with an error, not a fault: the memory a call hands to the
//    kernel (its arguments, a message's buffers) is mapped first (nx2_lazy_svc, from svc.c), and so is a pool of memory the
//    graphics driver is given (nvnwatch.c).
// What it needs: a title with a "system resource" (MapPhysicalMemory is refused without one), and a kernel that hands a fault to the
// program and resumes it. Both are tried before the game starts (the self-test below); either missing, the game gets its heap as
// before. A self-test that never came back leaves <folder>/lazy-test, and lazy memory stays off until that file is deleted.
//
// Runs on the game's threads (nx2_lazy_commit, nx2_lazy_svc, nx2_lazy_fault): no C library there, no locks (see log.c); the fault's
// path doesn't even log, since the faulting thread may hold the log's lock.
#include <switch.h>

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "nx2.h"

Nx2Lazy nx2_lazy;  // (read by lazy_entry.s by its symbol: the offsets of its first fields are checked in nx2.h)
int nx2_lazy_want;           // game.cfg's lazy=on, or <folder>/lazy (game.c)
u32 nx2_lazy_chunk_kib = 64;  // game.cfg's lazy_chunk_kib: the size of a chunk (4 to 2048 KB, a power of two)
static u64 alias_base, alias_size;

enum { OOM_TRIES = 100 };  // (a map refused for lack of memory: tried again every 5 ms, half a second in all)
#define OOM_WAIT_NS 5000000ull

static int rc_short(u32 rc) { return rc == 0x10801 || rc == 0xD001; }  // (limit reached, out of memory: worth waiting for)

static int marked(u64 idx) { return (__atomic_load_n(&nx2_lazy.bitmap[idx >> 6], __ATOMIC_ACQUIRE) >> (idx & 63)) & 1; }
// (1 if this call set it)
static int mark(u64 idx) {
    const u64 bit = 1ull << (idx & 63);
    return !(__atomic_fetch_or(&nx2_lazy.bitmap[idx >> 6], bit, __ATOMIC_ACQ_REL) & bit);
}

static u32 map_waiting(u64 at, u64 size) {
    u32 rc = svcMapPhysicalMemory((void *)at, size);
    for (int t = 0; rc_short(rc) && t < OOM_TRIES; t++) {
        __atomic_add_fetch(&nx2_lazy.oom_waits, 1, __ATOMIC_RELAXED);
        svcSleepThread(OOM_WAIT_NS);
        rc = svcMapPhysicalMemory((void *)at, size);
    }
    return rc;
}

static void note_fail(u64 chunk, u32 rc) {
    u32 none = 0;
    if (__atomic_compare_exchange_n(&nx2_lazy.fail_rc, &none, rc, 0, __ATOMIC_RELAXED, __ATOMIC_RELAXED))
        __atomic_store_n(&nx2_lazy.fail_addr, chunk, __ATOMIC_RELAXED);
    __atomic_add_fetch(&nx2_lazy.fail_count, 1, __ATOMIC_RELAXED);
}

// Every chunk [addr, addr + size) shares with the heap as the game has it now, mapped. 0, or the first refusal.
static u32 commit(u64 addr, u64 size, int before_svc) {
    Nx2Lazy *L = &nx2_lazy;
    if (!__atomic_load_n(&L->on, __ATOMIC_ACQUIRE) || !size) return 0;
    const u64 lim = L->base + __atomic_load_n(&L->limit, __ATOMIC_ACQUIRE);
    u64 lo = addr, hi = addr + size;
    if (hi < lo) hi = ~0ull;  // (a size that runs past the end of the address space)
    if (lo < L->base) lo = L->base;
    if (hi > lim) hi = lim;
    if (lo >= hi) return 0;
    const u64 chunk = 1ull << L->shift;
    for (u64 idx = (lo - L->base) >> L->shift, last = (hi - 1 - L->base) >> L->shift; idx <= last; idx++) {
        if (marked(idx)) continue;
        const u64 at = L->base + (idx << L->shift);
        const u32 rc = map_waiting(at, chunk);
        if (rc) {
            note_fail(at, rc);
            return rc;
        }
        if (mark(idx)) {
            __atomic_add_fetch(&L->chunks, 1, __ATOMIC_RELAXED);
            if (before_svc) __atomic_add_fetch(&L->pre, 1, __ATOMIC_RELAXED);
        }
    }
    return 0;
}

u32 nx2_lazy_commit(u64 addr, u64 size) {
    const u32 rc = commit(addr, size, 1);
    static u32 said;
    if (rc && __atomic_fetch_add(&said, 1, __ATOMIC_RELAXED) < 8) {
        nx2_log("[lazy] mapping %x bytes at %x for the kernel failed: %x (%u MB mapped of the heap)\n", size, addr, (u64)rc,
                (__atomic_load_n(&nx2_lazy.chunks, __ATOMIC_RELAXED) << nx2_lazy.shift) >> 20);
#ifdef NX2_LOADER
        if (rc_short(rc)) nx2_told_ran_short(rc);
#endif
    }
    return rc;
}

// A data abort, from lazy_entry.s: the address is inside [base, base + limit) and the fault a translation fault (checked there).
// 1: the thread resumes where it was; 0: it is a fault after all (the log's, then the crash's). The kernel lets one thread at a
// time into here (a user exception), so the counters of repeats need no atomics; the others may race with nx2_lazy_commit.
int nx2_lazy_fault(u64 far) {
    Nx2Lazy *L = &nx2_lazy;
    const u64 idx = (far - L->base) >> L->shift, chunk = 1ull << L->shift, at = L->base + (idx << L->shift);
    if (marked(idx)) {
        // Marked mapped: another thread mapped it while this one waited to come in, or the kernel has the page invalid for a moment
        // (a change of the memory's cache attribute, a buffer of a message under way). Resumed at once a few times, then after a
        // wait of 1 ms (and a map, which maps nothing that is there), and given up after about half a second on one address.
        if (L->rep_far != far) L->rep_far = far, L->rep_run = 0;
        if (++L->rep_run > 520) {
            L->gave_up++;
            return 0;
        }
        __atomic_add_fetch(&L->repeats, 1, __ATOMIC_RELAXED);
        if (L->rep_run > 8) {
            svcSleepThread(1000000);
            svcMapPhysicalMemory((void *)at, chunk);
        }
        return 1;
    }
    const u32 rc = map_waiting(at, chunk);
    if (rc) {
        note_fail(at, rc);
        return 0;
    }
    if (mark(idx)) {
        __atomic_add_fetch(&L->chunks, 1, __ATOMIC_RELAXED);
        __atomic_add_fetch(&L->faults, 1, __ATOMIC_RELAXED);
    }
    return 1;
}

// --- the memory a system call hands to the kernel ---------------------------------------------------------------------------
// Rows: the call, the register with the address, the register with the size (-1: a fixed size), and the fixed size or the size's
// unit. (Ounce2NX's table, gate.c)
static const struct {
    u8 svc;
    s8 addr, size;
    u16 unit;
} args[] = {
    {0x02, 0, 1, 1},      // SetMemoryPermission(addr, size, perm)
    {0x03, 0, 1, 1},      // SetMemoryAttribute(addr, size, mask, attr)
    {0x04, 1, 2, 1},      // MapMemory(dst, src, size): the source
    {0x06, 0, -1, 0x28},  // QueryMemory(info out, -, addr)
    {0x15, 1, 2, 1},      // CreateTransferMemory(-, addr, size, perm)
    {0x18, 1, 2, 4},      // WaitSynchronization(-, handles, count, timeout)
    {0x1A, 1, -1, 4},     // ArbitrateLock(owner, addr, tag)
    {0x1B, 0, -1, 4},     // ArbitrateUnlock(addr)
    {0x1C, 0, -1, 4},     // WaitProcessWideKeyAtomic(addr, key, tag, timeout)
    {0x1C, 1, -1, 4},
    {0x1D, 0, -1, 4},     // SignalProcessWideKey(key, count)
    {0x2B, 0, 1, 1},      // FlushDataCache(addr, size)
    {0x33, 0, -1, 0x320}, // GetThreadContext3(out, thread)
    {0x34, 0, -1, 4},     // WaitForAddress(addr, type, value, timeout)
    {0x35, 0, -1, 4},     // SignalToAddress(addr, type, value, count)
    {0x43, 1, 2, 4},      // ReplyAndReceive(-, handles, count, target, timeout)
    {0x44, 1, 2, 1},      // ReplyAndReceiveWithUserBuffer(-, buf, size, handles, count, ...)
    {0x44, 3, 4, 4},
    {0x4B, 1, 2, 1},      // CreateCodeMemory(-, addr, size)
    {0x5D, 1, 2, 1},      // Flush/Store/InvalidateProcessDataCache(process, addr, size)
    {0x5E, 1, 2, 1},
    {0x5F, 1, 2, 1},
    {0x65, 1, 2, 8},      // GetProcessList(-, ids, max)
    {0x66, 1, 2, 8},      // GetThreadList(-, ids, max, debug)
};

// The buffers of a message (HIPC, as the kernel reads it): its static ones, its send, receive and exchange buffers, and its receive
// list. `words` is how many 32-bit words of it may be read (64 for one in the thread's local region).
static void message(const u32 *w, u32 words) {
    if (words < 2) return;
    const u32 h0 = w[0], h1 = w[1];
    const u32 statics = (h0 >> 16) & 15, buffers = ((h0 >> 20) & 15) + ((h0 >> 24) & 15) + ((h0 >> 28) & 15);
    const u32 data_words = h1 & 0x3FF, recv_mode = (h1 >> 10) & 15;
    u32 at = 2;
    if (h1 >> 31) {  // (the special header: a process id, handles to copy and to move)
        if (at >= words) return;
        const u32 sp = w[at++];
        at += (sp & 1 ? 2 : 0) + ((sp >> 1) & 15) + ((sp >> 5) & 15);
    }
    for (u32 k = 0; k < statics && at + 2 <= words; k++, at += 2) {
        const u32 d0 = w[at], d1 = w[at + 1];
        const u64 addr = d1 | (u64)((d0 >> 12) & 15) << 32 | (u64)((d0 >> 6) & 0x3F) << 36;
        nx2_lazy_commit(addr, d0 >> 16);
    }
    for (u32 k = 0; k < buffers && at + 3 <= words; k++, at += 3) {
        const u32 s = w[at], a = w[at + 1], m = w[at + 2];
        const u64 size = s | (u64)((m >> 24) & 15) << 32;
        const u64 addr = a | (u64)((m >> 28) & 15) << 32 | (u64)((m >> 2) & 0x3FFFFF) << 36;
        nx2_lazy_commit(addr, size);
    }
    if (recv_mode < 2) return;
    at += data_words;
    for (u32 k = 0, n = recv_mode == 2 ? 1 : recv_mode - 2; k < n && at + 2 <= words; k++, at += 2) {
        const u32 a = w[at], b = w[at + 1];
        nx2_lazy_commit(a | (u64)(b & 0xFFFF) << 32, b >> 16);
    }
}

// From svc.c, before the call (answered there or the kernel's own): what it hands to the kernel, mapped.
void nx2_lazy_svc(u32 n, const u64 *r) {
    if (!__atomic_load_n(&nx2_lazy.on, __ATOMIC_ACQUIRE)) return;
    for (unsigned k = 0; k < sizeof args / sizeof *args; k++)
        if (args[k].svc == n) nx2_lazy_commit(r[args[k].addr], args[k].size >= 0 ? r[args[k].size] * args[k].unit : args[k].unit);
    if (n == 0x21) {  // SendSyncRequest(session): the message is in the thread's local region
        u32 *tls;
        __asm__("mrs %0, tpidrro_el0" : "=r"(tls));
        message(tls, 0x100 / 4);
    } else if (n == 0x22) {  // SendSyncRequestWithUserBuffer(buf, size, session)
        nx2_lazy_commit(r[0], r[1]);
        message((const u32 *)r[0], (u32)(r[1] / 4));
    } else if (n == 0x23) {  // SendAsyncRequestWithUserBuffer(-, buf, size, session)
        nx2_lazy_commit(r[1], r[2]);
        message((const u32 *)r[1], (u32)(r[2] / 4));
    }
}

// --- what the game is told -------------------------------------------------------------------------------------------------
// (svc.c) GetInfo of the process: the alias region ends where the heap begins, the heap region is the heap. 1 if answered.
int nx2_lazy_info(u32 type, u64 *out) {
    if (!__atomic_load_n(&nx2_lazy.on, __ATOMIC_ACQUIRE)) return 0;
    switch (type) {
    case 3: *out = nx2_lazy.base - alias_base; return 1;  // AliasRegionSize
    case 4: *out = nx2_lazy.base; return 1;               // HeapRegionAddress
    case 5: *out = nx2_lazy.cap; return 1;                // HeapRegionSize
    default: return 0;
    }
}

// (svc.c) QueryMemory's answer, made to agree: the heap's chunks not mapped yet are heap memory, readable and writable; what is past
// the heap's size is out of reach; a free block below the heap ends where the heap begins.
void nx2_lazy_meminfo(MemoryInfo *mi, u64 addr) {
    const Nx2Lazy *L = &nx2_lazy;
    if (!__atomic_load_n(&L->on, __ATOMIC_ACQUIRE)) return;
    const u64 b = L->base, end = b + L->cap, lim = b + __atomic_load_n(&L->limit, __ATOMIC_ACQUIRE);
    if (addr < b) {
        if (mi->addr + mi->size > b) mi->size = b - mi->addr;
        return;
    }
    if (addr >= end) return;
    if (addr < lim) {
        const u64 lo = mi->addr < b ? b : mi->addr, hi = mi->addr + mi->size > lim ? lim : mi->addr + mi->size;
        if ((mi->type & 0xFF) == MemType_Unmapped) mi->type = MemType_Heap, mi->perm = Perm_Rw, mi->attr = 0, mi->ipc_refcount = 0, mi->device_refcount = 0;
        mi->addr = lo, mi->size = hi - lo;
    } else {
        mi->addr = lim, mi->size = end - lim;
        mi->type = MemType_Reserved, mi->perm = 0, mi->attr = 0, mi->ipc_refcount = 0, mi->device_refcount = 0;
    }
}

// (svc.c) SetHeapSize: the heap is the range, as large as asked; nothing is mapped (and nothing is unmapped when it is made smaller:
// the chunks above stay as they are). 1 if answered, with the kernel's word in *rc and the heap's address in *at.
int nx2_lazy_heap(u64 size, u32 *rc, u64 *at) {
    Nx2Lazy *L = &nx2_lazy;
    if (!__atomic_load_n(&L->on, __ATOMIC_ACQUIRE)) return 0;
    if (size & 0x1FFFFF) {
        *rc = 0xCA01, *at = 0;  // (invalid size: the kernel's own word for it)
        return 1;
    }
    if (size > L->cap) {
        *rc = 0x10801, *at = 0;  // (limit reached, as svc.c answers a heap larger than the game was told of)
        return 1;
    }
    const u64 was = __atomic_exchange_n(&L->limit, size, __ATOMIC_ACQ_REL);
    nx2_log("[lazy] SetHeapSize %x (%u MB): the lazy heap at %x (it was %u MB); %u MB of it mapped\n", size, size >> 20, L->base, was >> 20,
            (__atomic_load_n(&L->chunks, __ATOMIC_RELAXED) << L->shift) >> 20);
    *rc = 0, *at = L->base;
    return 1;
}

u64 nx2_lazy_mapped(void) { return __atomic_load_n(&nx2_lazy.chunks, __ATOMIC_RELAXED) << nx2_lazy.shift; }

// --- set-up and the self-test, on the loader's thread before the game starts --------------------------------------------------
void nx2_lazy_test_regs(u64 addr, u64 *dump);  // lazy_entry.s

static u64 info(u32 id) {
    u64 v = 0;
    return R_SUCCEEDED(svcGetInfo(&v, id, CUR_PROCESS_HANDLE, 0)) ? v : 0;
}

static int query(u64 addr, MemoryInfo *mi) {
    u32 pi;
    if (R_FAILED(svcQueryMemory(mi, &pi, addr))) {
        memset(mi, 0, sizeof *mi);
        return 0;
    }
    return 1;
}

// Unmaps every chunk mapped: the self-test's clean-up. 0, or the first refusal.
static u32 release(void) {
    Nx2Lazy *L = &nx2_lazy;
    u32 first = 0;
    for (u64 idx = 0, n = L->cap >> L->shift; idx < n; idx++)
        if (marked(idx)) {
            const u32 rc = svcUnmapPhysicalMemory((void *)(L->base + (idx << L->shift)), 1ull << L->shift);
            if (rc && !first) first = rc;
        }
    memset(L->bitmap, 0, ((L->cap >> L->shift) + 63) / 64 * 8);
    L->chunks = L->faults = L->pre = L->repeats = 0;
    return first;
}

enum { TEST_CHUNKS = 36, TIMED = 32 };

static int self_test(void) {
    Nx2Lazy *L = &nx2_lazy;
    const u64 chunk = 1ull << L->shift, base = L->base;
    MemoryInfo mi;

    // 1. MapPhysicalMemory itself, and what a fresh chunk holds.
    u32 rc = svcMapPhysicalMemory((void *)base, chunk);
    query(base, &mi);
    u64 nonzero = 0;
    const int rw = !rc && (mi.type & 0xFF) != MemType_Unmapped && (mi.perm & Perm_Rw) == Perm_Rw;
    if (rw)
        for (u64 k = 0; k < chunk / 8; k++) nonzero += ((const volatile u64 *)base)[k] != 0;
    const u32 urc = rc ? 0 : svcUnmapPhysicalMemory((void *)base, chunk);
    nx2_log("[lazy] self-test: MapPhysicalMemory(%x, %x): %x (memory of kind %u, access %u), %s; unmapped: %x\n", base, chunk, (u64)rc, (u64)(mi.type & 0xFF),
            (u64)mi.perm, nonzero ? "NOT all zero" : "all zero", (u64)urc);
    if (rc || urc || !rw) return 0;

    // 2. A fault made on purpose, resumed, with the registers it must keep checked. Should it never come back, the program ends here:
    // <folder>/lazy-test, left behind, says so to the next start.
    FILE *marker = fopen(NX2_F("lazy-test"), "wb");
    if (marker) {
        fputs("The lazy memory self-test was under way (a fault made on purpose, to be resumed). If this file is still here, it never came "
              "back, and lazy memory stays off: delete the file to try again.\n",
              marker);
        fclose(marker);
    }
    nx2_log("[lazy] self-test: a fault is made on purpose at %x (if the log ends here, a fault can't be resumed on this console)\n", base);
    nx2_log_flush();
    __atomic_store_n(&L->limit, (u64)TEST_CHUNKS << L->shift, __ATOMIC_RELEASE);
    __atomic_store_n(&L->on, 1, __ATOMIC_RELEASE);
    static u64 dump[0x300 / 8];
    memset(dump, 0, sizeof dump);
    nx2_lazy_test_regs(base, dump);
    remove(NX2_F("lazy-test"));
    u32 bad = 0;
    for (u32 n = 2; n <= 28; n++)
        if (n != 18 && dump[n] != 0xA500u + n) {
            if (bad++ < 6) nx2_log("[lazy] self-test: x%u came back %x\n", (u64)n, dump[n]);
        }
    if ((dump[31] & 0xF0000000u) != 0x60000000u && bad++ < 6) nx2_log("[lazy] self-test: the flags came back %x\n", dump[31]);
    for (u32 n = 0; n < 32; n++)
        if (dump[32 + 2 * n] != 0x5100u + n || dump[33 + 2 * n] != 0x5100u + n) {
            if (bad++ < 6) nx2_log("[lazy] self-test: q%u came back %x:%x\n", (u64)n, dump[33 + 2 * n], dump[32 + 2 * n]);
        }
    const int stored = *(volatile u64 *)base == 0xA502u;
    nx2_log("[lazy] self-test: the fault was resumed: %s; the store %s (%u fault, %u repeats)\n", bad ? "REGISTERS CHANGED" : "every register kept",
            stored ? "landed" : "DID NOT LAND", L->faults, L->repeats);
    if (bad || !stored || L->faults != 1) return 0;

    // 3. What a fault costs.
    const u64 t0 = armGetSystemTick();
    for (u64 k = 1; k <= TIMED; k++) *(volatile u64 *)(base + (k << L->shift)) = k;
    const u64 ns = armTicksToNs(armGetSystemTick() - t0), timed = L->faults - 1;
    nx2_log("[lazy] self-test: %u faults in %u us (%u ns each)\n", timed, ns / 1000, timed ? ns / timed : 0);

    // 4. Mapping ahead of a system call.
    const u64 pre_at = base + ((u64)(TIMED + 1) << L->shift);
    rc = commit(pre_at + 16, 2 * chunk - 32, 1);
    query(pre_at + chunk, &mi);
    nx2_log("[lazy] self-test: mapped ahead of a call: %x, %u chunks (memory of kind %u, access %u)\n", (u64)rc, L->pre, (u64)(mi.type & 0xFF), (u64)mi.perm);
    if (rc || L->pre != 2 || (mi.perm & Perm_Rw) != Perm_Rw) return 0;

    // Undone: the game starts with nothing mapped.
    __atomic_store_n(&L->limit, 0, __ATOMIC_RELEASE);
    rc = release();
    query(base, &mi);
    nx2_log("[lazy] self-test: all of it unmapped: %x (memory of kind %u)\n", (u64)rc, (u64)(mi.type & 0xFF));
    return !rc && (mi.type & 0xFF) == MemType_Unmapped;
}

static void off(const char *why) {
    __atomic_store_n(&nx2_lazy.on, 0, __ATOMIC_RELEASE);
    __atomic_store_n(&nx2_lazy.limit, 0, __ATOMIC_RELEASE);
    nx2_log("[lazy] lazy memory is NOT used: %s. The game gets its heap as before\n", why);
}

// (loader.c, after the fault's way to this program is set: before the game's first SetHeapSize) `most`: what the game is to be
// told its heap may be, in bytes. 1 if lazy memory is on.
int nx2_lazy_start(u64 most) {
    Nx2Lazy *L = &nx2_lazy;
    {
        FILE *left = fopen(NX2_F("lazy-test"), "rb");
        if (left) {
            fclose(left);
            off("an earlier start's self-test never came back (<folder>/lazy-test is there: delete it to try again)");
            return 0;
        }
    }
    u32 kib = nx2_lazy_chunk_kib;
    if (kib < 4 || kib > 2048 || (kib & (kib - 1))) kib = 64;
    const u32 shift = (u32)__builtin_ctzll((u64)kib << 10);
    const u64 sr_total = info(InfoType_SystemResourceSizeTotal), sr_used = info(InfoType_SystemResourceSizeUsed);
    alias_base = info(InfoType_AliasRegionAddress), alias_size = info(InfoType_AliasRegionSize);
    const u64 heap = (most + 0x1FFFFF) & ~0x1FFFFFull;
    u64 extra = 0;  // (info 28, the alias region's "extra size" of later kernels: said, for a game that reads it; unread on a Switch 2 yet)
    const u32 extra_rc = svcGetInfo(&extra, 28, CUR_PROCESS_HANDLE, 0);
    nx2_log("[lazy] system resource %u KB (%u in use); alias region %x, %u MB (info 28: %x, answer %x); a heap of %u MB in chunks of %u KB; the process has "
            "%u of %u MB in use\n",
            sr_total >> 10, sr_used >> 10, alias_base, alias_size >> 20, extra, (u64)extra_rc, heap >> 20, (u64)kib, info(InfoType_UsedMemorySize) >> 20,
            info(InfoType_TotalMemorySize) >> 20);
    if (!sr_total) {
        off("the title this was started over has no system resource, which MapPhysicalMemory needs");
        return 0;
    }
    if (nx2_vam) {
        off("<folder>/vam's pool is in use");
        return 0;
    }
    const u64 alias_end = alias_base + alias_size, base = (alias_end - heap) & ~0x1FFFFFull, cap = alias_end - base;
    if (!alias_size || !heap || base < alias_base || cap > alias_size / 2) {
        off("the heap doesn't fit the alias region");
        return 0;
    }
    MemoryInfo mi;
    if (!query(base, &mi) || (mi.type & 0xFF) != MemType_Unmapped || mi.addr + mi.size < alias_end) {
        nx2_log("[lazy] the top of the alias region, %x to %x, isn't free (a block at %x, %x bytes, of kind %u)\n", base, alias_end, mi.addr, mi.size,
                (u64)(mi.type & 0xFF));
        off("its address space is in use");
        return 0;
    }
    u64 *bitmap = calloc(((cap >> shift) + 63) / 64, 8);
    if (!bitmap) {
        off("no memory for its table of chunks");
        return 0;
    }
    L->base = base, L->cap = cap, L->shift = shift, L->bitmap = bitmap, L->limit = 0;
    if (!self_test()) {
        off("its self-test failed (the lines above say how)");
        release();
        return 0;
    }
    // (the host library's own search for free address space kept out of the range: unmapped chunks look free to it)
    virtmemLock();
    VirtmemReservation *kept = virtmemAddReservation((void *)base, cap);
    virtmemUnlock();
    if (!kept) {
        off("the host library couldn't keep the range for it");
        return 0;
    }
    __atomic_store_n(&L->on, 1, __ATOMIC_RELEASE);
    nx2_log("[lazy] lazy memory is on: the game's heap is %x, %u MB, mapped as it is touched; the game is told its alias region is %u MB\n", base, cap >> 20,
            (base - alias_base) >> 20);
    return 1;
}

// A line of how it goes (the watcher's, and at the end).
void nx2_lazy_status(const char *when) {
    const Nx2Lazy *L = &nx2_lazy;
    if (!__atomic_load_n(&L->on, __ATOMIC_ACQUIRE)) return;
    nx2_log("[lazy] %s: %u MB mapped of a heap of %u MB (%u chunks: %u on a fault, %u ahead of a call; %u repeats, %u given up; %u waits for memory); "
            "system resource %u of %u KB; the process %u of %u MB\n",
            when, nx2_lazy_mapped() >> 20, __atomic_load_n(&L->limit, __ATOMIC_RELAXED) >> 20, L->chunks, L->faults, L->pre, L->repeats, (u64)L->gave_up,
            L->oom_waits, info(InfoType_SystemResourceSizeUsed) >> 10, info(InfoType_SystemResourceSizeTotal) >> 10, info(InfoType_UsedMemorySize) >> 20,
            info(InfoType_TotalMemorySize) >> 20);
    if (L->fail_count)
        nx2_log("[lazy] %u map(s) refused, the first of the chunk at %x: %x%s\n", (u64)L->fail_count, L->fail_addr, (u64)L->fail_rc,
                rc_short(L->fail_rc) ? " (no memory left: the game touched more than the console has)" : "");
}
