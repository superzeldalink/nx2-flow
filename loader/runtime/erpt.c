// A look at the console's own error reports (<folder>/erpt): on a Switch 2 a fault ends the program at once and nothing of it
// reaches the program (no exception is handed to it), but the system writes a report of every program it closes "because of an
// error", with where it was (the registers, the callers). This asks the reports' service for its list and copies the reports to
// <folder>/reports/, for tools/bench to read. It only reads: nothing of the system's is changed or removed.
// (Whether a homebrew program is let open the service at all is the first thing this says.)
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>
#include <switch.h>

#include "nx2.h"

// The console's own record of a program it closed for an error between two moments, in words: what tells a run that ended in a
// fault from one the user closed, when neither left a word (log.c). Of the newest reports, the newest one of a program's fault
// (their codes begin 2168-) written from `from` to `to_time` (the console's clock, seconds; 0: no bound); its time, which the
// list has, and its code, the first thing in a report. And <folder>/report.txt: that report's fields by name, and the values of
// those that say where the program was (erpt_fields.c: never one with anything of the console's owner or network in its name);
// the report itself is copied nowhere.
// 1: there is one, and `to` says which; 0: none; -1: the reports can't be asked.
#ifdef __SWITCH2__
// The files the console attached to a report (a Switch 2's report of a fault says NxdmpIsAttached, SyslogIsAttached): each one's
// place in the list, name and size into report.txt, and each whose name hasn't "log" in it (the system's own logs, which may
// have anything of the console in them, are only named) copied to <folder>/report-<name>.dat, 31 MB of it at most: a crash
// dump would say where the program was. The service's list is read as it comes, whatever its layout: an entry is wherever the
// report's own id is, the attachment's id the 16 bytes after it, its name the first word after those (the entry's bytes are
// written too, to see the layout by).
// (one way of asking for the list, on a manager of its own: a service of the console's closes a session it is sent a command it
// doesn't know, or the arguments of which don't fit (0xf601 to all that follows on it, 2026-12-11), so each way gets a new one.
// Only the two commands that list attachments are asked: the manager's others delete reports.)
static Result list_way(Service *session, int way, const u8 *report_id, u8 *buf, u32 size, u32 *count) {
    Service m;
    Result rc = serviceDispatch(session, 1, .out_num_objects = 1, .out_objects = &m);
    if (R_FAILED(rc)) return rc;
    struct {
        u8 id[16];
    } in;
    memcpy(in.id, report_id, 16);
    memset(buf, 0, size);
    *count = 0;
    const u32 alias = SfBufferAttr_HipcMapAlias | SfBufferAttr_Out, autos = SfBufferAttr_HipcAutoSelect | SfBufferAttr_Out;
    switch (way) {
    case 0: rc = serviceDispatchInOut(&m, 6, in, *count, .buffer_attrs = {alias}, .buffers = {{buf, size}}); break;
    case 1: rc = serviceDispatchInOut(&m, 6, in, *count, .buffer_attrs = {autos}, .buffers = {{buf, size}}); break;
    case 2: rc = serviceDispatchIn(&m, 6, in, .buffer_attrs = {alias}, .buffers = {{buf, size}}); break;
    case 3: rc = serviceDispatchIn(&m, 5, in, .buffer_attrs = {alias}, .buffers = {{buf, size}}); break;
    default: rc = serviceDispatchIn(&m, 5, in, .buffer_attrs = {autos}, .buffers = {{buf, size}}); break;
    }
    if (R_SUCCEEDED(rc) && way >= 2) *count = *(const u32 *)buf;
    serviceClose(&m);
    return rc;
}

// One attachment to <folder>/report-<name>.dat, 31 MB of it at most. Its opening by the attachment's id alone (as on a Switch
// before 20.0.0) closed the session (0xf601, 2026-12-11); the list no longer holds the report's id in its entries, so it may want
// both: three ways of opening, then two of reading, each try on sessions of its own (a way the service doesn't take closes the
// session). Its size isn't asked (a command that may have changed as well): read until nothing comes.
static void copy_attachment(const u8 *id, const u8 *report_id, const char *name, FILE *out) {
    char file[64];
    unsigned n = 0;
    for (const char *c = "report-"; *c; c++) file[n++] = *c;
    for (unsigned k = 0; name[k] && n < 48; k++)
        file[n++] = (name[k] >= 'a' && name[k] <= 'z') || (name[k] >= 'A' && name[k] <= 'Z') || (name[k] >= '0' && name[k] <= '9') ? name[k] : '_';
    for (const char *c = ".dat"; *c; c++) file[n++] = *c;
    file[n] = 0;
    static const char *const opens[] = {"the report's id, then the attachment's", "the attachment's id, then the report's", "the attachment's id alone"};
    static u8 chunk[0x10000];
    for (int how = 0; how < 3; how++) {
        for (int way = 0; way < 2; way++) {
            Service s, att;
            Result rc = smGetService(&s, "erpt:r");
            if (R_FAILED(rc)) {
                fprintf(out, "  the reports' service: %x\n", rc);
                return;
            }
            rc = serviceDispatch(&s, 2, .out_num_objects = 1, .out_objects = &att);
            if (R_FAILED(rc)) {
                fprintf(out, "  the attachment service: %x\n", rc);
                serviceClose(&s);
                return;
            }
            struct {
                u8 a[16], b[16];
            } two;
            struct {
                u8 a[16];
            } one;
            memcpy(two.a, how ? id : report_id, 16);
            memcpy(two.b, how ? report_id : id, 16);
            memcpy(one.a, id, 16);
            rc = how < 2 ? serviceDispatchIn(&att, 0, two) : serviceDispatchIn(&att, 0, one);
            s64 done = 0;
            Result r3 = rc;
            if (R_SUCCEEDED(rc)) {
                FILE *f = fopen(NX2_F(file), "wb");
                while (f && done < (31 << 20)) {
                    u32 got = 0;
                    r3 = way ? serviceDispatchOut(&att, 1, got, .buffer_attrs = {SfBufferAttr_HipcAutoSelect | SfBufferAttr_Out}, .buffers = {{chunk, sizeof chunk}})
                             : serviceDispatchOut(&att, 1, got, .buffer_attrs = {SfBufferAttr_HipcMapAlias | SfBufferAttr_Out}, .buffers = {{chunk, sizeof chunk}});
                    if (R_FAILED(r3) || !got) break;
                    fwrite(chunk, 1, got, f);
                    done += got;
                }
                if (f) fclose(f);
                serviceDispatch(&att, 4);
            }
            fprintf(out, "  opened by %s: %x", opens[how], rc);
            if (R_SUCCEEDED(rc))
                fprintf(out, "; read into %s: %lld bytes to <folder>/%s (the last read: %x)", way ? "a buffer the service chooses" : "a mapped buffer",
                        (long long)done, file, r3);
            fputc('\n', out);
            serviceClose(&att);
            serviceClose(&s);
            if (done > 0) return;
            if (R_FAILED(rc)) break;  // (not opened so: the next way of opening)
        }
    }
}

static void attachments(Service *session, Service *mgr, const u8 *report_id, FILE *out) {
    (void)mgr;
    static u8 buf[0x1000];
    static const char *const ways[] = {"6, a count and a mapped buffer", "6, a count and a buffer the service chooses", "6, a mapped buffer",
                                       "5, a mapped buffer", "5, a buffer the service chooses"};
    u32 count = 0;
    int how = -1;
    static const int order[] = {1, 0, 2, 3, 4};  // (1: the way the console took, 2026-12-11)
    for (int k = 0; k < 5 && how < 0; k++) {
        const int way = order[k];
        const Result rc = list_way(session, way, report_id, buf, sizeof buf, &count);
        fprintf(out, "attachments: the list asked by command %s: %x\n", ways[way], rc);
        if (R_SUCCEEDED(rc)) how = way;
    }
    if (how < 0) return;
    fprintf(out, "attachments: %u\n", count);
    // (the list as the console gave it, 2026-12-11: entries of 0x3c bytes, each the attachment's id (16 bytes), two words (0, 2),
    // its size (a word), its name (32 bytes): "syslog.bin.lz4" of 50711 bytes, "nxdmp.gz" of 33946)
    enum { ENTRY = 0x3c };
    for (u32 k = 0; k < count && k < 8 && (k + 1) * ENTRY <= sizeof buf; k++) {
        const u8 *e = buf + k * ENTRY;
        char name[33] = {0};
        memcpy(name, e + 0x1c, 32);
        for (int i = 0; i < 32 && name[i]; i++)
            if (name[i] < 0x21 || name[i] > 0x7e) name[i] = '?';
        u32 length;
        memcpy(&length, e + 0x18, 4);
        fprintf(out, "attachment %u: \"%s\", %u bytes:", (unsigned)k + 1, name, length);
        for (unsigned i = 0; i < 0x1c; i++) fprintf(out, "%s%02x", i % 4 ? "" : " ", e[i]);
        fputc('\n', out);
        int log = 0;
        for (unsigned i = 0; name[i] && name[i + 1] && name[i + 2]; i++)
            if ((name[i] | 32) == 'l' && (name[i + 1] | 32) == 'o' && (name[i + 2] | 32) == 'g') log = 1;
        // (the crash dump came whole on 2026-12-11, and is encrypted for Nintendo (findings.md): no longer copied; a log never is)
        (void)copy_attachment;
        fprintf(out, log ? "  a log: not copied\n" : "  not copied (a crash dump is encrypted: findings.md)\n");
    }
}

int nx2_erpt_last(char *to, size_t size, s64 from, s64 to_time) {
    Service r, mgr;
    int found = -1;
    if (size) to[0] = 0;
    if (R_FAILED(smGetService(&r, "erpt:r"))) return -1;
    if (R_FAILED(serviceDispatch(&r, 1, .out_num_objects = 1, .out_objects = &mgr))) {
        serviceClose(&r);
        return -1;
    }
    static u8 list[0x15E8];
    const u32 type = 2;
    if (R_SUCCEEDED(serviceDispatchIn(&mgr, 0, type, .buffer_attrs = {SfBufferAttr_HipcMapAlias | SfBufferAttr_Out}, .buffers = {{list, sizeof list}}))) {
        const u32 count = *(const u32 *)list;
        found = 0;
        for (u32 k = 0; k < count && k < 12 && !to[0]; k++) {
            s64 when = 0;  // (when the report was written, by the clock the user sets: the newest come first)
            memcpy(&when, list + 8 + k * 0x70 + 0x40, 8);
            if (from && when < from - 5) break;
            if (to_time && when > to_time + 90) continue;
            Service rep;
            if (R_FAILED(serviceDispatch(&r, 0, .out_num_objects = 1, .out_objects = &rep))) break;
            struct {
                u8 id[20];
            } in;
            memcpy(in.id, list + 8 + k * 0x70 + 4, 20);
            static u8 head[0x10000];
            u32 got = 0;
            if (R_SUCCEEDED(serviceDispatchIn(&rep, 0, in)) &&
                R_SUCCEEDED(serviceDispatchOut(&rep, 1, got, .buffer_attrs = {SfBufferAttr_HipcMapAlias | SfBufferAttr_Out}, .buffers = {{head, sizeof head}}))) {
                // (A report of a program that had lived for less time than this run lasted is another run's: each game's run is the
                // same program, Civ VII's, in the console's reports. The time a report is written can come minutes after the fault
                // (Bananza's of 19:05 fell in OoT's run of 19:08-19:12 and was taken for it, 2026-12-11). The program's life counts
                // its time in the menus before the game, so it is longer than the run, never shorter: 30 s of the clocks' slack.)
                int nx2_report_uint(const unsigned char *b, unsigned n, const char *want, unsigned long long *out);
                unsigned long long alive = 0;
                const s64 lasted = from && to_time > from ? to_time - from : 0;
                if (lasted && nx2_report_uint(head, got, "ApplicationAliveTime", &alive) && (s64)alive + 30 < lasted) got = 0;
                for (u32 at = 0; at + 24 < got; at++) {
                    if (memcmp(head + at, "ErrorCode", 9) || (head[at + 9] & 0xE0) != 0xA0) continue;
                    const u32 len = head[at + 9] & 31;
                    char code[32] = {0};
                    memcpy(code, head + at + 10, len < 31 ? len : 31);
                    if (strncmp(code, "2168-", 5)) break;
                    const char *what = !strcmp(code, "2168-0000") ? "an instruction the processor doesn't know" : !strcmp(code, "2168-0001") ? "a jump to a place with no code (instruction abort)"
                                     : !strcmp(code, "2168-0002") ? "memory read or written where there is none (data abort)" : !strcmp(code, "2168-0003") ? "a misaligned access"
                                     : !strcmp(code, "2168-0006") ? "the program ended itself (a break)" : !strcmp(code, "2168-0008") ? "a system call the kernel didn't allow"
                                     : "a fault";
                    snprintf(to, size, "error %s: %s", code, what);
                    found = 1;
                    int nx2_report_fields(const unsigned char *b, unsigned n, FILE *f);
                    FILE *out = fopen(NX2_F("report.txt"), "w");
                    if (out) {
                        fprintf(out, "The console's own report of the fault that ended the run before (error %s, %u bytes, written at %lld by the "
                                     "console's clock): the values of its fields that say where the program was, all its fields by name, the files attached to it\n",
                                code, got, (long long)when);
                        nx2_report_fields(head, got, out);
                        attachments(&r, &mgr, list + 8 + k * 0x70 + 4, out);
                        fclose(out);
                    }
                    break;
                }
            }
            serviceDispatch(&rep, 4);
            serviceClose(&rep);
        }
    }
    serviceClose(&mgr);
    serviceClose(&r);
    return found;
}
#endif

void nx2_erpt_look(void) {
    static const char *const names[] = {"erpt:r", "erpt:c", "fatal:u"};  // (the other two: only to know what is open to this program)
    Service s[3];
    Result rc[3];
    for (int k = 0; k < 3; k++) {
        rc[k] = smGetService(&s[k], names[k]);
        nx2_log("[erpt] the service %s: %s (%x)\n", names[k], R_SUCCEEDED(rc[k]) ? "opened" : "not opened", (u64)rc[k]);
        if (k && R_SUCCEEDED(rc[k])) serviceClose(&s[k]);
    }
    nx2_log_flush();
    if (R_FAILED(rc[0])) return;
    Service mgr;
    Result r = serviceDispatch(&s[0], 1, .out_num_objects = 1, .out_objects = &mgr);
    nx2_log("[erpt] its manager: %x\n", (u64)r);
    if (R_FAILED(r)) return;
    static u8 list[0x4000];
    static const u32 sizes[] = {0x15E8, 0x15E0, 0x15E4, 0x2000, 0x4000};  // (the list's size is checked by the service: a Switch's first)
    u32 size = 0;
    for (unsigned k = 0; k < sizeof sizes / sizeof *sizes; k++) {
        const u32 type = 2;  // (any kind)
        memset(list, 0, sizeof list);
        r = serviceDispatchIn(&mgr, 0, type, .buffer_attrs = {SfBufferAttr_HipcMapAlias | SfBufferAttr_Out}, .buffers = {{list, sizes[k]}});
        nx2_log("[erpt] the list, asked with %x bytes: %x\n", (u64)sizes[k], (u64)r);
        if (R_SUCCEEDED(r)) {
            size = sizes[k];
            break;
        }
    }
    nx2_log_flush();
    if (!size) return;
    mkdir(NX2_F("reports"), 0777);
    FILE *f = fopen(NX2_F("reports/list.bin"), "wb");
    if (f) fwrite(list, 1, size, f), fclose(f);
    const u32 count = *(const u32 *)list;
    nx2_log("[erpt] %u reports in the list\n", (u64)count);
    static u8 buf[0x10000];
    for (u32 k = 0; k < count && k < 50; k++) {
        const u8 *info = list + 8 + k * 0x70;
        Service rep;
        r = serviceDispatch(&s[0], 0, .out_num_objects = 1, .out_objects = &rep);
        if (R_FAILED(r)) {
            nx2_log("[erpt] report %u: not made (%x)\n", (u64)k, (u64)r);
            break;
        }
        struct {
            u8 id[20];
        } in;
        memcpy(in.id, info + 4, 20);
        r = serviceDispatchIn(&rep, 0, in);
        s64 length = 0;
        const Result r2 = R_SUCCEEDED(r) ? serviceDispatchOut(&rep, 5, length) : r;
        nx2_log("[erpt] report %u: opened %x, its size %x: %d bytes\n", (u64)k, (u64)r, (u64)r2, length);
        if (R_SUCCEEDED(r)) {
            char name[64];
            snprintf(name, sizeof name, NX2_F("reports/%02u.bin"), (unsigned)k);
            f = fopen(name, "wb");
            for (s64 done = 0; f && done < 0x100000;) {
                u32 got = 0;
                const Result r3 = serviceDispatchOut(&rep, 1, got, .buffer_attrs = {SfBufferAttr_HipcMapAlias | SfBufferAttr_Out}, .buffers = {{buf, sizeof buf}});
                if (R_FAILED(r3) || !got) break;
                fwrite(buf, 1, got, f);
                done += got;
            }
            if (f) fclose(f);
            serviceDispatch(&rep, 4);
        }
        serviceClose(&rep);
    }
    serviceClose(&mgr);
    serviceClose(&s[0]);
    nx2_log_flush();
}
