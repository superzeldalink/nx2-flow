// The pages of the process's own code that nothing uses.
//
// Started over a Switch title on a Switch 2, the process has more code than the title's: the console's loader puts the modules
// that run a Switch title there after it (system title 0400000000000837), and keeps pages after them, so that those modules and
// the pages kept are 512 MB together whatever the modules' size. With kaiHEN serving the homebrew loader in those modules'
// place, some 508 MB are pages with no access at all: the process is charged for them (they are in what the kernel says is in
// use), and can do nothing with them. They are a Switch 2 game's memory lost: such a game was made for some 9100 MB, and the
// process has some 6900 (logs, 2026-12-08: a game refused its 1.1 GB of mappings, another at 5.97 GB, with the loader's own
// 320 and 460 MB in the heap).
//
// kaiHEN's loader service hands them over (its commands 65020 and 65021, made for this): it gives pages of them an access, and
// writes what is asked into them first. The kernel lets a page of code become data that is read and written once, and such a
// page is never code again. So:
//   - from the bottom, pages made data: the memory the loader keeps its large pieces in (game.c's nx2_big_alloc looks here first),
//     which were the heap's. The game's tables and the files unpacked as they are read are here, and the heap is the game's.
//   - at the top, the game's modules, put in place as the console's loader puts a program's: the image written by the service
//     while the pages have no access, then the code made code, the read-only data read-only, the data and the bss data. A module
//     in place is not mapped by the loader service from the heap (whole.c), so it is not the heap's either.
// How much the modules take is known once the game is opened: until then the top half (256 MB at most) is left as it is, and
// what the modules don't take of it joins the bottom part then.
//
// Everything is tried at the start, with what the modules need later: a first write of a whole chunk from the pages made data,
// a page made code, and that page run. What does not work is not used: without the service's commands (an older kaiHEN) nothing
// changes, and with the pages made data but no code put in them the modules go the loader service's way from the heap, as before.
// sdmc:/nx2-flow/nospare: left alone altogether.
//
// Should the program end while this is tried (a page that isn't there after all, a module that does not run where it was put),
// nothing would be in the log, which is written later. So a file is on the card while it is tried, sdmc:/nx2-flow/spare-trying,
// from before the first request to after the last module is in place. Found there at a start, the try before didn't finish:
// the program ended in it, or was closed from the HOME menu (or the console turned off) while the game started, which this
// can't tell apart. So the pages are tried once more, and only when two tries in a row didn't finish is nospare written, with
// why, and the pages left alone from then on, until that file is deleted. (Before 2026-12-13 the first such try wrote nospare:
// a run closed from the HOME menu while OoT started, 2026-12-12, left the pages unused for the rest of the day's runs. A nospare
// with that older text counts as one try that didn't finish: it is removed, and the pages tried once more.)
//
// (A run before this one in the same process, the menu having started a game that was closed again: the pages made data then
// are data still, and are known by a mark at their start. They are taken as they are; the modules go the heap's way.)
#if defined(NX2_LOADER) && defined(__SWITCH2__)
#include <stdio.h>
#include <string.h>
#include <switch.h>

#include "nx2.h"
void nx2_log(const char *fmt, ...);
void nx2_log_flush(void);

#define PAGE 0x1000ull
#define CHUNK (4ull << 20)  // (what one request to the service writes; it takes 16 MB)
#define MARK 0x3145524150533258ull
typedef struct {
    u64 mark, at, size;
} Mark;

static Service ro;
static int code_ok;
static u64 block_at, block_end;  // all of them (0: none handed over)
static u64 data_end;             // the large pieces' part: from block_at to here
static u64 code_low, code_top;   // the modules' part: between these
static u64 code_next;            // where the next module goes: from code_low up, in the order the game has them (0: not settled yet)
static u64 code_wanted;

static Result ro_protect(u64 at, u64 size, u32 access) {
    const struct {
        u64 pid, at, size, access;
    } in = {0, at, size, access};
    return serviceDispatchIn(&ro, 65020, in, .in_send_pid = true);
}
static Result ro_write(u64 at, const void *bytes, u64 size) {
    const struct {
        u64 pid, at;
    } in = {0, at};
    return serviceDispatchIn(&ro, 65021, in, .buffer_attrs = {SfBufferAttr_HipcMapAlias | SfBufferAttr_In}, .buffers = {{bytes, size}}, .in_send_pid = true);
}
// what the kernel says a place is now: its kind and access, and whether [at, at + size) is all in that one stretch
static int is_now(u64 at, u64 size, u32 kind, u32 access) {
    MemoryInfo mi;
    u32 pi;
    if (R_FAILED(svcQueryMemory(&mi, &pi, at))) return 0;
    return (mi.type & 0xFF) == kind && mi.perm == access && at >= mi.addr && at + size <= mi.addr + mi.size;
}

static const char trying[] = "sdmc:/nx2-flow/spare-trying", never[] = "sdmc:/nx2-flow/nospare";
static const char older_never[] = "nx2-flow's loader wrote this file: the last time it took";  // (how an older loader's nospare begins)
static int trying_now;
static int unfinished;  // tries in a row before this one that didn't finish
// the try is over, and the program is still here
void nx2_spare_tried(void) {
    if (trying_now) remove(trying), trying_now = 0;
}

int nx2_spare_has(const void *p) { return block_at && (u64)p >= block_at && (u64)p < block_end; }
// whether an address is in a module put in place (svc.c: what the game is told such memory is)
int nx2_spare_placed(u64 at) { return code_next && at >= code_low && at < code_next; }

void nx2_spare_claim(void) {
    char text[128];
    FILE *off = fopen(never, "rb");
    if (off) {
        const size_t got = fread(text, 1, sizeof text - 1, off);
        fclose(off);
        text[got] = 0;
        if (strncmp(text, older_never, sizeof older_never - 1)) {
            nx2_log("[spare] sdmc:/nx2-flow/nospare is there: the process's own spare code pages are left alone (the file says why, if the loader wrote it)\n");
            return;
        }
        remove(never);
        unfinished = 1;
        nx2_log("[spare] sdmc:/nx2-flow/nospare was written by an older loader after one try that didn't finish (the program ended in it, or was closed from "
                "the HOME menu while the game started): removed, and the pages are tried once more\n");
    }
    if ((off = fopen(trying, "rb"))) {
        const size_t got = fread(text, 1, sizeof text - 1, off);
        fclose(off);
        text[got] = 0;
        remove(trying);
        const char *said = strstr(text, "unfinished before: ");
        int before = 0;
        if (said)
            for (const char *d = said + 19; *d >= '0' && *d <= '9' && before < 100; d++) before = before * 10 + (*d - '0');
        if (before + 1 >= 2) {
            if ((off = fopen(never, "wb"))) {
                fputs("nx2-flow's loader wrote this file: the last two times in a row it took the process's own spare code pages for its memory and the game's\n"
                      "modules, the program ended before the modules were in place. They are left alone while this file is here. Delete it to have them tried again.\n", off);
                fclose(off);
            }
            nx2_log("[spare] THE LAST TWO TRIES IN A ROW TO USE THE PROCESS'S OWN SPARE CODE PAGES DIDN'T FINISH (sdmc:/nx2-flow/spare-trying was still there): "
                    "they are left alone from now on, and sdmc:/nx2-flow/nospare says so; delete that file to have them tried again\n");
            return;
        }
        unfinished = before + 1;
        nx2_log("[spare] the last try to use the process's own spare code pages didn't finish (sdmc:/nx2-flow/spare-trying was still there): the program ended "
                "in it, or was closed from the HOME menu while the game started. Tried once more: should this one not finish either, they are left alone\n");
    }
    u64 found_at = 0, found_size = 0, old_at = 0, old_size = 0;
    for (u64 a = 0;;) {
        MemoryInfo mi;
        u32 pi;
        if (R_FAILED(svcQueryMemory(&mi, &pi, a))) break;
        const u32 kind = mi.type & 0xFF;
        if (kind == MemType_CodeStatic && !mi.perm && !mi.attr && mi.size > found_size) found_at = mi.addr, found_size = mi.size;
        if (kind == MemType_CodeMutable && mi.perm == Perm_Rw && !mi.attr && mi.size >= (64ull << 20) && !old_size) {
            // (the mark of a run before this one: at the start of what was handed over then, which the kernel shows as one
            // stretch with the data of the module before it; the pages made data reach to the stretch's end)
            for (u64 p = mi.addr; p < mi.addr + (16ull << 20) && p + (64ull << 20) <= mi.addr + mi.size; p += PAGE) {
                const Mark *k = (const Mark *)p;
                if (k->mark == MARK && k->at == p && p + k->size == mi.addr + mi.size) {
                    old_at = p, old_size = k->size;
                    break;
                }
            }
        }
        const u64 next = mi.addr + mi.size;
        if (next <= a) break;
        a = next;
    }
    if (old_size) {
        block_at = old_at, block_end = data_end = code_low = code_top = old_at + old_size;
        memset((u8 *)old_at + PAGE, 0, old_size - PAGE);  // (as memory new from the kernel is: what the run before left is gone)
        nx2_big_spare(old_at + PAGE, old_size - PAGE);
        nx2_log("[spare] %u MB of the process's own code pages at %p were made the loader's by a run before this one: they are its memory for large pieces again "
                "(the game's modules go by the loader service, from the heap)\n", old_size >> 20, old_at);
        return;
    }
    if (found_size < (64ull << 20)) {
        nx2_log("[spare] no stretch of the process's own code without access to take (the largest: %u KB)\n", found_size >> 10);
        return;
    }
    const Handle session = smGetServiceOverride(smEncodeName("ldr:ro"));
    if (session == INVALID_HANDLE) {
        nx2_log("[spare] %u MB of the process's own code have no access, and the loader service's session wasn't handed to this program: they stay as they are\n",
                found_size >> 20);
        return;
    }
    serviceCreate(&ro, session);
    ro.own_handle = 0;
    const u64 at = found_at, end = found_at + found_size;
    u64 reserve = (found_size / 2) & ~(CHUNK - 1);
    if (reserve > (256ull << 20)) reserve = 256ull << 20;
    u64 used_before = 0, used_after = 0;
    svcGetInfo(&used_before, InfoType_UsedMemorySize, CUR_PROCESS_HANDLE, 0);
    if ((off = fopen(trying, "wb"))) fprintf(off, "the loader is trying the process's own spare code pages\nunfinished before: %d\n", unfinished), fclose(off), trying_now = 1;
    Result rc = ro_protect(at, found_size - reserve, Perm_Rw);
    if (R_FAILED(rc)) {
        nx2_log("[spare] %u MB of the process's own code at %p have no access, and kaiHEN's loader service does not hand them over (%x%s): they stay as they are, "
                "and the loader's memory is the heap's, as before\n", found_size >> 20, at, (u64)rc,
                rc == 0x1ba0a ? ": it does not have the command, /kaihen/bin/ro/main is not the one made for this" : "");
        nx2_spare_tried();
        return;
    }
    if (!is_now(at, found_size - reserve, MemType_CodeMutable, Perm_Rw)) {
        nx2_log("[spare] the loader service says %u MB at %p are data now, and the kernel does not: they are not used\n", (found_size - reserve) >> 20, at);
        nx2_spare_tried();
        return;
    }
    block_at = at, block_end = end, data_end = end - reserve, code_low = data_end, code_top = end;
    // (the first use of them, and what the modules' way needs, all tried now: a chunk of the pages made data, written whole,
    // sent to the service to write at the top; the top page made code, and run: it returns at once)
    // (All of them are written first, with zeros: memory new from the kernel is zeros, which the heap's was, and nothing says
    // what pages that were nobody's to read hold. Were they not there until used, the count of memory in use would say so below.)
    u8 *probe = (u8 *)at + PAGE;
    memset(probe, 0, data_end - at - PAGE);
    *(u32 *)(probe + CHUNK - PAGE) = 0xD65F03C0;  // ret
    const char *why = NULL;
    rc = ro_write(end - CHUNK, probe, CHUNK);
    if (R_FAILED(rc)) why = "its write into pages without access was refused";
    else if (R_FAILED(rc = ro_protect(end - PAGE, PAGE, Perm_Rx))) why = "a written page was not made code";
    else if (!is_now(end - PAGE, PAGE, MemType_CodeStatic, Perm_Rx)) why = "the kernel does not say the written page is code that runs", code_top = end - PAGE;
    else if (*(const u32 *)(end - PAGE) != 0xD65F03C0) why = "the page made code does not hold what was written", code_top = end - PAGE;
    else {
        ((void (*)(void))(end - PAGE))();
        code_ok = 1, code_top = end - PAGE;
    }
    *(u32 *)(probe + CHUNK - PAGE) = 0;
    *(Mark *)at = (Mark){MARK, at, data_end - at};
    nx2_big_spare(at + PAGE, data_end - at - PAGE);
    svcGetInfo(&used_after, InfoType_UsedMemorySize, CUR_PROCESS_HANDLE, 0);
    nx2_log("[spare] %u MB of the process's own code at %p had no access: %u MB of them are the loader's memory for large pieces now, which was the heap's "
            "(the process had %u MB in use before, and has %u MB now)\n", found_size >> 20, at, (data_end - at) >> 20, used_before >> 20, used_after >> 20);
    if (code_ok) nx2_log("[spare]   the game's modules can be put in place in the other %u MB (a page written, made code and run)\n", (code_top - data_end) >> 20);
    else nx2_log("[spare]   the game's modules can't be put in place there (%s: %x): they go by the loader service, from the heap\n", why, (u64)rc);
    if (!code_ok) nx2_spare_tried();  // (else when the modules are in place: loader.c)
}

int nx2_spare_code_want(u64 bytes) {
    if (!code_ok || bytes > code_top - data_end || code_wanted > code_top - data_end - bytes) return 0;
    code_wanted += bytes;
    return 1;
}

void nx2_spare_settle(void) {
    if (!block_at || data_end >= code_top) return;
    // what the modules that are in the spare pages take in place, as whole.c has each
    u64 need = 0;
    for (unsigned k = 0; k < nx2_module_count; k++) {
        const Nx2Image *im = &nx2_images[k];
        if (!im->image || !nx2_spare_has(im->image)) continue;
        const u64 thunks_end = 0x80 + im->nsvcs * 24ull + 8, shift = im->prefix ? im->prefix : ((thunks_end + PAGE - 1) & ~(PAGE - 1));
        const u64 rw_end = (im->image_size + PAGE - 1) & ~(PAGE - 1);
        need += shift + rw_end + (nx2_modules[k].end > rw_end ? nx2_modules[k].end - rw_end : 0) + PAGE;
    }
    need = (need + PAGE - 1) & ~(PAGE - 1);
    if (need > code_top - data_end) {
        nx2_log("[spare] the game's modules take %u MB in place, and %u MB were kept for them: the last of them will have no place\n", need >> 20,
                (code_top - data_end) >> 20);
        need = code_top - data_end;
    }
    code_low = code_next = code_top - need;
    if (code_low > data_end) {
        const Result rc = ro_protect(data_end, code_low - data_end, Perm_Rw);
        if (R_SUCCEEDED(rc) && is_now(data_end, code_low - data_end, MemType_CodeMutable, Perm_Rw)) {
            memset((u8 *)data_end, 0, code_low - data_end);
            nx2_big_spare(data_end, code_low - data_end);
            data_end = code_low;
            ((Mark *)block_at)->size = data_end - block_at;
        } else {
            nx2_log("[spare] the %u MB the modules don't take were not handed over (%x): they stay as they are\n", (code_low - data_end) >> 20, (u64)rc);
        }
    }
    nx2_log("[spare] of the process's own spare code pages: %u MB are the loader's memory for large pieces, %u MB are for the game's modules in place\n",
            (data_end - block_at) >> 20, need >> 20);
}

int nx2_spare_place(const u8 *image, u64 image_size, u64 ro_at, u64 data_at, u64 bss_size, u64 *at) {
    bss_size = (bss_size + PAGE - 1) & ~(PAGE - 1);
    const u64 total = image_size + bss_size;
    if (!code_ok || !image_size || ((image_size | ro_at | data_at) & (PAGE - 1)) || !ro_at || ro_at > data_at || data_at > image_size || !bss_size) {
        nx2_log("[spare] a module of a shape that can't be put in place (%x bytes, read-only data at %x, data at %x)\n", image_size, ro_at, data_at);
        return -1;
    }
    if (!code_next || total > code_top - code_next) {
        nx2_log("[spare] no place left for a module of %u KB: %u KB of the pages kept for the modules are free\n", total >> 10,
                code_next ? (code_top - code_next) >> 10 : 0);
        return -1;
    }
    const u64 dest = code_next;
    Result rc = 0;
    for (u64 done = 0; done < data_at; done += CHUNK) {
        const u64 n = data_at - done < CHUNK ? data_at - done : CHUNK;
        if (R_FAILED(rc = ro_write(dest + done, image + done, n))) {
            nx2_log("[spare] the loader service did not write %x bytes at %p (%x)\n", n, dest + done, (u64)rc);
            return -1;
        }
    }
    rc = ro_protect(dest, ro_at, Perm_Rx);
    if (R_SUCCEEDED(rc) && data_at > ro_at) rc = ro_protect(dest + ro_at, data_at - ro_at, Perm_R);
    if (R_SUCCEEDED(rc)) rc = ro_protect(dest + data_at, total - data_at, Perm_Rw);
    if (R_FAILED(rc) || !is_now(dest, ro_at, MemType_CodeStatic, Perm_Rx) || !is_now(dest + data_at, total - data_at, MemType_CodeMutable, Perm_Rw)) {
        nx2_log("[spare] the module's pages at %p were not given their access (%x)\n", dest, (u64)rc);
        return -1;
    }
    if (memcmp((const void *)dest, image, PAGE) || memcmp((const void *)(dest + data_at - PAGE), image + data_at - PAGE, PAGE)) {
        nx2_log("[spare] the module's pages at %p do not hold what was written\n", dest);
        return -1;
    }
    memcpy((u8 *)dest + data_at, image + data_at, image_size - data_at);
    memset((u8 *)dest + image_size, 0, bss_size);
    code_next = dest + total;
    *at = dest;
    return 0;
}
#else
int nx2_spare_has(const void *p) {
    (void)p;
    return 0;
}
int nx2_spare_placed(unsigned long long at) {
    (void)at;
    return 0;
}
void nx2_spare_tried(void) {}
#endif
