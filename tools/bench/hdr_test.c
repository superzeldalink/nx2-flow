// From nx2-flow: cc -DNX2_LOADER -I loader/runtime tools/bench/hdr_test.c loader/runtime/hdr.c -o /tmp/hdr_test
// Run in a temporary directory. Each child starts with fresh per-game state.
#include <assert.h>
#include <stdbool.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>
#include "nx2.h"

int nx2_compat;
static unsigned requests, queries, vi2_reads, logged;
static u32 public_format, raw_format, query_error, raw_error, mode_error;
static u64 support = 3;
static int display, vi2;
static bool missing;

const char *nx2_file(const char *name) {
    assert(!strcmp(name, "nohdr"));
    return "game/nohdr";
}

void nx2_log(const char *fmt, ...) {
    if (strstr(fmt, "status result=")) logged++;
}

static u32 status(u8 *on, u32 *format, u16 *nits, const void *d) {
    assert(d == &display);
    queries++;
    if (query_error) return query_error;
    *on = *format = public_format;
    *nits = 450;
    return 0;
}

static const void *get(const void *d) {
    assert(d == &display);
    return &vi2;
}

static u32 mode(u64 *refresh, u64 *formats, u64 *refresh2, const void *d) {
    assert(d == &vi2);
    *refresh = *refresh2 = 3;
    *formats = support;
    return mode_error;
}

static u32 raw(u32 *format, u16 *nits, const void *d) {
    assert(d == &vi2);
    vi2_reads++;
    *format = raw_format;
    *nits = 450;
    return raw_error;
}

static void declare(const void *d, bool enabled) {
    assert(d == &display && enabled);
    requests++;
}

void *nx2_symbol(const char *name) {
    if (!strcmp(name, "query")) return status;
    if (strstr(name, "DefaultDisplay3Get")) return get;
    if (strstr(name, "SetDisplayHdrCapabilityPrivate")) return missing ? NULL : declare;
    if (strstr(name, "QueryDisplayModeCapability")) return mode;
    if (strstr(name, "QueryDisplayHdrStatus")) return raw;
    assert(false);
    return NULL;
}

static void run(int test) {
    switch (test) {
        case 1: support = 1; break;
        case 2: public_format = 1; break;
        case 3: raw_format = 1; break;
        case 4: mode_error = 1; break;
        case 5: raw_error = 1; break;
        case 6: query_error = 0x272; break;
        case 7: missing = true; break;
        case 8: nx2_compat = 1; break;
        case 9: case 10: {
            const char *file = test == 9 ? "game/nohdr" : "sdmc:/nx2-flow/nohdr";
            assert(mkdir("sdmc:", 0700) == 0 && mkdir("sdmc:/nx2-flow", 0700) == 0 && mkdir("game", 0700) == 0);
            FILE *f = fopen(file, "wx");
            assert(f && fclose(f) == 0);
            assert(!nx2_hdr_override("query"));
            assert(!unlink(file) && !rmdir("game") && !rmdir("sdmc:/nx2-flow") && !rmdir("sdmc:"));
            return;
        }
    }
    u32 (*query)(u8 *, u32 *, u16 *, const void *) = nx2_hdr_override("query");
    if (test == 7 || test == 8) {
        assert(!query);
        return;
    }
    assert(query);
    for (int i = 0; i < 12; i++) {
        u8 on = 9;
        u32 fmt = 9;
        u16 nits = 9;
        if (!test && i >= 8) public_format = raw_format = i < 10;
        assert(query(&on, &fmt, &nits, &display) == query_error);
        if (query_error) {
            assert(on == 9 && fmt == 9 && nits == 9 && requests == 0);
            query_error = 0;
        } else {
            assert(on == public_format && fmt == public_format && nits == 450);
        }
    }
    assert(queries == 12 && requests == (test == 0 || test == 6));
    if (!test) assert(logged == 6 && vi2_reads == 7);
}

int main(void) {
    for (int test = 0; test <= 10; test++) {
        pid_t pid = fork();
        assert(pid >= 0);
        if (!pid) {
            run(test);
            _exit(0);
        }
        int result;
        assert(waitpid(pid, &result, 0) == pid && WIFEXITED(result) && !WEXITSTATUS(result));
    }
    puts("11 HDR checks passed");
}
