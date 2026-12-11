// The fields of one of the console's own error reports (erpt.c), written as words: every field's name, and the value of those whose
// names say where a program was when it was closed (registers, addresses, threads, modules, the fault). A report is MessagePack:
// field names (strings) each followed by its value. Only the values of the fields named in telling() are written: a report has
// the console's serial number, its network, its settings among its ~400 fields, and none of those is.
// Plain C over a buffer, with no system calls: tools/bench builds it on the PC to try it (erpt_fields_test.c).
#include <stdint.h>
#include <stdio.h>
#include <string.h>

enum { K_NIL, K_BOOL, K_UINT, K_INT, K_FLOAT, K_STR, K_BIN, K_ARRAY, K_MAP, K_EXT };
typedef struct {
    const unsigned char *b;
    unsigned n, at;
} rd;
typedef struct {
    int kind;
    uint64_t u;
    int64_t i;
    double d;
    const unsigned char *p;
    unsigned len;
} item;

static uint64_t be(const unsigned char *p, int k) {
    uint64_t v = 0;
    for (int i = 0; i < k; i++) v = v << 8 | p[i];
    return v;
}

// (one item's head: its kind and, for a string or bytes, where they are; for an array or a map, how many items follow)
static int head(rd *r, item *it) {
    memset(it, 0, sizeof *it);
    if (r->at >= r->n) return 0;
    const unsigned c = r->b[r->at++];
    unsigned k = 0;
    if (c <= 0x7f) return it->kind = K_UINT, it->u = c, 1;
    if (c >= 0xe0) return it->kind = K_INT, it->i = (int8_t)c, 1;
    if ((c & 0xf0) == 0x80) return it->kind = K_MAP, it->len = c & 15, 1;
    if ((c & 0xf0) == 0x90) return it->kind = K_ARRAY, it->len = c & 15, 1;
    if ((c & 0xe0) == 0xa0) {
        it->kind = K_STR, it->len = c & 31;
        goto data;
    }
    switch (c) {
    case 0xc0: return it->kind = K_NIL, 1;
    case 0xc2:
    case 0xc3: return it->kind = K_BOOL, it->u = c & 1, 1;
    case 0xc4:
    case 0xc5:
    case 0xc6:
    case 0xd9:
    case 0xda:
    case 0xdb:
        k = 1u << (c >= 0xd9 ? c - 0xd9 : c - 0xc4);
        if (r->at + k > r->n) return 0;
        it->kind = c >= 0xd9 ? K_STR : K_BIN, it->len = (unsigned)be(r->b + r->at, (int)k), r->at += k;
        goto data;
    case 0xca:
    case 0xcb: {
        k = c == 0xca ? 4 : 8;
        if (r->at + k > r->n) return 0;
        const uint64_t v = be(r->b + r->at, (int)k);
        r->at += k;
        it->kind = K_FLOAT;
        if (k == 4) {
            const uint32_t w = (uint32_t)v;
            float f;
            memcpy(&f, &w, 4);
            it->d = f;
        } else
            memcpy(&it->d, &v, 8);
        return 1;
    }
    case 0xcc:
    case 0xcd:
    case 0xce:
    case 0xcf:
        k = 1u << (c - 0xcc);
        if (r->at + k > r->n) return 0;
        it->kind = K_UINT, it->u = be(r->b + r->at, (int)k), r->at += k;
        return 1;
    case 0xd0:
    case 0xd1:
    case 0xd2:
    case 0xd3: {
        k = 1u << (c - 0xd0);
        if (r->at + k > r->n) return 0;
        const uint64_t v = be(r->b + r->at, (int)k);
        r->at += k;
        it->kind = K_INT, it->i = k == 8 ? (int64_t)v : (int64_t)(v << (64 - 8 * k)) >> (64 - 8 * k);
        return 1;
    }
    case 0xdc:
    case 0xdd:
    case 0xde:
    case 0xdf:
        k = c & 1 ? 4 : 2;
        if (r->at + k > r->n) return 0;
        it->kind = c >= 0xde ? K_MAP : K_ARRAY, it->len = (unsigned)be(r->b + r->at, (int)k), r->at += k;
        return 1;
    case 0xd4:
    case 0xd5:
    case 0xd6:
    case 0xd7:
    case 0xd8:
        it->kind = K_EXT, it->len = 1u + (1u << (c - 0xd4));
        goto data;
    case 0xc7:
    case 0xc8:
    case 0xc9:
        k = 1u << (c - 0xc7);
        if (r->at + k > r->n) return 0;
        it->kind = K_EXT, it->len = 1 + (unsigned)be(r->b + r->at, (int)k), r->at += k;
        goto data;
    default: return 0;
    }
data:
    if (it->len > r->n - r->at) return 0;
    it->p = r->b + r->at, r->at += it->len;
    return 1;
}

static int skip(rd *r, int depth) {
    item it;
    if (depth > 12 || !head(r, &it)) return 0;
    const unsigned items = it.kind == K_ARRAY ? it.len : it.kind == K_MAP ? 2 * it.len : 0;
    for (unsigned k = 0; k < items; k++)
        if (!skip(r, depth + 1)) return 0;
    return 1;
}

static int has(const char *name, unsigned len, const char *const *words) {
    for (; *words; words++) {
        const unsigned w = (unsigned)strlen(*words);
        for (unsigned at = 0; at + w <= len; at++)
            if (!memcmp(name + at, *words, w)) return 1;
    }
    return 0;
}

// (a field whose value is written: one of the names below, of the fault and the program's resources (a Switch 2's report of
// 2026-12-11 had these and 380 others, none with registers); or a name with one of the words after them, none of which that
// report had. Words in a name matched as parts of it let through others than meant (Pc in Pcie, Pctl): whole names only.)
static int telling(const char *name, unsigned len) {
    static const char *const names[] = {"CrashReportFlag", "ErrorCode", "ProgramId", "AbortFlag", "ApplicationAbortFlag", "CrashReportHash",
                                        "NxdmpIsAttached", "SyslogIsAttached", "GpuCrashDumpIsAttached", "AppletSyslogIsAttached",
                                        "OccurrenceTick", "ApplicationAliveTime", "AppletTotalActiveTime", "SystemPhysicalMemoryLimit",
                                        "SystemPhysicalMemoryPeak", "SystemThreadCountLimit", "SystemThreadCountPeak",
                                        "SystemEventCountLimit", "SystemEventCountPeak", "SystemTransferMemoryCountLimit",
                                        "SystemTransferMemoryCountPeak", "SystemSessionCountLimit", "SystemSessionCountPeak",
                                        "RunningApplicationId", "RunningApplicationVersion", "PerformanceMode", "PerformanceConfiguration",
                                        "ThrottlingType", "TemperatureSoc", "CurrentFanDuty", "AcpCrashReport", "OsVersion", 0};
    static const char *const words[] = {"Register", "Backtrace", "Exception", "StackTrace", "FaultAddress", "ProgramCounter", 0};
    for (const char *const *n = names; *n; n++)
        if (strlen(*n) == len && !memcmp(name, *n, len)) return 1;
    return has(name, len, words);
}

static void put(rd *r, FILE *f, int depth) {
    item it;
    if (depth > 12 || !head(r, &it)) {
        fputs("(?)", f);
        return;
    }
    switch (it.kind) {
    case K_NIL: fputs("nil", f); break;
    case K_BOOL: fputs(it.u ? "true" : "false", f); break;
    case K_UINT: fprintf(f, "%llx", (unsigned long long)it.u); break;
    case K_INT: fprintf(f, "%lld", (long long)it.i); break;
    case K_FLOAT: fprintf(f, "%g", it.d); break;
    case K_STR:
        fputc('"', f);
        for (unsigned k = 0; k < it.len && k < 120; k++) fputc(it.p[k] >= 32 && it.p[k] < 127 ? it.p[k] : '.', f);
        fputs(it.len > 120 ? "...\"" : "\"", f);
        break;
    case K_BIN:
        // (bytes in eights: as 64-bit words of this processor, low byte first; else bytes)
        fprintf(f, "%u bytes:", it.len);
        if (it.len % 8 == 0)
            for (unsigned k = 0; k < it.len && k < 8 * 96; k += 8) {
                uint64_t w;
                memcpy(&w, it.p + k, 8);
                fprintf(f, " %llx", (unsigned long long)w);
            }
        else
            for (unsigned k = 0; k < it.len && k < 512; k++) fprintf(f, " %02x", it.p[k]);
        break;
    case K_ARRAY:
        fputc('[', f);
        for (unsigned k = 0; k < it.len; k++) {
            if (k < 96) {
                if (k) fputc(' ', f);
                put(r, f, depth + 1);
            } else if (!skip(r, depth + 1))
                break;
        }
        fputs(it.len > 96 ? " ...]" : "]", f);
        break;
    case K_MAP:
        fputc('{', f);
        for (unsigned k = 0; k < it.len; k++) {
            if (k) fputs(", ", f);
            put(r, f, depth + 1);
            fputs(": ", f);
            put(r, f, depth + 1);
        }
        fputc('}', f);
        break;
    default: fprintf(f, "(%u bytes of another kind)", it.len); break;
    }
}

// (a field's name: a string of letters, digits and '_' that begins with a capital, at `at`)
static int name_at(const unsigned char *b, unsigned n, unsigned at, unsigned *from, unsigned *len) {
    unsigned k, o;
    if ((b[at] & 0xe0) == 0xa0)
        k = b[at] & 31, o = at + 1;
    else if (b[at] == 0xd9 && at + 1 < n)
        k = b[at + 1], o = at + 2;
    else
        return 0;
    if (k < 2 || k > 80 || o + k > n || b[o] < 'A' || b[o] > 'Z') return 0;
    for (unsigned i = 0; i < k; i++) {
        const unsigned char c = b[o + i];
        if (!((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '_')) return 0;
    }
    *from = o, *len = k;
    return 1;
}

// The value of the field of exactly that name, if it is a whole number of 0 or more: 1 and *out; else 0.
int nx2_report_uint(const unsigned char *b, unsigned n, const char *want, unsigned long long *out) {
    const unsigned wl = (unsigned)strlen(want);
    for (unsigned at = 0; at < n; at++) {
        unsigned from, len;
        if (!name_at(b, n, at, &from, &len) || len != wl || memcmp(b + from, want, wl)) continue;
        rd r = {b, n, from + len};
        item v;
        if (!head(&r, &v)) continue;
        if (v.kind == K_UINT) return *out = v.u, 1;
        if (v.kind == K_INT && v.i >= 0) return *out = (unsigned long long)v.i, 1;
    }
    return 0;
}

// Writes the report's fields to f; the number of fields found.
int nx2_report_fields(const unsigned char *b, unsigned n, FILE *f) {
    static char names[16384];
    unsigned used = 0, count = 0;
    for (unsigned at = 0; at < n;) {
        unsigned from, len;
        if (!name_at(b, n, at, &from, &len)) {
            at++;
            continue;
        }
        rd probe = {b, n, from + len};
        item v;
        rd look = probe;
        if (!head(&look, &v) || !skip(&probe, 0)) {
            at++;
            continue;
        }
        count++;
        if (used + len + 2 < sizeof names) {
            if (used) names[used++] = ' ';
            memcpy(names + used, b + from, len), used += len;
            names[used] = 0;
        }
        if (telling((const char *)b + from, len)) {
            rd r = {b, n, from + len};
            fprintf(f, "%.*s: ", (int)len, b + from);
            put(&r, f, 0);
            fputc('\n', f);
        }
        // (a map's fields are looked at one by one: its own head is passed, not the whole of it)
        at = v.kind == K_MAP ? look.at : probe.at;
    }
    fprintf(f, "its %u fields, by name: %s\n", count, used ? names : "(none)");
    return (int)count;
}
