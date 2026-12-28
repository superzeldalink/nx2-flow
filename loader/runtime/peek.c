// What a game had just opened and compared when it ended itself (with <folder>/debug).
//
// A game that ends with nn::diag's abort at its start says in the log only which calls it made: a game opened a file of its own,
// read its 0x527 bytes, compared two strings and ended (2162-0002; a report, 2026-11-26), and nothing said which file or which strings. With the long log on, the paths the game opens and the strings it compares are kept, the last few of each, and
// written to the log when it ends itself; every path it opens is logged as it opens it too.
//
// The calls run on the game's threads: no C library there (see log.c). nx2_peek_override runs as the modules are bound.
#include <stdio.h>
#include <string.h>
#include <switch.h>

#include "nx2.h"

enum { KEEP = 16, TEXT = 96 };

static struct {
    char a[TEXT], b[TEXT];
    s32 result;
} compared[KEEP];
static u32 compared_n;

static void copy(char *to, const char *from) {
    u32 k = 0;
    if (from)
        for (; k < TEXT - 1 && from[k]; k++) to[k] = (from[k] >= 32 && from[k] < 127) ? from[k] : '?';
    to[k] = 0;
}

static void *real(const char *name, void **cache) {
    if (!*cache) *cache = nx2_symbol(name);
    return *cache;
}

#define OPEN_FILE "_ZN2nn2fs8OpenFileEPNS0_10FileHandleEPKci"
#define STRCMP "strcmp"
#define ABORT "_ZN2nn4diag6detail9AbortImplEv"
#define QUERY_MEMORY "_ZN2nn2os15QueryMemoryInfoEPNS0_10MemoryInfoE"
#define READ_FILE "_ZN2nn2fs8ReadFileEPmNS0_10FileHandleElPvmRKNS0_10ReadOptionE"

static void *real_open, *real_abort, *real_query, *real_read;
static int dump_next;  // (a HeapDef file was just opened: what is read from it next is written to the log, in hex)

typedef struct {
    u64 available, used, heap, heap_allocated, program, stacks;
    s32 threads;
} memory_info;
static void query_memory(memory_info *info) {  // (what the game is told of memory, as nn::os sums it up)
    void (*f)(memory_info *) = real(QUERY_MEMORY, &real_query);
    if (f) f(info);
    static u64 said;  // (Unreal asks several times a picture: said when it has moved)
    const u64 step = info ? info->used >> 23 : 0;
    if (info && (!nx2_sbmem_watched || __atomic_exchange_n(&said, step, __ATOMIC_RELAXED) != step))
        nx2_log("[peek] nn::os::QueryMemoryInfo: available %u MB, used %u MB, heap %u MB (%u MB of it given out), program %u MB, stacks %u KB, %u threads\n",
                info->available >> 20, info->used >> 20, info->heap >> 20, info->heap_allocated >> 20, info->program >> 20, info->stacks >> 10,
                (u64)info->threads);
}

static u32 open_file(void *handle, const char *path, int mode) {
    char p[TEXT];
    copy(p, path);
    u32 (*f)(void *, const char *, int) = real(OPEN_FILE, &real_open);
    const u32 rc = f ? f(handle, path, mode) : 0x202;
    nx2_log("[peek] nn::fs::OpenFile \"%s\" (mode %u): %x\n", p, (u64)mode, (u64)rc);
    for (const char *c = p; *c; c++)
        if (c[0] == 'H' && c[1] == 'e' && c[2] == 'a' && c[3] == 'p' && c[4] == 'D' && c[5] == 'e' && c[6] == 'f') dump_next = 1;
    return rc;
}

// (The file as the game read it, so that it can be decoded off the console: up to 4 KB, 32 bytes a line.)
static u32 read_file(u64 *out, u64 handle, s64 offset, void *buf, u64 size, const void *option) {
    u32 (*f)(u64 *, u64, s64, void *, u64, const void *) = real(READ_FILE, &real_read);
    const u32 rc = f ? f(out, handle, offset, buf, size, option) : 0x202;
    if (dump_next && !rc && buf) {
        dump_next = 0;
        static const char hex[] = "0123456789abcdef";
        const u64 n = size < 4096 ? size : 4096;
        nx2_log("[peek] read %u bytes at %x of it; the file follows, in hex:\n", size, (u64)offset);
        for (u64 at = 0; at < n; at += 32) {
            char line[80];
            u32 len = 0;
            for (u64 k = at; k < n && k < at + 32; k++) line[len++] = hex[((const u8 *)buf)[k] >> 4], line[len++] = hex[((const u8 *)buf)[k] & 15];
            line[len] = 0;
            nx2_log("[hex] %s\n", line);
        }
    }
    return rc;
}

static int compare(const char *a, const char *b) {
    int r = 0;
    if (a && b) {  // (as strcmp: no call, so the game's threads go on without the C library)
        const unsigned char *x = (const unsigned char *)a, *y = (const unsigned char *)b;
        while (*x && *x == *y) x++, y++;
        r = (int)*x - (int)*y;
    }
    const u32 at = __atomic_fetch_add(&compared_n, 1, __ATOMIC_RELAXED) % KEEP;
    copy(compared[at].a, a);
    copy(compared[at].b, b);
    compared[at].result = r;
    return r;
}

static void abort_impl(void) {
    const u32 n = __atomic_load_n(&compared_n, __ATOMIC_RELAXED);
    nx2_log("[peek] the game ends itself; the last strings it compared (of %u), the newest last:\n", (u64)n);
    for (u32 k = n > KEEP ? n - KEEP : 0; k < n; k++)
        nx2_log("[peek]   \"%s\" with \"%s\": %s\n", compared[k % KEEP].a, compared[k % KEEP].b, compared[k % KEEP].result ? "DIFFERENT" : "the same");
    void (*f)(void) = real(ABORT, &real_abort);
    if (f) f();
    nx2_exit();
}

// <folder>/opens (without <folder>/debug): of the files the game opens, only those it is refused are said, with their path, and
// those whose path holds the word in the file (an empty file: none). Every fifty looks one line says how many files were opened,
// the last one's path, and how much was read of the game's files off the card: a game that stays at a loading screen says so
// whether it still opens and reads, or waits for something else. (A game stayed black after a save was loaded, 2026-12-10: its
// player's heap was made and ended within seconds, and nothing in the log said whether a file had been refused it.)
#define ENTRY_TYPE "_ZN2nn2fs12GetEntryTypeEPNS0_18DirectoryEntryTypeEPKc"
enum { PATH = 200 };
static void *real_entry;
static int opens_on;
static char opens_word[32];
static u32 opens_n, opens_refused, entries_refused, opens_word_said, opens_said_at;
static char opens_last[PATH];
u64 nx2_rom_reads, nx2_rom_kb, nx2_rom_ms;  // (game.c: the reads of the game's own files, counted there)

static void copy_path(char *to, const char *from) {
    u32 k = 0;
    if (from)
        for (; k < PATH - 1 && from[k]; k++) to[k] = (from[k] >= 32 && from[k] < 127) ? from[k] : '?';
    to[k] = 0;
}
static int holds(const char *path, const char *word) {
    if (!path || !word[0]) return 0;
    for (const char *p = path; *p; p++) {
        u32 k = 0;
        while (word[k] && p[k] == word[k]) k++;
        if (!word[k]) return 1;
    }
    return 0;
}
static u32 open_file_quiet(void *handle, const char *path, int mode) {
    u32 (*f)(void *, const char *, int) = real(OPEN_FILE, &real_open);
    const u32 rc = f ? f(handle, path, mode) : 0x202;
    const u32 n = __atomic_add_fetch(&opens_n, 1, __ATOMIC_RELAXED);
    copy_path(opens_last, path);  // (two threads at once may mix two paths here: it is only for the line of every fifty looks)
    if (rc) {
        if (__atomic_add_fetch(&opens_refused, 1, __ATOMIC_RELAXED) <= 400) {
            char p[PATH];
            copy_path(p, path);
            nx2_log("[opens] nn::fs::OpenFile \"%s\" (mode %u) is refused: %x (the game's open number %u)\n", p, (u64)mode, (u64)rc, (u64)n);
        }
    } else if (holds(path, opens_word) && __atomic_add_fetch(&opens_word_said, 1, __ATOMIC_RELAXED) <= 200) {
        char p[PATH];
        copy_path(p, path);
        nx2_log("[opens] nn::fs::OpenFile \"%s\" (mode %u): opened (the game's open number %u)\n", p, (u64)mode, (u64)n);
    }
    return rc;
}
static u32 entry_type_quiet(void *type, const char *path) {
    u32 (*f)(void *, const char *) = real(ENTRY_TYPE, &real_entry);
    const u32 rc = f ? f(type, path) : 0x202;
    if (rc && __atomic_add_fetch(&entries_refused, 1, __ATOMIC_RELAXED) <= 200) {
        char p[PATH];
        copy_path(p, path);
        nx2_log("[opens] nn::fs::GetEntryType \"%s\" is refused: %x\n", p, (u64)rc);
    }
    return rc;
}
void nx2_opens_say(int look) {  // (loader.c's watch thread, every fifty looks)
    if (!opens_on) return;
    const u32 n = __atomic_load_n(&opens_n, __ATOMIC_RELAXED);
    char p[PATH];
    copy_path(p, opens_last);
    nx2_log("[opens] look %d: %u files opened so far (%u since the last such line), %u refused, %u asked of and not there; the last opened: \"%s\"\n",
            (s64)look, (u64)n, (u64)(n - opens_said_at), (u64)__atomic_load_n(&opens_refused, __ATOMIC_RELAXED),
            (u64)__atomic_load_n(&entries_refused, __ATOMIC_RELAXED), p);
    nx2_log("[opens] look %d: of the game's own files, %u reads off the card so far, %u MB, %u s spent in them\n", (s64)look,
            __atomic_load_n(&nx2_rom_reads, __ATOMIC_RELAXED), __atomic_load_n(&nx2_rom_kb, __ATOMIC_RELAXED) >> 10,
            __atomic_load_n(&nx2_rom_ms, __ATOMIC_RELAXED) / 1000);
    opens_said_at = n;
}

void *nx2_peek_override(const char *name) {
    static int looked;
    if (!looked) {  // (as the modules are bound, on the port's own thread: the C library may be used here)
        looked = 1;
        FILE *f = fopen(NX2_F("opens"), "rb");
        if (f) {
            size_t got = fread(opens_word, 1, sizeof opens_word - 1, f);
            while (got && (opens_word[got - 1] == 10 || opens_word[got - 1] == 13 || opens_word[got - 1] == ' ')) got--;
            opens_word[got] = 0;
            fclose(f);
            opens_on = 1;
            nx2_log("[opens] <folder>/opens is there: the files the game is refused are said, and those with \"%s\" in their path\n", opens_word);
        }
    }
    if (!nx2_debug) {
        if (!opens_on) return NULL;
        if (!strcmp(name, OPEN_FILE)) return open_file_quiet;
        if (!strcmp(name, ENTRY_TYPE)) return entry_type_quiet;
        return NULL;
    }
    if (!strcmp(name, OPEN_FILE)) return open_file;
    if (!strcmp(name, STRCMP)) return compare;
    if (!strcmp(name, ABORT)) return abort_impl;
    if (!strcmp(name, QUERY_MEMORY)) return query_memory;
    if (!strcmp(name, READ_FILE)) return read_file;
    return NULL;
}
