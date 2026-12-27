// A table of heaps that fits, made here from what heaps.c measured, and put in place at the next start: two starts of a game on
// the console, and no PC between them. The rule is nx2-fit/fit.py's, to the KB (the same table from the same measurement: the PC's
// test of this file compares the two); what is said there of why is not said again here.
//
// Why here. A game that cuts its heap by a table (HeapDef) made for a console with more memory runs short of mappings beside its
// heap, and says so itself: a mapping is refused. How much it was short of is known then (the stretch its table keeps apart from
// its heap, less what it had mapped of it), and heaps.c knows what each heap could lose. So, from the first refusal on, a table
// that takes that much from the heaps, each the same part of what it could lose, is kept beside the measurement
// (<folder>/fit-next.zs, fit-next.txt), and the next start puts it in the game's mods folder with the figure the game is told of
// (<folder>/told) lowered by as much.
//
// The way back is automatic. The table before is kept (fit-before.zs, and in fit-state.txt what the game was told). A fitted table
// is "tried" until a run with it has gone on 20 seconds longer than the measured run did (three minutes at the most). If the game
// ends itself before that without having been refused a mapping (a heap too small for it: the fit's doing), or three starts in a
// row don't get there, the next start puts the table before back and fits no more (fit-state.txt says "reverted"; delete it to
// let it try again). If it ends itself after a refused mapping, it is short of the same thing as before and no worse off: the
// table has held, and what that run measured is fitted next. A table that held is the ground for the next fit.
// A table or a figure changed by hand while one is on trial ends the trial: nothing is taken back over what was put there by hand.
// With allocation measurements, an unsatisfied request inside a heap can instead move memory between heaps at the same total.
// <folder>/nofit: none of this. <folder>/noheaps: nothing is measured, so nothing is fitted either.
#include <dirent.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

#include <switch.h>

#include "nx2.h"

// ---------------------------------------------------------------- the rule (nx2-fit/fit.py's fit(), as it is there)
enum { ROWS = 256 };
typedef struct {
    const char *name, *parent;  // (in the table: its name, and its parent's or "")
    s64 kb;                     // (its size in the table, KB; has_size: there is one, a 32-bit integer, at size_at)
    u32 has_size, size_at;
    u32 in_tree, kept, steady, full, done, done2;  // (kept: why it is left as it is, 0 if it isn't)
    s64 spare, size, kids, room;                   // (bytes; room: KB)
    const char *under;                             // (the name of the heap it hangs from in the tree as measured)
    s64 all_kb, new_kb;                            // (with all it could lose taken; and as decided)
} Row;
static Row rows[ROWS];
static u32 nrows;
static const char *root_name;
static u32 tbl32(const u8 *p) { return p[0] | p[1] << 8 | p[2] << 16 | (u32)p[3] << 24; }
static const char *tbl_text(const u8 *b, u64 size, u64 table, u32 index) {
    if (table + 4 > size || b[table] != 0xC2) return NULL;
    const u32 n = tbl32(b + table) >> 8;
    if (index >= n || table + 8 + 4ull * index > size) return NULL;
    const u64 at = table + tbl32(b + table + 4 + 4 * index);
    if (at >= size || !memchr(b + at, 0, size - at)) return NULL;
    return (const char *)b + at;
}
// (a BYML dictionary's entries: how many, or -1 if it isn't one)
static s64 tbl_dict(const u8 *b, u64 size, u64 at) {
    if (at + 4 > size || b[at] != 0xC1) return -1;
    const u32 n = tbl32(b + at) >> 8;
    return at + 4 + 8ull * n <= size ? (s64)n : -1;
}
static int table_read(const u8 *b, u64 size) {
    nrows = 0;
    if (size < 16 || b[0] != 'Y' || b[1] != 'B') return 0;
    const u64 keys = tbl32(b + 4), texts = tbl32(b + 8), root = tbl32(b + 12);
    u64 heaps = 0;
    const s64 top = tbl_dict(b, size, root);
    for (s64 k = 0; k < top; k++) {
        const u8 *e = b + root + 4 + 8 * k;
        const char *key = tbl_text(b, size, keys, tbl32(e) & 0xFFFFFF);
        if (key && !strcmp(key, "Heaps") && !heaps) heaps = tbl32(e + 4);
    }
    const s64 n = heaps ? tbl_dict(b, size, heaps) : -1;
    if (n < 0 || n > ROWS) return 0;
    for (s64 k = 0; k < n; k++) {
        const u8 *e = b + heaps + 4 + 8 * k;
        Row *r = &rows[nrows];
        memset(r, 0, sizeof *r);
        r->name = tbl_text(b, size, keys, tbl32(e) & 0xFFFFFF), r->parent = "";
        const u64 in = tbl32(e + 4);
        const s64 fields = tbl_dict(b, size, in);
        if (!r->name || fields < 0) return 0;
        for (s64 j = 0; j < fields; j++) {
            const u8 *f = b + in + 4 + 8 * j;
            const char *key = tbl_text(b, size, keys, tbl32(f) & 0xFFFFFF);
            if (!key) return 0;
            if (!strcmp(key, "Size") && f[3] == 0xD1) r->kb = (s32)tbl32(f + 4), r->has_size = 1, r->size_at = (u32)(f + 4 - b);
            if (!strcmp(key, "Parent") && f[3] == 0xA0) {
                r->parent = tbl_text(b, size, texts, tbl32(f + 4));
                if (!r->parent) return 0;
            }
        }
        for (u32 j = 0; j < nrows; j++)
            if (!strcmp(rows[j].name, r->name)) return 0;  // (a name twice in the table: not one this reads)
        nrows++;
    }
    return nrows > 0;
}
static s64 one(Row *r);
static s64 lost_below(const char *name) {  // KB
    s64 sum = 0;
    for (u32 k = 0; k < nrows; k++)
        if (rows[k].in_tree && rows[k].steady && !strcmp(rows[k].under, name)) sum += rows[k].kb - one(&rows[k]);
    return sum;
}
// (KB kept for the table's children of `parent` that may be made in it later: not in the tree, or not at every look; top: the table's
// heaps with no parent, kept in the first heap)
static s64 room_for(const char *parent, int top) {
    s64 sum = 0;
    for (u32 k = 0; k < nrows; k++) {
        Row *r = &rows[k];
        if (top ? r->parent[0] != 0 : strcmp(r->parent, parent) != 0) continue;
        if (!top && !parent[0]) continue;
        if (!r->has_size || r->kb <= 0) continue;
        const char *in = top ? root_name : parent;
        if (!r->in_tree || (!strcmp(r->under, in) && !r->steady)) sum += one(r);
    }
    return sum;
}
static s64 margin(s64 used) {
    const s64 fifth = used / 5, most = 64ll << 20, least = 2ll << 20;
    const s64 m = fifth < most ? fifth : most;
    return m > least ? m : least;
}
static s64 one(Row *r) {
    if (r->done) return r->all_kb;
    const s64 kb = r->kb;
    r->done = 1, r->all_kb = kb;
    if (!r->has_size || kb <= 0 || !r->in_tree || r->kept) return kb;
    const s64 below = lost_below(r->name), own_area = r->size - r->kids;
    const s64 little = own_area / 100 > (256 << 10) ? own_area / 100 : (256 << 10);
    if (r->spare < little) {
        r->full = 1;
        return r->all_kb = kb - below;
    }
    const s64 used = r->size - r->spare, own = used - r->kids;
    r->room = room_for(r->name, 0);
    const s64 want = used + margin(own > 0 ? own : 0) - below * 1024 + r->room * 1024;
    s64 least = 2048;
    for (u32 k = 0; k < nrows; k++)
        if (rows[k].in_tree && !strcmp(rows[k].under, r->name)) least += one(&rows[k]);
    s64 to = ((want + 0xFFFF) >> 16) * 64;
    if (to < least) to = least;
    return r->all_kb = to < kb ? to : kb;
}
static s64 take_mb, there_mb;
static s64 part(Row *r) {
    if (r->done2) return r->new_kb;
    const s64 kb = r->kb;
    r->done2 = 1, r->new_kb = kb;
    if (!r->has_size || kb <= 0 || !r->in_tree || r->kept) return kb;
    s64 all_below = 0, below = 0, least = 2048;
    for (u32 k = 0; k < nrows; k++) {
        Row *c = &rows[k];
        if (!c->in_tree || strcmp(c->under, r->name)) continue;
        if (c->steady) all_below += c->kb - c->all_kb, below += c->kb - part(c);
        least += part(c);
    }
    s64 own = kb - all_below - r->all_kb;
    own = (own > 0 ? own : 0) * take_mb / there_mb / 64 * 64;
    s64 to = kb - below - own;
    if (to < least) to = least;
    return r->new_kb = to < kb ? to : kb;
}

// The table `byml` with the sizes that fit, in `out` (as many bytes). 0: nothing can be said (no table read, no first heap, too few
// looks). `take`: MB to take in all, less than 0 for all there is. What the game is to be told then in *told_new, what could be
// taken in *there, what is in *taken; `said` (or NULL), for each heap that changes, a line of text.
int nx2_fit_table(const u8 *byml, u64 size, u8 *out, const Nx2FitHeap *m, u32 n, u32 torn, u32 looks, u32 told, s64 take, u32 *told_new, u32 *there,
                  u32 *taken, char *said, u32 said_room) {
    if (said && said_room) said[0] = 0;
    if (looks < 5 || !table_read(byml, size)) return 0;
    s64 root = -1, root_spare = 0;
    for (u32 i = 0; i < n; i++)
        if (!m[i].parent && (root < 0 || m[i].size > m[root].size)) root = i;
    if (root < 0) return 0;
    root_name = m[root].name;
    for (u32 i = 0; i < n; i++) {
        const Nx2FitHeap *r = &m[i], *parent = NULL;
        for (u32 j = n; j-- > 0 && !parent;)
            if (m[j].at == r->parent) parent = &m[j];
        const int read = r->exp && r->looks > 0;
        const s64 lose = read && r->checks ? (s64)(r->hole < r->fresh ? r->hole : r->fresh) : 0;
        s64 here = 0;
        u32 twins = 0;
        for (u32 j = 0; j < n; j++) {
            if (m[j].parent == r->at && !m[j].gone) here += (s64)m[j].size;
            if (!strcmp(m[j].name, r->name)) twins++;
        }
        if (i == (u32)root) {
            root_spare = lose;
            continue;
        }
        Row *row = NULL;
        for (u32 k = 0; k < nrows && !row; k++)
            if (!strcmp(rows[k].name, r->name)) row = &rows[k];
        if (!row || !row->has_size || row->kb <= 0) continue;
        const s64 off = (s64)r->size - row->kb * 1024, far = row->kb * 10 > 0x10000 ? row->kb * 10 : 0x10000;
        const u32 why = twins > 1 ? 1 : !read ? 2 : (off < 0 ? -off : off) > far ? 3 : !r->checks ? 4 : 0;
        if (why) row->kept = why;
        row->spare = row->in_tree && row->spare < lose ? row->spare : lose;
        row->size = (s64)r->size;
        if (here > row->kids) row->kids = here;
        row->under = parent ? parent->name : "?";
        const u32 is_there = parent && !r->gone && r->seen + torn >= parent->seen;
        row->steady = (row->in_tree ? row->steady : 1) && is_there;
        row->in_tree = 1;
    }
    for (u32 k = 0; k < nrows; k++) one(&rows[k]);
    s64 lost = lost_below(root_name) / 1024;
    const s64 tops = room_for("", 1);
    s64 root_cut = root_spare - (48ll << 20) - tops * 1024;
    root_cut = root_cut > 0 ? root_cut >> 20 : 0;
    there_mb = lost + root_cut, take_mb = take;
    if (take >= 0 && take < there_mb) {
        for (u32 k = 0; k < nrows; k++) part(&rows[k]);
        s64 kb = 0;
        for (u32 k = 0; k < nrows; k++)
            if (rows[k].in_tree && rows[k].steady && !strcmp(rows[k].under, root_name)) kb += rows[k].kb - rows[k].new_kb;
        lost = kb / 1024, root_cut = root_cut * take_mb / there_mb;
    } else
        for (u32 k = 0; k < nrows; k++) rows[k].new_kb = rows[k].all_kb;
    memcpy(out, byml, size);
    u32 at = 0;
    for (u32 k = 0; k < nrows; k++) {
        const Row *r = &rows[k];
        if (!r->has_size || r->kb <= 0) continue;
        if (r->new_kb <= 0 || r->new_kb > r->kb) return 0;  // (never larger, never nothing: the rule doesn't give these)
        const u32 v = (u32)r->new_kb;
        out[r->size_at] = (u8)v, out[r->size_at + 1] = (u8)(v >> 8), out[r->size_at + 2] = (u8)(v >> 16), out[r->size_at + 3] = (u8)(v >> 24);
        if (said && r->new_kb != r->kb && at + 96 + strlen(r->name) < said_room)
            at += (u32)snprintf(said + at, said_room - at, "# %s: %lld KB -> %lld KB\n", r->name, (long long)r->kb, (long long)r->new_kb);
    }
    if (lost + root_cut > (s64)told) return 0;
    *told_new = (u32)(told - lost - root_cut), *there = (u32)there_mb, *taken = (u32)(lost + root_cut);
    return 1;
}

// As a .zs file: one Zstandard frame of raw blocks, with no dictionary named (it unpacks the same whatever dictionary the reader
// has). `out` has room for size + 16 and 3 bytes for each 64 KB. (heapdef.py's packed())
u32 nx2_fit_packed(const u8 *d, u32 size, u8 *out) {
    u32 n = 0;
    out[n++] = 0x28, out[n++] = 0xB5, out[n++] = 0x2F, out[n++] = 0xFD;
    if (size < 256) out[n++] = 0x20, out[n++] = (u8)size;
    else if (size < 65536 + 256) out[n++] = 0x60, out[n++] = (u8)(size - 256), out[n++] = (u8)((size - 256) >> 8);
    else out[n++] = 0xA0, out[n++] = (u8)size, out[n++] = (u8)(size >> 8), out[n++] = (u8)(size >> 16), out[n++] = (u8)(size >> 24);
    u32 at = 0;
    do {
        const u32 len = size - at < 0x10000 ? size - at : 0x10000, head = (at + len == size) | len << 3;
        out[n++] = (u8)head, out[n++] = (u8)(head >> 8), out[n++] = (u8)(head >> 16);
        memcpy(out + n, d + at, len);
        n += len, at += len;
    } while (at < size);
    return n;
}

// ---------------------------------------------------------------- the files: what is kept for the next start, and what a start does
enum { TABLE_MOST = 1 << 16, NAME_MOST = 160 };  // (a table is some KB: 83 heaps in 3.6 KB)
static u8 table_now[TABLE_MOST];  // (the table this run uses, unpacked)
static u32 table_size;
static char table_name[NAME_MOST];
static u32 over_is, over_size;  // (the table this run uses is a file of the mods folder; its size as it is there)
static u64 over_sum;
static char mods[400];                                       // (the mods folder in use, as stdio names it)
static u32 trying, held, held_at, applied_n, state_looks;    // (this start's table is a fitted one on trial, and from which look it has held)
static u32 state_tries, state_told_before, state_table_before, state_is;  // (state_is: 0 none, 1 trying, 2 held, 3 reverted)
static u32 state_put_size, state_put_told;                                // (the fitted table as it was put in place, and the figure)
static u64 state_put_sum;
static u32 last_told_said;
static u64 last_written;  // (the sum of the table last written for the next start: written again only when it changes, or at the end)
static int can_balance, balance_pending;
static char state_name[NAME_MOST];  // (the fitted table on trial: its file's name)

static u64 sum_of(const u8 *d, u64 n) {  // (FNV-1a)
    u64 h = 0xCBF29CE484222325ull;
    for (u64 k = 0; k < n; k++) h = (h ^ d[k]) * 0x100000001B3ull;
    return h;
}
// (a small file whole: its bytes in `to`, as many as there are, or -1)
static s64 file_read(const char *path, u8 *to, u32 room) {
    FILE *f = fopen(path, "rb");
    if (!f) return -1;
    const size_t n = fread(to, 1, room, f);
    const int more = n == room && fgetc(f) != EOF;
    fclose(f);
    return more ? -1 : (s64)n;
}
// (written beside its place and moved there: a start that finds the file finds all of it)
static int file_write(const char *named, const u8 *d, u32 n) {
    char tmp[420], path[412];
    snprintf(path, sizeof path, "%s", named);  // (nx2_file's names are good for a while only)
    snprintf(tmp, sizeof tmp, "%s.new", path);
    FILE *f = fopen(tmp, "wb");
    if (!f) return 0;
    const int good = fwrite(d, 1, n, f) == n && !ferror(f);
    if (fclose(f) || !good) {
        remove(tmp);
        return 0;
    }
    remove(path);
    return rename(tmp, path) == 0;
}
static int there_is(const char *path) {
    struct stat st;
    return stat(path, &st) == 0;
}
static u32 told_file(void) {  // (<folder>/told, as main.c reads it; 0: none that counts)
    u8 b[32];
    const s64 n = file_read(nx2_file("told"), b, sizeof b - 1);
    if (n <= 0) return 0;
    b[n] = 0;
    const unsigned long long mb = strtoull((const char *)b, NULL, 10);
    return mb >= 512 && mb < 100000 ? (u32)mb : 0;
}
static void told_write(u32 mb) {
    if (!mb) {
        remove(nx2_file("told"));
        return;
    }
    char b[16];
    const int n = snprintf(b, sizeof b, "%u", mb);
    file_write(nx2_file("told"), (const u8 *)b, (u32)n);
}
static void mods_table(char *to, u32 room, const char *name) { snprintf(to, room, "%s/System/HeapSize/%s", mods, name); }
static void folders_made(const char *path) {  // (each folder on the way to a file)
    char p[420];
    snprintf(p, sizeof p, "%s", path);
    char *from = strchr(p, ':');
    for (char *c = from ? from + 2 : p + 1; *c; c++)
        if (*c == '/') {
            *c = 0;
            mkdir(p, 0777);
            *c = '/';
        }
}
static const char *const status_names[] = {"none", "trying", "held", "reverted"};
static void state_write(const char *name) {
    char b[512];
    const int n = snprintf(b, sizeof b, "nx2-flow fit state 1\nstatus %s\napplied %u\nlooks %u\ntries %u\ntold-before %u\ntable-before %u\nput %u %llx %u\n"
                           "table %s\n", status_names[state_is & 3], applied_n, state_looks, state_tries, state_told_before, state_table_before, state_put_size,
                           (unsigned long long)state_put_sum, state_put_told, name);
    file_write(nx2_file("fit-state.txt"), (const u8 *)b, (u32)n);
}
// (a line "key rest" of a small text: the rest, or NULL)
static const char *line_of(const char *text, const char *key) {
    const size_t len = strlen(key);
    for (const char *c = text; c && *c; c = strchr(c, '\n'), c = c ? c + 1 : NULL)
        if (!strncmp(c, key, len) && c[len] == ' ') return c + len + 1;
    return NULL;
}
static void word_of(const char *from, char *to, u32 room) {
    u32 n = 0;
    for (; from && *from && *from != '\n' && *from != '\r' && n + 1 < room; from++) to[n++] = *from;
    to[n] = 0;
}

// ---------------------------------------------------------------- what the one who starts the game is told
// What was changed here with nobody asking (a table of heaps put in place or taken back, changes to the game's code made by rule
// or left out): a dated paragraph added to <folder>/notice.txt, which the menu shows in the game's options ("Automatic changes")
// and can clear. Said in the log as well. The port's own threads only (the C library).
void nx2_notice(const char *fmt, ...) {
    char line[900], when[40] = "", path[412];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(line, sizeof line, fmt, ap);
    va_end(ap);
    nx2_log("[notice] %s\n", line);
    const time_t now = time(NULL);
    const struct tm *t = gmtime(&now);
    if (t && now > 1600000000) strftime(when, sizeof when, "%Y-%m-%d %H:%M UTC\n", t);
    snprintf(path, sizeof path, "%s", nx2_file("notice.txt"));
    struct stat st;
    if (!stat(path, &st) && st.st_size > (64 << 10)) return;  // (never more than a screenful or two: it is read on the console)
    FILE *f = fopen(path, "ab");
    if (!f) return;
    fprintf(f, "%s%s\n\n", when, line);
    fclose(f);
}

// ---------------------------------------------------------------- the first table, by rule
// A game that cuts its heap by a table made for its console's memory, started here for the first time: its heap is what it is told
// of less a figure of its own, and the table's fixed heaps only fit in the heap its console gives. Nothing was measured yet, so the
// fit above has nothing to go by; and the game ends itself at its start (a heap of no size), with no mapping refused, so it never
// gets anything. The rule is nx2-fit/prepare.py's (plan_heaps; the PC's test compares the two): the game keeps beside its heap what
// it keeps on its console, its heap is what is left of this process's memory, and the heap of textures and the heaps it lies in
// lose what the heap is smaller by here (a quarter of the textures' heap stays, 512 MB at the least; what it can't give comes off
// what is left beside the heap). What it needs to know, a start before this one left in the folder: the game's own table
// (table-own.byml, nx2_fit_table_is), the memory the process had for the game (told-last's "given", main.c) and the figure the
// game took off (heap-first, svc.c). So: the first start of such a game measures, the second runs with the table. The table is
// written as a run's would be (fit-next) and put in place by the start below, on trial like any other: if the game ends itself
// with it, the next start takes it back. Not when a table or a figure was put there by hand (mods folder, <folder>/told), when a
// table was fitted or taken back before, or with <folder>/noauto.
static u32 key_number(const char *text, const char *key) {  // ("key=123" on a line of its own)
    const size_t len = strlen(key);
    for (const char *c = text; c && *c; c = strchr(c, '\n'), c = c ? c + 1 : NULL)
        if (!strncmp(c, key, len) && c[len] == '=') return (u32)strtoul(c + len + 1, NULL, 10);
    return 0;
}
static Row *fixed_row(const char *name);
// Bananza takes the entire amount reported to it. It never writes heap-first, so the
// mapping rule cannot start it. Reproduce the measured p-8 table only for its exact
// original layout and the two observed Civ VII budgets. No texture file is changed.
typedef struct { const char *name; u32 mb; } HeapSize;
static const u64 oot_table_sum = 0x4d96c2817d7ca7d1ull;
static u32 measured_told(int profile) {
    return profile == 1 ? 6168 : profile == 2 ? 6962 : profile == 3 ? 6128 : 0;
}
static int measured_start(u8 *byml, u32 size, char *said, u32 room, int profile) {
    static const HeapSize bananza[] = {
        {"Font", 25}, {"GSys", 241}, {"LocalizeResource", 31}, {"PlayerResource", 330},
        {"SequenceResource", 10}, {"StationedLayoutResource", 280}, {"StationedResource", 340},
        {"StationedResourceTexture", 450}, {"SubScene", 2060}, {"VoxelSystem", 60},
    };
    static const HeapSize oot[] = {
        {"Actor", 282}, {"ActorInstanceHeap", 200}, {"Foliage", 170},
        {"TextureHeap", 924}, {"ゲームグラフィックス", 1405},
    };
    static const HeapSize totk[] = {{"TextureHeap", 1616}, {"ゲームグラフィックス", 1725}};
    const HeapSize *sizes = profile == 1 ? bananza : profile == 2 ? oot : totk;
    const u32 bytes = profile == 1 ? sizeof bananza : profile == 2 ? sizeof oot : sizeof totk;
    if (!table_read(byml, size)) return 0;
    u32 used = 0;
    for (u32 i = 0; i < bytes / sizeof *sizes; i++) {
        const Row *r = fixed_row(sizes[i].name);
        const u32 v = sizes[i].mb * 1024;
        if (!r || r->kb <= v) return 0;
        for (u32 j = 0; j < 4; j++) byml[r->size_at + j] = (u8)(v >> (8 * j));
        const int len = snprintf(said + used, room - used, "# %s: %lld KB -> %u KB\n", r->name, (long long)r->kb, v);
        if (len < 0 || (u32)len >= room - used) return 0;
        used += (u32)len;
    }
    return sum_of(byml, size) == (profile == 1 ? 0x9b6c8a0867714b14ull :
                                  profile == 2 ? oot_table_sum : 0x76aeb594adc80745ull);
}

// Only change the loaded image when the matching automatic table is in use.
// Verify all four original instructions together before touching any of them.
static int oot_pools(const u8 *img, u64 text, u8 *apply) {
    if (!img) return 0;
    static const u64 offsets[] = {0x2c00934, 0x344d78, 0xc30c24, 0xc30c2c};
    static const u32 before[] = {0x52a1f000, 0x52860003, 0x52860003, 0x52860004};
    static const u32 after[] = {0x52a15000, 0x52818003, 0x52818003, 0x52818004};
    for (u32 i = 0; i < 4; ++i)
        if (offsets[i] + 4 > text || memcmp(img + offsets[i], before + i, 4)) return 0;
    if (apply) for (u32 i = 0; i < 4; ++i) memcpy(apply + offsets[i], after + i, 4);
    return 1;
}

static int zelda_build;
int nx2_auto_oot, nx2_auto_totk;
void nx2_measured_table(const u8 *data, u64 size, u8 *main_image, u64 text) {
    if (!data || !zelda_build || (state_is != 1 && state_is != 2) || state_table_before) return;
    if (zelda_build == 2 && size == 3596 && !strcmp(nx2_game_display_version, "1.1.1")) {
        // Existing 6826 installs also need their matching in-memory pool edits.
        const u64 sum = sum_of(data, size);
        nx2_auto_oot = (sum == oot_table_sum || sum == 0xb057dca6ad8d4511ull) && oot_pools(main_image, text, main_image);
    }
    if (zelda_build == 3 && size == 3716 && !strcmp(nx2_game_display_version, "1.4.3"))
        nx2_auto_totk = sum_of(data, size) == 0x76aeb594adc80745ull;
}
static void own_table(int off, int *profile) {
    static u8 byml[TABLE_MOST], out[TABLE_MOST], zs[TABLE_MOST + 64];
    static char text[4096], said[1500];
    char name[NAME_MOST], path[420];
    if (off || state_is || there_is(nx2_file("noauto")) || there_is(nx2_file("fit-next.txt")) || there_is(nx2_file("told"))) return;
    s64 n = file_read(nx2_file("table-own.txt"), (u8 *)text, sizeof text - 1);
    if (n <= 0) return;
    text[n] = 0;
    unsigned size = 0;
    unsigned long long sum = 0;
    const char *v;
    word_of(line_of(text, "table"), name, sizeof name);
    if (!name[0] || strchr(name, '/') || !(v = line_of(text, "bytes")) || sscanf(v, "%u %llx", &size, &sum) != 2 || !size || size > TABLE_MOST) return;
    mods_table(path, sizeof path, name);
    if (there_is(path)) return;
    if (file_read(nx2_file("table-own.byml"), byml, sizeof byml) != (s64)size || sum_of(byml, size) != sum) return;
    n = file_read(nx2_file("told-last"), (u8 *)text, sizeof text - 1);
    if (n <= 0) return;
    text[n] = 0;
    const s64 told_last = key_number(text, "mb"), given = key_number(text, "given");
    const int automatic = strstr(text, "from=automatic") != NULL;
    int picked = 0;
    if (automatic && !nx2_game_cfg_mb && !there_is(nx2_file("told-learned")) && (given == 6190 || given == 6192) &&
        !strcmp(name, "Product.Nin_Ounce_NVN2.HeapDef.byml.zs")) {
        if (nx2_game_title_id == 0x040074a01bf12000ull && !strcmp(nx2_game_display_version, "3.2.0") &&
            told_last == given - 64 && size == 2744 && sum == 0x8530a053453d4548ull) picked = 1;
        if (zelda_build == 2 && !strcmp(nx2_game_display_version, "1.1.1") && size == 3596 && sum == 0xa8a9ff0067aebbebull) picked = 2;
        if (zelda_build == 3 && !strcmp(nx2_game_display_version, "1.4.3") && size == 3716 && sum == 0x2c36e41ea8b6aa77ull &&
            !there_is(nx2_file("heap-less"))) picked = 3;
    }
    if (picked) {
        if (!measured_start(byml, size, said, sizeof said, picked)) return;
        const u32 target = measured_told(picked);
        const u32 zn = nx2_fit_packed(byml, size, zs);
        const int len = snprintf(text, sizeof text, "nx2-flow fit 1\ntable %s\ntold %u\nzs %u %llx\nover 0 0 0\ntold-was %u 0\n"
                                 "looks 100 seconds 0\ntook 0 of 0\nshort 0 apart 0\nrule %s\n%s",
                                 name, target, zn, (unsigned long long)sum_of(zs, zn), (u32)told_last,
                                 picked == 1 ? "bananza" : picked == 2 ? "oot" : "totk", said);
        if (len > 0 && (size_t)len < sizeof text && file_write(nx2_file("fit-next.zs"), zs, zn) &&
            file_write(nx2_file("fit-next.txt"), (const u8 *)text, (u32)len)) *profile = picked;
        return;
    }
    n = file_read(nx2_file("heap-first"), (u8 *)text, 31);
    if (n <= 0) return;
    text[n] = 0;
    const s64 less = (s64)strtoul(text, NULL, 10);
    if (!automatic || given < 1024 || given > 16384 || less < 64 || less > 8192 || !table_read(byml, size)) return;
    s64 vam = 0;
    Row *tex = NULL;
    for (u32 k = 0; k < nrows; k++) {
        Row *r = &rows[k];
        if (!r->has_size || r->kb <= 0) continue;
        if (!strcmp(r->name, "VirtualAddressMemory")) vam = r->kb >> 10;
        if (strstr(r->name, "TextureHeap") && !strstr(r->name, "Develop") && !strstr(r->name, "Work") && (!tex || r->kb > tex->kb)) tex = r;
    }
    if (!vam) return;
    const s64 console = 8992, sdk = 64;
    s64 heap = (given - sdk - less) & ~1ll, cut = (console - less) - heap;
    if (cut <= 0) return;  // (its heap fits as it is)
    if (!tex) {
        nx2_log("[fit] the game's heap is %u MB smaller here than on its console, and its table of heaps (%s) has no heap of textures to take that from: "
                "left as it is; a run that is refused a mapping is measured and fitted\n", (u64)cut, name);
        return;
    }
    const s64 tex_mb = tex->kb >> 10, stay = tex_mb / 4 > 512 ? tex_mb / 4 : 512, can = tex_mb - stay;
    if (cut > can) {  // (the textures alone can't give it all: the rest comes off what is left beside the heap)
        if (can <= 0 || given - sdk - (heap + cut - can) < 512) {
            nx2_log("[fit] the game's heap is %u MB smaller here than on its console; its heap of textures (%s, %u MB) can't give that, and too little would "
                    "be left beside the heap: its table is left as it is\n", (u64)cut, tex->name, (u64)tex_mb);
            return;
        }
        heap = (heap + cut - can + 1) & ~1ll, cut = (console - less) - heap;
    }
    const s64 told = heap + less;
    if (told < 512 || told >= told_last) {
        nx2_log("[fit] by the rule of the first table the game would be told of %u MB, and the last start told it of %u MB: its table is left as it is\n",
                (u64)told, (u64)told_last);
        return;
    }
    memcpy(out, byml, size);
    u32 at = 0;
    said[0] = 0;
    Row *r = tex;
    for (u32 depth = 0; r && depth < 16; depth++) {
        if (r->has_size && r->kb > 0) {
            const s64 kb = r->kb - cut * 1024;
            if (kb <= 0) {
                nx2_log("[fit] by the rule of the first table the heap %s (%u MB) would lose %u MB: its table is left as it is\n", r->name, (u64)(r->kb >> 10), (u64)cut);
                return;
            }
            const u32 w = (u32)kb;
            out[r->size_at] = (u8)w, out[r->size_at + 1] = (u8)(w >> 8), out[r->size_at + 2] = (u8)(w >> 16), out[r->size_at + 3] = (u8)(w >> 24);
            if (at + 96 + strlen(r->name) < sizeof said)
                at += (u32)snprintf(said + at, sizeof said - at, "# %s: %lld KB -> %lld KB\n", r->name, (long long)r->kb, (long long)kb);
        }
        Row *up = NULL;
        for (u32 k = 0; k < nrows && r->parent[0] && !up; k++)
            if (!strcmp(rows[k].name, r->parent)) up = &rows[k];
        r = up;
    }
    const u32 zn = nx2_fit_packed(out, size, zs);
    const int len = snprintf(text, sizeof text, "nx2-flow fit 1\ntable %s\ntold %u\nzs %u %llx\nover 0 0 0\ntold-was %u 0\nlooks 40 seconds 0\ntook %u of %u\n"
                             "short 0 apart %u\nrule first\n# the first table, by rule: %u MB for the game here, a heap of %u MB (%u on its console), %u MB "
                             "beside it\n%s", name, (unsigned)told, zn, (unsigned long long)sum_of(zs, zn), (unsigned)told_last, (unsigned)cut, (unsigned)cut,
                             (unsigned)vam, (unsigned)given, (unsigned)heap, (unsigned)(console - less), (unsigned)(given - sdk - heap), said);
    remove(nx2_file("fit-next.txt"));
    if (!file_write(nx2_file("fit-next.zs"), zs, zn) || !file_write(nx2_file("fit-next.txt"), (const u8 *)text, (u32)len)) return;
    nx2_log("[fit] the first table of heaps, by rule (%s): the process has %u MB for the game, which keeps %u MB beside its heap; its heap is %u MB here and "
            "%u MB on its console, so its heap of textures and the heaps that lies in lose %u MB, and it is told of %u MB\n", name, (u64)given, (u64)less,
            (u64)heap, (u64)(console - less), (u64)cut, (u64)told);
}

// At a start, before the mods folder is laid over the game: a fitted table on trial that didn't hold is taken back, or the table
// the run before left is put in place. `folder`: the mods folder in use, as stdio names it; `off`: game.cfg has the mods off.
void nx2_fit_start(const char *folder, int off) {
    snprintf(mods, sizeof mods, "%s", folder);
    static char text[8192], name[NAME_MOST];
    static u8 zs[TABLE_MOST + 64], before[TABLE_MOST + 64];
    char path[420];
    if (there_is(nx2_file("nofit"))) {
        nx2_log("[fit] <folder>/nofit is there: no table of heaps is put in place or taken back here\n");
        return;
    }
    can_balance = !off && !there_is(nx2_file("noauto")) && !there_is(nx2_file("noheaps")) && there_is(nx2_file("allocs"));
    s64 n = file_read(nx2_file("fit-state.txt"), (u8 *)text, sizeof text - 1);
    name[0] = 0;
    if (n > 0) {
        text[n] = 0;
        char status[16];
        word_of(line_of(text, "status"), status, sizeof status);
        for (u32 k = 1; k < 4; k++)
            if (!strcmp(status, status_names[k])) state_is = k;
        const char *v;
        if ((v = line_of(text, "applied"))) applied_n = (u32)strtoul(v, NULL, 10);
        if ((v = line_of(text, "looks"))) state_looks = (u32)strtoul(v, NULL, 10);
        if ((v = line_of(text, "tries"))) state_tries = (u32)strtoul(v, NULL, 10);
        if ((v = line_of(text, "told-before"))) state_told_before = (u32)strtoul(v, NULL, 10);
        if ((v = line_of(text, "table-before"))) state_table_before = (u32)strtoul(v, NULL, 10);
        unsigned long long sum = 0;
        unsigned size = 0, told = 0;
        if ((v = line_of(text, "put")) && sscanf(v, "%u %llx %u", &size, &sum, &told) == 3) state_put_size = size, state_put_sum = sum, state_put_told = told;
        word_of(line_of(text, "table"), name, sizeof name);
    }
    if (state_is == 1 && name[0]) {
        // still the table and the figure that were put in place? (changed by hand since: the trial is over, nothing is taken back)
        mods_table(path, sizeof path, name);
        const s64 pn = file_read(path, before, sizeof before);
        if (pn <= 0 || (u32)pn != state_put_size || sum_of(before, (u64)pn) != state_put_sum || told_file() != state_put_told) {
            nx2_log("[fit] the fitted table of heaps on trial (%s), or <folder>/told, was changed since it was put in place: what is there now stays, and "
                    "the trial is over\n", name);
            state_is = 0;
            remove(nx2_file("fit-state.txt")), remove(nx2_file("fit-died")), remove(nx2_file("fit-next.txt")), remove(nx2_file("fit-next.zs"));
            return;
        }
        const int died = there_is(nx2_file("fit-died"));
        state_tries++;
        if (died || state_tries >= 3) {
            // the way back: the table and the figure that were there before the fitted ones
            mods_table(path, sizeof path, name);
            int back = 1;
            if (state_table_before) {
                n = file_read(nx2_file("fit-before.zs"), zs, sizeof zs);
                back = n > 0 && file_write(path, zs, (u32)n);
            } else
                remove(path);
            if (back) told_write(state_told_before);
            nx2_log("[fit] the fitted table of heaps (%s) %s: %s\n", name,
                    died ? "ended the game with no mapping refused, sooner than a table has held (a heap too small for the game)"
                         : "didn't get as far as a table has to, to have held, in three starts",
                    back ? "the table before it is back in place, and what the game is told of with it; no table is fitted here again "
                           "(delete <folder>/fit-state.txt to let it try)"
                         : "and the table before it couldn't be put back (fit-before.zs can't be read or written): left as it is");
            if (back) state_is = 3, state_write(name);
            if (back)
                nx2_notice("The table of heaps that was on trial for this game (%s) was taken back: %s. The table that was there before it is in "
                           "place again, and what the game is told of with it. No table is fitted for this game again until you ask for it: nx2-flow menu > "
                           "the game's options > Advanced > Automatic changes > X, or delete fit-state.txt in the game's folder.", name,
                           died ? "the game ended itself at its start with it, with no mapping refused (a heap too small for the game)"
                                : "three starts with it didn't get as far as a table has to");
            remove(nx2_file("fit-died")), remove(nx2_file("fit-next.txt")), remove(nx2_file("fit-next.zs"));
            return;
        }
        state_write(name);
        snprintf(state_name, sizeof state_name, "%s", name);
        trying = 1, held_at = state_looks + 20 < 180 ? state_looks + 20 : 180;
        nx2_log("[fit] the fitted table of heaps (%s) is on trial, start %u with it: it has held when this run has gone on for %u s of the game's heaps\n", name,
                (u64)state_tries + 1, (u64)held_at);
        remove(nx2_file("fit-next.txt")), remove(nx2_file("fit-next.zs"));
        return;
    }
    remove(nx2_file("fit-died"));
    int profile = 0;
    own_table(off, &profile);
    n = file_read(nx2_file("fit-next.txt"), (u8 *)text, sizeof text - 1);
    if (n <= 0) {
        remove(nx2_file("fit-next.zs"));
        return;
    }
    text[n] = 0;
    // (whatever comes of it, the table the last run left is not there for the start after this one)
    static char next[8192];
    memcpy(next, text, (size_t)n + 1);
    const s64 zn = file_read(nx2_file("fit-next.zs"), zs, sizeof zs);
    remove(nx2_file("fit-next.txt")), remove(nx2_file("fit-next.zs"));
    if (state_is == 3) {
        nx2_log("[fit] a fitted table of heaps was taken back before (<folder>/fit-state.txt says \"reverted\"): the one the last run left is not put in place\n");
        return;
    }
    if (off) {
        nx2_log("[fit] game.cfg has the mods off: the table of heaps the last run left is not put in place\n");
        return;
    }
    unsigned long long zs_size = 0, zs_sum = 0, was_size = 0, was_sum = 0;
    unsigned was_over = 0, told = 0, told_was = 0, told_from = 0, looks = 0, took = 0, of = 0;
    const char *v;
    word_of(line_of(next, "table"), name, sizeof name);
    if (strncmp(next, "nx2-flow fit 1\n", 15) || !name[0] || strchr(name, '/') || !(v = line_of(next, "told")) || sscanf(v, "%u", &told) != 1 ||
        !(v = line_of(next, "zs")) || sscanf(v, "%llu %llx", &zs_size, &zs_sum) != 2 || !(v = line_of(next, "over")) ||
        sscanf(v, "%u %llu %llx", &was_over, &was_size, &was_sum) != 3 || !(v = line_of(next, "told-was")) || sscanf(v, "%u %u", &told_was, &told_from) != 2 ||
        !(v = line_of(next, "looks")) || sscanf(v, "%u", &looks) != 1 || zn <= 0 || (unsigned long long)zn != zs_size || sum_of(zs, (u64)zn) != zs_sum ||
        told < 512 || (told > told_was && told != measured_told(profile))) {  // only a measured profile may use the slack
        nx2_log("[fit] the table of heaps the last run left doesn't hold together (fit-next.txt, fit-next.zs): not put in place\n");
        return;
    }
    if ((v = line_of(next, "took"))) sscanf(v, "%u of %u", &took, &of);
    const int balance = line_of(next, "balance") != NULL;
    if (balance && (!can_balance || told != told_was)) {
        nx2_log("[fit] heap redistribution disabled or the memory total changed, skipping the proposal\n");
        return;
    }
    // still what was measured? the table in the mods folder (or none there), and the figure in <folder>/told (or none)
    mods_table(path, sizeof path, name);
    const s64 bn = file_read(path, before, sizeof before);
    const u32 told_now = told_file();
    if ((was_over ? bn <= 0 || (unsigned long long)bn != was_size || sum_of(before, (u64)bn) != was_sum : there_is(path)) ||
        (told_from == 3 ? told_now != told_was : told_now != 0)) {
        nx2_log("[fit] the table of heaps in the mods folder, or <folder>/told, is not what the last run was measured with: the table it left is not put in place\n");
        return;
    }
    if (bn > 0 && !file_write(nx2_file("fit-before.zs"), before, (u32)bn)) {
        nx2_log("[fit] the table of heaps now in place couldn't be kept (fit-before.zs): the fitted one is not put in place\n");
        return;
    }
    if (bn <= 0) remove(nx2_file("fit-before.zs"));
    state_is = 1, applied_n++, state_looks = looks, state_tries = 0, state_told_before = told_now, state_table_before = bn > 0;
    state_put_size = (u32)zn, state_put_sum = zs_sum, state_put_told = balance ? told_now : told;
    state_write(name);
    folders_made(path);
    if (!file_write(path, zs, (u32)zn)) {
        nx2_log("[fit] the fitted table of heaps couldn't be written to %s: the table before stays\n", path);
        state_is = applied_n > 1 ? 2 : 0, applied_n--;
        if (state_is) state_write(name);
        else remove(nx2_file("fit-state.txt"));
        return;
    }
    if (!balance) told_write(told);
    file_write(nx2_file("fit-applied.txt"), (const u8 *)next, (u32)strlen(next));
    snprintf(state_name, sizeof state_name, "%s", name);
    trying = 1, held_at = looks + 20 < 180 ? looks + 20 : 180;
    const int by_rule = line_of(next, "rule") != NULL;
    if (profile >= 2) {
        if (profile == 2) nx2_notice("Ocarina of Time uses smaller foliage and texture pools and reduced high-resolution textures for this table.");
        nx2_notice("Trying measured %s heap sizes with %u MiB reported. Startup failure restores the previous memory settings.",
                   profile == 2 ? "Ocarina of Time" : "Tears of the Kingdom", told);
    } else if (profile) {
        nx2_log("[fit] trying the Bananza 3.2.0 heap table for a 6168 MB heap, on trial for %u looks\n", (u64)held_at);
        nx2_notice("Trying the measured Bananza heap sizes with a 6168 MB game heap. Texture resolution stays unchanged. "
                   "The previous settings will return if startup fails.");
    } else if (balance) {
        nx2_log("[fit] trying a redistribution between heaps in %s, total unchanged at %u MB, on trial for %u looks\n", path, (u64)told, (u64)held_at);
        nx2_notice("The game could not satisfy a large heap request. Trying a different split of the same %u MB. "
                   "The previous table will return if startup fails. See fit-applied.txt for the changes.", told);
    } else if (by_rule)
        nx2_log("[fit] the first table of heaps, made by rule, is put in place (%s, %u bytes): its heaps lose %u MB, and the game is told of %u MB in place of "
                "%u MB. On trial: if the game ends itself before %u s, the next start takes it back\n", path, (u64)zn, (u64)took, (u64)told, (u64)told_was,
                (u64)held_at);
    else
    nx2_log("[fit] a table of heaps that fits is put in place (%s, %u bytes): the last run was short of memory after %u s; the heaps lose %u MB of the %u MB they "
            "could, each the same part, and the game is told of %u MB in place of %u MB. On trial: if the game ends itself before %u s, the next start puts "
            "the table before back\n", path, (u64)zn, (u64)looks, (u64)took, (u64)of, (u64)told, (u64)told_was, (u64)held_at);
    if (!balance && !profile) nx2_notice("A smaller table of heaps was put in place for this game (%s: its heaps lose %u MB, and the game is told of %u MB in place of %u MB), %s. It is "
               "on trial: if the game ends itself at its start with it, the next start takes it back by itself. To have no table made here: put an empty "
               "file named nofit in the game's folder.", name, took, told, told_was,
               by_rule ? "by rule, because this process has less memory than the console the game's own table was made for"
                       : "because the last run was short of memory; it was made from what that run measured of the game's heaps");
    for (const char *c = next; c && *c; c = strchr(c, '\n'), c = c ? c + 1 : NULL)
        if (c[0] == '#') {
            char line[200];
            word_of(c + 1, line, sizeof line);
            nx2_log("[fit]  %s\n", line);
        }
}

// The table this run uses (game.c, as it reads it): unpacked, and as it is packed where it came from. `loose`: from the mods folder.
void nx2_fit_table_is(const u8 *byml, u64 size, const u8 *raw, u64 raw_size, int loose, const char *name) {
    table_size = 0;
    if (!byml || !size || size > TABLE_MOST || strlen(name) >= NAME_MOST) return;
    memcpy(table_now, byml, size);
    snprintf(table_name, sizeof table_name, "%s", name);
    over_is = loose != 0, over_size = (u32)raw_size, over_sum = raw ? sum_of(raw, raw_size) : 0;
    table_size = (u32)size;
    if (!loose) {  // (the game's own table, kept unpacked for the rule of the first table at a later start: own_table)
        char rec[NAME_MOST + 64];
        u8 was[NAME_MOST + 64];
        const int rn = snprintf(rec, sizeof rec, "table %s\nbytes %u %llx\n", name, (unsigned)size, (unsigned long long)sum_of(byml, size));
        if (file_read(nx2_file("table-own.txt"), was, sizeof was) != rn || memcmp(was, rec, (size_t)rn)) {
            remove(nx2_file("table-own.txt"));
            if (file_write(nx2_file("table-own.byml"), byml, (u32)size)) file_write(nx2_file("table-own.txt"), (const u8 *)rec, (u32)rn);
        }
    }
}
int nx2_fit_table_known(char *name, u32 room, u32 *size, u64 *sum) {
    if (!table_size) return 0;
    snprintf(name, room, "%s", table_name);
    *size = table_size, *sum = sum_of(table_now, table_size);
    return 1;
}

// The heap reader calls this on its own thread. Recheck the proposal at every measurement:
// a late successful retry, vanished heap or lower watermark can invalidate it before the next start.
static u32 first_miss;
void nx2_fit_cancel_balance(void) {
    first_miss = 0;
    if (!balance_pending) return;
    remove(nx2_file("fit-next.txt"));
    remove(nx2_file("fit-next.zs"));
    last_written = 0;
    balance_pending = 0;
}

static Row *fixed_row(const char *name) {
    for (u32 k = 0; k < nrows; k++)
        if (rows[k].has_size && rows[k].kb > 0 && !strcmp(rows[k].name, name)) return rows + k;
    return NULL;
}

static const Nx2FitHeap *unique_heap(const Nx2FitHeap *m, u32 n, const char *name) {
    const Nx2FitHeap *found = NULL;
    for (u32 i = 0; i < n; i++) {
        if (strcmp(m[i].name, name)) continue;
        if (found || m[i].gone) return NULL;
        found = m + i;
    }
    return found;
}

static u64 spare_bytes(const Nx2FitHeap *h, u32 looks) {
    if (!h || !h->exp || h->checks < 2 || h->looks != h->seen || h->seen < looks - looks / 10 ||
        h->fresh > h->size || h->hole > h->size) return 0;
    return h->fresh < h->hole ? h->fresh : h->hole;
}

// Generic case: transfer whole MiB between fixed, leaf siblings. Require a repeated miss
// and one donor that can cover it while keeping half its spare and the normal usage margin.
static int move_siblings(const Nx2FitHeap *m, u32 n, const Nx2FitHeap *to, const Nx2FitMiss *miss, u32 looks) {
    Row *target = fixed_row(to->name);
    if (miss->failed < 2 || !target || !target->parent[0] || !to->parent || to->size != (u64)target->kb * 1024 ||
        miss->size > to->size || to->seen < looks - looks / 10 || to->looks != to->seen) return 0;
    const Nx2FitHeap *parent = unique_heap(m, n, target->parent);
    if (!parent || parent->at != to->parent) return 0;
    for (u32 i = 0; i < n; i++) if (m[i].parent == to->at) return 0;
    for (u32 i = 0; i < nrows; i++) if (!strcmp(rows[i].parent, target->name)) return 0;
    // Round up the measured shortfall and allow a further MiB for padding.
    const u64 need = (((miss->size - miss->most + 0xfffff) >> 20) + 1) << 20;
    if (need > to->size / 4 || target->kb + (s64)(need >> 10) > 0x7fffffff) return 0;
    Row *best = NULL;
    u64 most = 0;
    for (u32 k = 0; k < nrows; k++) {
        Row *r = rows + k;
        if (r == target || r->kb <= 0 || strcmp(r->parent, target->parent)) continue;
        const Nx2FitHeap *from = unique_heap(m, n, r->name);
        const u64 spare = spare_bytes(from, looks);
        if (spare <= most || spare / 2 < need || from->parent != to->parent || from->at == to->at ||
            from->size != (u64)r->kb * 1024 || need > from->size / 4 || spare - need < (u64)margin(from->size - spare)) continue;
        int child = 0;
        for (u32 i = 0; i < nrows && !child; i++) child = !strcmp(rows[i].parent, r->name);
        for (u32 i = 0; i < n && !child; i++) child = m[i].parent == from->at;
        if (!child) best = r, most = spare;
    }
    if (!best) return 0;
    best->new_kb -= need >> 10;
    target->new_kb += need >> 10;
    return 1;
}

// Bananza's voxel heap is called SubScene in the table. Its parent is a frame heap
// inside the auto-sized Sequence. Only the measured 1770 MiB layout is understood.
// h-5 / h-6 missed the 450 MiB block. h-7 covered just that block and starved the
// following loads. h-8 also left 642 MiB for the scene's other allocations plus 20 MiB.
static int move_voxel(const Nx2FitHeap *m, u32 n, const Nx2FitHeap *to, const Nx2FitMiss *miss, u32 looks) {
    if (nx2_told_mb != 6168 || sum_of(table_now, table_size) != 0x318ed53b26ef52dcULL ||
        strcmp(to->name, "VoxelSceneHeap") || to->size != (1770ull << 20) || miss->size != (450ull << 20) ||
        miss->most < (414ull << 20) || to->looks < 30) return 0;
    const Nx2FitHeap *scene = NULL;
    for (u32 i = 0; i < n; i++) if (m[i].at == to->parent && !m[i].gone && !strcmp(m[i].name, "SceneHeap")) scene = m + i;
    const Nx2FitHeap *sequence = unique_heap(m, n, "SequenceHeap"), *stationed = unique_heap(m, n, "StationedHeap");
    if (!scene || !sequence || !stationed || scene->parent != sequence->at || sequence->parent != stationed->at ||
        scene->size < ((1770ull + 50 + 642 + 20) << 20)) return 0;
    static const struct {
        const char *row, *heap, *pool;
        u32 cut, keep;
    } donors[] = {
        {"GSys", "GSys", NULL, 15, 15},
        {"Font", "FontHeap", NULL, 5, 6},
        {"PlayerResource", "PlayerResourceHeap", "ForPlayerResourceHeap", 10, 37},
        {"SequenceResource", "SequenceHeapResource", "ForSequenceResource", 20, 8},
        {"VoxelSystem", "VoxelSystemHeap", "VoxelSystemDataHeap", 20, 18},
    };
    Row *target = fixed_row("SubScene");
    if (!target) return 0;
    target->new_kb += 50 * 1024;  // Existing space in Scene. Each cut below grows the auto-sized Sequence by the same amount.
    for (u32 k = 0; k < sizeof donors / sizeof donors[0]; k++) {
        Row *r = fixed_row(donors[k].row);
        const Nx2FitHeap *h = unique_heap(m, n, donors[k].heap);
        if (!r || !h || h->parent != stationed->at || h->size != (u64)r->kb * 1024) return 0;
        const Nx2FitHeap *pool = donors[k].pool ? unique_heap(m, n, donors[k].pool) : h;
        if (!pool || (pool != h && pool->parent != h->at) ||
            (spare_bytes(pool, looks) >> 20) < donors[k].cut + donors[k].keep) return 0;
        r->new_kb -= donors[k].cut * 1024;
        target->new_kb += donors[k].cut * 1024;
    }
    return 1;
}

static int balance_table(const Nx2FitHeap *m, u32 n, const Nx2FitMiss *miss, u32 looks) {
    if (!can_balance || state_is == 3 || (trying && !held) || !table_size || !mods[0] || nx2_told_mb < 512 ||
        !miss->heap || !miss->failed || !miss->name[0] || !miss->most || miss->most >= miss->size ||
        miss->size < (1u << 20) || !table_read(table_now, table_size)) return 0;
    const Nx2FitHeap *to = unique_heap(m, n, miss->name);
    if (!to || to->at != miss->heap || !to->exp || !to->checks) return 0;
    for (u32 k = 0; k < nrows; k++) rows[k].new_kb = rows[k].kb;
    return nx2_game_title_id == 0x040074a01bf12000ull ? move_voxel(m, n, to, miss, looks) : move_siblings(m, n, to, miss, looks);
}

static u8 fitted[TABLE_MOST];
static char changes[6000];

// Both types of proposal go through the same size, checksum, manual-edit and rollback checks at startup.
static int save_fit(u32 told, u32 told_from, u32 told_new, u32 looks, u32 seconds, u32 taken, u32 there, u64 mapped, u32 apart, int last) {
    static u8 zs[TABLE_MOST + 64];
    static char text[7000];
    const u32 zn = nx2_fit_packed(fitted, table_size, zs);
    const u64 hash = sum_of(zs, zn), sum = hash ^ told_new;
    if (!last && sum == last_written) return 0;
    const int len = snprintf(text, sizeof text, "nx2-flow fit 1\ntable %s\ntold %u\nzs %u %llx\nover %u %u %llx\ntold-was %u %u\nlooks %u seconds %u\n"
                             "took %u of %u\nshort %llu apart %u\n%s", table_name, told_new, zn, (unsigned long long)hash, over_is, over_size,
                             (unsigned long long)over_sum, told, told_from, looks, seconds, taken, there, (unsigned long long)mapped, apart, changes);
    if (len < 0 || (size_t)len >= sizeof text) return 0;
    remove(nx2_file("fit-next.txt"));  // The text commits the pair. Write it last.
    last_written = 0;
    if (!file_write(nx2_file("fit-next.zs"), zs, zn) || !file_write(nx2_file("fit-next.txt"), (const u8 *)text, (u32)len)) return 0;
    last_written = sum;
    return 1;
}

void nx2_fit_balance(const Nx2FitHeap *m, u32 n, const Nx2FitMiss *miss, u32 looks, u32 seconds) {
    if (!can_balance || nx2_auto_oot) return;
    if (!first_miss) first_miss = looks;
    if (looks < 45 || looks - first_miss < 10) return;
    if (!balance_table(m, n, miss, looks)) {
        nx2_fit_cancel_balance();
        return;
    }
    memcpy(fitted, table_now, table_size);
    int len = snprintf(changes, sizeof changes, "balance 1\n# %s requested %llu KB, largest block %llu KB, %u refusals\n",
                       miss->name, (unsigned long long)(miss->size >> 10), (unsigned long long)(miss->most >> 10), miss->failed);
    for (u32 k = 0; k < nrows; k++) {
        Row *r = rows + k;
        if (r->new_kb == r->kb) continue;
        if (len < 0 || (size_t)len >= sizeof changes || !r->has_size || r->new_kb <= 0 || r->new_kb > 0x7fffffff) {
            nx2_fit_cancel_balance();
            return;
        }
        const u32 v = (u32)r->new_kb;
        for (u32 j = 0; j < 4; j++) fitted[r->size_at + j] = (u8)(v >> (8 * j));
        int wrote = snprintf(changes + len, sizeof changes - len, "# %s: %lld KB -> %u KB\n", r->name, (long long)r->kb, v);
        if (wrote < 0 || (size_t)wrote >= sizeof changes - len) {
            nx2_fit_cancel_balance();
            return;
        }
        len += wrote;
    }
    if (save_fit(nx2_told_mb, nx2_told_from, nx2_told_mb, looks, seconds, 0, 0, 0, nx2_game_apart_mb, 0)) {
        balance_pending = 1;
        nx2_log("[fit] %s couldn't allocate %u KB. A new split of the same %u MB is ready for the next launch (fit-next.txt)\n",
                miss->name, miss->size >> 10, (u64)nx2_told_mb);
    }
}

// From the first refused mapping on, with each writing of the measurement (heaps.c's thread): the table for the next start.
// `mapped`: bytes the game had mapped beside its heap when it was first refused; `apart`: MB its table keeps apart for them.
// `last`: the game is ending (written whatever it says; otherwise only a table that differs from the one written before is).
void nx2_fit_propose(const Nx2FitHeap *m, u32 n, u32 torn, u32 looks, u32 seconds, u64 mapped, u32 apart, u32 told, u32 told_from, int last) {
    // OoT's smaller texture pool failed at the egg hatch despite apparently free
    // heap space. Keep the measured split and retain ordinary startup recovery.
    if (nx2_auto_oot || !table_size || !mapped || !apart || !mods[0]) return;
    const s64 short_of = (s64)apart - (s64)(mapped >> 20);
    const s64 take = (short_of > 0 ? short_of : 0) + 64;
    u32 told_new = 0, there = 0, taken = 0;
    if (!nx2_fit_table(table_now, table_size, fitted, m, n, torn, looks, told, take, &told_new, &there, &taken, changes, sizeof changes) || told_new >= told) {
        if (last_told_said != ~0u) nx2_log("[fit] the game ran short of memory, and nothing can be taken from its heaps by what was measured so far (%u looks)\n", (u64)looks);
        last_told_said = ~0u, last_written = 0;
        remove(nx2_file("fit-next.txt"));
        return;
    }
    if (!save_fit(told, told_from, told_new, looks, seconds, taken, there, mapped, apart, last)) return;
    if (told_new != last_told_said)
        nx2_log("[fit] for the next start (<folder>/fit-next.zs): the game was short of %u MB of mappings beside its heap; its heaps could lose %u MB by what was "
                "measured in %u looks, and lose %u MB; told %u MB in place of %u MB\n", (u64)(short_of > 0 ? short_of : 0), (u64)there, (u64)looks, (u64)taken,
                (u64)told_new, (u64)told);
    last_told_said = told_new;
}

// A fitted table on trial: it has held from this look on (heaps.c's thread, at each look).
void nx2_fit_looked(u32 looks) {
    if (!trying || held || looks < held_at) return;
    held = 1, state_is = 2;
    state_write(state_name);
    nx2_log("[fit] the fitted table of heaps has held (%u s of the game's heaps): it stays, and is what the next fit starts from\n", (u64)looks);
}
// (the same thread, each second while no heap of the kind it reads was found: a game without such heaps has run two minutes with
// the table, and that is as far as it can be followed)
void nx2_fit_ran(u32 seconds) {
    if (!trying || held || seconds < 120) return;
    held = 1, state_is = 2;
    state_write(state_name);
    nx2_log("[fit] the table of heaps on trial has held (the game ran %u s with it; its heaps are not of the kind read here): it stays\n", (u64)seconds);
}
// Only discount the specific applet abort immediately after the GameShare stand-in.
static u32 gameshare_abort;
void nx2_fit_gameshare(u32 reason, u64 elapsed_ns) {
    __atomic_store_n(&gameshare_abort, reason == 0x2a2 && elapsed_ns <= 2000000000ull, __ATOMIC_RELEASE);
}
// ... and the game ended itself before that (heaps.c's thread). After a refused mapping: short of the same as before, the table is
// not worse than the one before it and stays. Without one: a heap was too small for the game, and the next start takes the table back.
void nx2_fit_died(u32 looks, int ran_short) {
    if (!trying || held) return;
    if (ran_short) {
        held = 1, state_is = 2;
        state_write(state_name);
        nx2_log("[fit] the game ended itself %u s into a fitted table's trial, after a mapping was refused: short of memory beside its heap as before, not of "
                "a heap. The table stays; what this run measured is fitted at the next start\n", (u64)looks);
        return;
    }
    if (__atomic_load_n(&gameshare_abort, __ATOMIC_ACQUIRE) && nx2_game_title_id == 0x040074a01bf12000ull &&
        !strcmp(nx2_game_display_version, "3.2.0") && state_put_sum == 0x437dc5d999f5ad84ull &&
        state_put_size == 2754 && state_put_told == 6168) {
        if (state_tries) --state_tries;
        state_write(state_name);
        nx2_log("[fit] Bananza GameShare interrupted this trial (stpl:u 9, result 2a2). Retry the same table.\n");
        return;
    }
    char b[64];
    const int n = snprintf(b, sizeof b, "looks %u\n", looks);
    file_write(nx2_file("fit-died"), (const u8 *)b, (u32)n);
    nx2_log("[fit] the game ended itself %u s into a fitted table's trial (it holds from %u s) with no mapping refused: the next start puts the table "
            "before it back\n", (u64)looks, (u64)held_at);
}

// ---------------------------------------------------------------- changes to the game's code on trial
// <folder>/exefs_patches holds changes to the game's code (.ips files). One made on a PC from reading the game, and not yet run
// on a console, is put on the card with <folder>/patch-trial beside it, and is tried as a fitted table is: if the game ends
// itself in its first 90 seconds with it, no mapping refused before, or three starts in a row don't get that far, the next start
// leaves exefs_patches out and takes <folder>/exefs_patches-fallback in its place, if that folder is there
// (<folder>/patch-off says so, and why; delete it to have them tried again). After 90 seconds the changes have held: patch-trial
// goes, and they are the game's from then on. No patch-trial: nothing of this, the folder is taken as it is.
static int patch_trying;
// (what a folder holds, as one number: each file's name and bytes, each folder's name, in whatever order the card gives them)
static u64 folder_sum(const char *dir, u32 depth) {
    DIR *d = opendir(dir);
    if (!d) return 0;
    static u8 piece[4096];
    u64 all = 0;
    for (struct dirent *e; (e = readdir(d));) {
        if (e->d_name[0] == '.') continue;
        char path[420];
        struct stat st;
        snprintf(path, sizeof path, "%s/%s", dir, e->d_name);
        if (stat(path, &st)) continue;
        u64 h = sum_of((const u8 *)e->d_name, strlen(e->d_name));
        if (S_ISDIR(st.st_mode)) {
            if (depth < 4) h = h * 31 + folder_sum(path, depth + 1);
        } else {
            u64 c = 0xCBF29CE484222325ull, read = 0;
            FILE *f = fopen(path, "rb");
            for (size_t n; f && read < (4u << 20) && (n = fread(piece, 1, sizeof piece, f)) > 0; read += n)
                for (size_t k = 0; k < n; k++) c = (c ^ piece[k]) * 0x100000001B3ull;
            if (f) fclose(f);
            h = h * 31 + c + (u64)st.st_size;
        }
        all += h | 1;
    }
    closedir(d);
    return all;
}
const char *nx2_patch_folder(void) {
    static const char own[] = "exefs_patches", other[] = "exefs_patches-fallback";
    char dir[412];
    snprintf(dir, sizeof dir, "%s", nx2_file(own));
    if (there_is(nx2_file("patch-off"))) {
        // (left out before. Other changes than those, put there since, are not the ones that failed: they are tried)
        char was[200];
        const s64 wn = file_read(nx2_file("patch-off"), (u8 *)was, sizeof was - 1);
        was[wn > 0 ? wn : 0] = 0;
        const char *v = line_of(was, "sum");
        const u64 now = folder_sum(dir, 0);
        if (!v || !now || strtoull(v, NULL, 16) == now) {
            nx2_log("[patch] <folder>/patch-off is there: the changes of exefs_patches didn't hold when they were tried and are left out (those of "
                    "exefs_patches-fallback are taken, if there are any). Delete patch-off to have them tried again\n");
            return other;
        }
        remove(nx2_file("patch-off")), remove(nx2_file("patch-died"));
        file_write(nx2_file("patch-trial"), (const u8 *)"0\n", 2);
        nx2_notice("The changes to this game's code in exefs_patches are not the ones that were left out before (the files were changed since): they are "
                   "tried again from this start on.");
    }
    u8 b[32];
    const s64 n = file_read(nx2_file("patch-trial"), b, sizeof b - 1);
    if (n < 0) return own;
    b[n] = 0;
    u32 starts = (u32)strtoul((const char *)b, NULL, 10);
    const int died = there_is(nx2_file("patch-died"));
    remove(nx2_file("patch-died"));
    if (died || starts >= 3) {
        char why[160];
        const int wn = snprintf(why, sizeof why, "%s\nsum %llx\n", died ? "the game ended itself at its start with them" : "three starts with them didn't run 90 seconds",
                                (unsigned long long)folder_sum(dir, 0));
        file_write(nx2_file("patch-off"), (const u8 *)why, (u32)wn);
        remove(nx2_file("patch-trial"));
        nx2_notice("The changes to this game's code (the patch files in exefs_patches) are left out from now on: %s while they were on trial. The game starts "
                   "without them%s. To have them tried again: nx2-flow menu > the game's options > Advanced > Automatic changes > X, or delete patch-off in "
                   "the game's folder. Other patch files put there are tried by themselves.",
                   died ? "the game ended itself at its start with them" : "three starts in a row with them didn't run 90 seconds",
                   there_is(nx2_file(other)) ? " (those of exefs_patches-fallback are used in their place)" : "");
        nx2_log("[patch] the changes of exefs_patches were on trial, and %s: they are left out from this start on (<folder>/patch-off; those of "
                "exefs_patches-fallback are taken, if there are any)\n", died ? "the game ended itself at its start with them" : "three starts with them didn't run 90 seconds");
        return other;
    }
    starts++;
    char t[16];
    const int tn = snprintf(t, sizeof t, "%u\n", (unsigned)starts);
    file_write(nx2_file("patch-trial"), (const u8 *)t, (u32)tn);
    patch_trying = 1;
    nx2_log("[patch] the changes of exefs_patches are on trial (start %u of 3 at the most): they stay if the game runs 90 seconds with them\n", (u64)starts);
    return own;
}
// (heaps.c's thread, each second of the game's run)
void nx2_patch_looked(u32 seconds) {
    if (!patch_trying || seconds < 90) return;
    patch_trying = 0;
    remove(nx2_file("patch-trial"));
    nx2_log("[patch] the changes of exefs_patches have held (%u s): they stay\n", (u64)seconds);
}
// (the same thread, as the game ends itself)
void nx2_patch_died(u32 seconds, int ran_short) {
    if (!patch_trying) return;
    patch_trying = 0;
    if (ran_short) {
        nx2_log("[patch] the game ended itself %u s into the trial of exefs_patches, after a mapping was refused: short of memory, which is not their "
                "doing. They are tried again at the next start\n", (u64)seconds);
        return;
    }
    char b[64];
    const int n = snprintf(b, sizeof b, "seconds %u\n", (unsigned)seconds);
    file_write(nx2_file("patch-died"), (const u8 *)b, (u32)n);
    nx2_log("[patch] the game ended itself %u s into the trial of exefs_patches with no mapping refused: the next start leaves them out\n", (u64)seconds);
}

// ---------------------------------------------------------------- changes to a game's code made here, by rule
// What nx2-fit/prepare.py finds in a game's code by its shape and writes as patch files on a PC, found and written here at the
// game's start, so that no PC is needed for it: the same files, to the byte, under the same names (the PC's test compares them),
// so one made there and one made here are one file. They are applied by this start (game.c asks for the folder after this) and
// are on trial like any other (above): if the game ends itself in its first 90 seconds with them, the next start leaves them out.
//   - a game made with Unity: the sound output its FMOD names as the default is the one that lists this console's devices
//     through a service the title this was started over isn't given (auddmg:u), and it plays nothing; the function that names it
//     (mov w8, #0x25; str w8, [x0]; mov w0, wzr; ret) is made to name the one a Switch game's SDK calls make (#0x24). Only when
//     the code has both outputs ("FMOD Ounce Output", "FMOD NX Output") and that function once.
//   - the same engine's movies, timed by the sound clock, stand still when that clock doesn't run: the function that gives a
//     movie its clock by the mode asked (0: the sound clock, 1: game time, 2: unscaled game time) is made to give mode 2's clock
//     for mode 0. Found by its shape (prepare.py's video_clock, as it is there); only when it is there once.
// Not with <folder>/noauto, and not while changes are left out (patch-off). A file that is there already is left as it is.
static u32 code32(const u8 *p) { return p[0] | p[1] << 8 | p[2] << 16 | (u32)p[3] << 24; }
static int has_text(const u8 *d, u64 size, const char *text) {
    const u64 len = strlen(text);
    for (const u8 *p = d, *end = d + size; len && (u64)(end - p) >= len && (p = memchr(p, text[0], (u64)(end - p) - len + 1)); p++)
        if (!memcmp(p, text, len)) return 1;
    return 0;
}
// (an .ips file of whole words, nx2-fit/ips.py's build(): offsets are the image's plus 0x100; IPS32 when one needs more than 24 bits)
static int words_written(const char *folder, const char *build, const u64 *at, const u32 *to, u32 n) {
    char rel[200], path[420];
    u8 file[5 + 8 * 10 + 4];
    snprintf(rel, sizeof rel, "%s/%s.ips", folder, build);
    snprintf(path, sizeof path, "%s", nx2_file(rel));
    if (n > 8 || there_is(path)) return 0;
    int big = 0;
    for (u32 k = 0; k < n; k++) big |= at[k] + 0x100 + 4 > 0xFFFFFF;
    u32 len = 0;
    memcpy(file, big ? "IPS32" : "PATCH", 5), len = 5;
    for (u32 k = 0; k < n; k++) {
        const u64 a = at[k] + 0x100;
        if (!big && a == 0x454F46) return 0;  // (an offset that reads as "EOF")
        if (big) file[len++] = (u8)(a >> 24);
        file[len++] = (u8)(a >> 16), file[len++] = (u8)(a >> 8), file[len++] = (u8)a;
        file[len++] = 0, file[len++] = 4;
        file[len++] = (u8)to[k], file[len++] = (u8)(to[k] >> 8), file[len++] = (u8)(to[k] >> 16), file[len++] = (u8)(to[k] >> 24);
    }
    memcpy(file + len, big ? "EEOF" : "EOF", big ? 4 : 3), len += big ? 4 : 3;
    folders_made(path);
    return file_write(path, file, len);
}
static int adrp_of(u32 w, u64 at, u64 *page, u32 *reg) {
    if ((w & 0x9F000000u) != 0x90000000u) return 0;
    s64 imm = (s64)(((w >> 5) & 0x7FFFF) << 2 | ((w >> 29) & 3));
    if (imm & (1 << 20)) imm -= 1 << 21;
    *page = (at & ~0xFFFull) + (u64)(imm * 4096), *reg = w & 31;
    return 1;
}
// (the next "adrp x1" from word `start` on, and what follows it on x1: an add, or a load. Their words' places, or 0)
static int clock_load(const u8 *code, u64 words, u64 start, int load, u64 *first, u64 *second) {
    for (u64 k = start; k < start + 8 && k < words; k++) {
        u64 page;
        u32 reg;
        if (!adrp_of(code32(code + 4 * k), 4 * k, &page, &reg) || reg != 1) continue;
        for (u64 j = k + 1; j < k + 4 && j < words; j++) {
            const u32 w = code32(code + 4 * j);
            if ((w & 0xFFC003FFu) == (load ? 0xF9400021u : 0x91000021u)) {  // (ldr x1, [x1, #n] / add x1, x1, #n)
                *first = k, *second = j;
                return 1;
            }
        }
    }
    return 0;
}
static u32 clock_found(const u8 *code, u64 text, u64 at[2], u32 to[2]) {
    const u64 words = text / 4;
    u32 found = 0;
    for (u64 i = 0; i + 40 < words; i++) {
        const u8 *p = code + 4 * i;
        if (code32(p) != 0x7100083Fu || code32(p + 8) != 0x7100043Fu) continue;                                        // cmp w1, #2 ... cmp w1, #1
        const u32 b2 = code32(p + 4), b1 = code32(p + 12);
        if ((b2 & 0xFF00001Fu) != 0x54000000u || (b1 & 0xFF00001Fu) != 0x54000000u) continue;                          // b.eq, b.eq
        if ((code32(p + 16) & 0xFF00001Fu) != 0x35000001u) continue;                                                   // cbnz w1
        const u64 two = i + 1 + (u64)(s64)((s32)(((b2 >> 5) & 0x7FFFF) ^ 0x40000) - 0x40000);
        const u64 one = i + 3 + (u64)(s64)((s32)(((b1 >> 5) & 0x7FFFF) ^ 0x40000) - 0x40000);
        if (!(i < two && two < i + 40 && i < one && one < i + 60)) continue;
        u64 z0, z1, a0, a1, c0, c1, page_z = 0, page_a = 0;
        u32 reg;
        if (!clock_load(code, words, i + 5, 0, &z0, &z1) || !clock_load(code, words, one, 0, &a0, &a1) || !clock_load(code, words, two, 1, &c0, &c1)) continue;
        if (z1 != z0 + 1) continue;
        adrp_of(code32(code + 4 * z0), 4 * z0, &page_z, &reg), adrp_of(code32(code + 4 * a0), 4 * a0, &page_a, &reg);
        if (page_z != page_a) continue;                                                                                // (the two clocks are neighbours)
        if ((s32)((code32(code + 4 * z1) >> 10) & 0xFFF) - (s32)((code32(code + 4 * a1) >> 10) & 0xFFF) != 8) continue;
        if ((4 * z0) >> 12 != (4 * c0) >> 12) continue;                                                                // (the same page: the adrp can be copied as it is)
        if (!found) at[0] = 4 * z0, to[0] = code32(code + 4 * c0), at[1] = 4 * z1, to[1] = code32(code + 4 * c1);
        found++;
    }
    return found;
}
void nx2_own_patches(const char *module, const u8 *img, u64 image_size, u64 text, const char *build) {
    if (strcmp(module, "main") || !build[0] || text > image_size || text < 64) return;
    if (there_is(nx2_file("noauto"))) {
        nx2_log("[patch] <folder>/noauto is there: no change to the game's code is made here by rule\n");
        return;
    }
    const int essential = nx2_game_title_id == 0x040019a01e2f2001ull &&
        !strcmp(build, "B4D29F87732CAE04B9613D4F863975AECF608C96");
    if (there_is(nx2_file("patch-off")) && !essential) return;
    char made[160] = "";
    if (nx2_game_title_id == 0x040019a01e2f2001ull &&
        !strcmp(build, "B4D29F87732CAE04B9613D4F863975AECF608C96") &&
        text >= 0x1361510 && image_size >= 0x1361510 &&
        code32(img + 0x19dc4c) == 0x540000a1 &&
        code32(img + 0x19dcdc) == 0x540000a1 &&
        code32(img + 0x135d5c4) == 0 &&
        code32(img + 0x13582e4) == 0) {
        static const u64 hook_at[2] = {0x19dc4c, 0x19dcdc};
        static const u32 hook_to[2] = {0x1446fe5e, 0x1446e982};
        static const u64 stub1_at[6] = {0x135d5c4, 0x135d5c8, 0x135d5cc, 0x135d5d0, 0x135d5d4, 0x135d5d8};
        static const u32 stub1_to[6] = {0x54000080, 0xb85fc308, 0x71000d1f, 0x54000043, 0x17b9019f, 0x17b901a2};
        static const u64 stub2_at[6] = {0x13582e4, 0x13582e8, 0x13582ec, 0x13582f0, 0x13582f4, 0x13582f8};
        static const u32 stub2_to[6] = {0x54000080, 0xb85fc2e8, 0x71000d1f, 0x54000043, 0x17b9167b, 0x17b9167e};
        int a = words_written("exefs_patches/nx2-queue-hooks", build, hook_at, hook_to, 2);
        int b = words_written("exefs_patches/nx2-queue-stub1", build, stub1_at, stub1_to, 6);
        int c = words_written("exefs_patches/nx2-queue-stub2", build, stub2_at, stub2_to, 6);
        int af = words_written("exefs_patches-fallback/nx2-queue-hooks", build, hook_at, hook_to, 2);
        int bf = words_written("exefs_patches-fallback/nx2-queue-stub1", build, stub1_at, stub1_to, 6);
        int cf = words_written("exefs_patches-fallback/nx2-queue-stub2", build, stub2_at, stub2_to, 6);
        if (a || b || c || af || bf || cf) {
            const char *what = "the game's queue full check (nx2-queue)";
            snprintf(made + strlen(made), sizeof(made) - strlen(made), "%s%s", made[0] ? ", and " : "", what);
            nx2_log("[patch] by rule for this game's allocator queue: %s written to exefs_patches/nx2-queue-hooks|stub1|stub2/%s.ips (%u,%u,%u) and exefs_patches-fallback (%u,%u,%u)\n", what, build, (u64)a, (u64)b, (u64)c, (u64)af, (u64)bf, (u64)cf);
        }
    }
    // The game keeps up to 512 MB of each large PAK in memory, whatever memory it has. With a Switch game as the host that
    // leaves too little for a new game, and later for a movie: 256 MB each. What isn't kept is read from the PAK when it is asked for.
    if (essential && text >= 0x8eb10c && code32(img + 0x8eb108) == 0x52a40008) {
        static const u64 cache_at[1] = {0x8eb108};
        static const u32 cache_to[1] = {0x52a20008};
        static const char *const before[2] = {"exefs_patches/nx2-pakcache-384", "exefs_patches-fallback/nx2-pakcache-384"};
        for (u32 k = 0; k < 2; k++) {  // (an earlier version's, of the same word)
            char rel[200];
            snprintf(rel, sizeof rel, "%s/%s.ips", before[k], build);
            remove(nx2_file(rel));
        }
        const int a = words_written("exefs_patches/nx2-pakcache-256", build, cache_at, cache_to, 1);
        const int b = words_written("exefs_patches-fallback/nx2-pakcache-256", build, cache_at, cache_to, 1);
        if (a || b) {
            snprintf(made + strlen(made), sizeof(made) - strlen(made), "%sits PAK caches (nx2-pakcache-256)", made[0] ? ", and " : "");
            nx2_log("[patch] by rule for this game's memory: 256 MB of each PAK are kept in memory, not 512 (%u,%u)\n", (u64)a, (u64)b);
        }
    }
    if (nx2_game_title_id == 0x0400f2c0115b6001ull && !strcmp(build, "6FC84352F8FF29908D3E708F11BE183A9593C8E6"))
        zelda_build = 3;
    if (nx2_game_title_id == 0x0400486024dec000ull && !strcmp(build, "E0F3CCFAF50065AE4EA01EB5AEB13B1A45DA3348")) {
        if (!there_is(nx2_file("exefs_patches")) && oot_pools(img, text, NULL)) zelda_build = 2;
    }
    // a Unity game's sound output
    static const u8 fmod_default[16] = {0xA8, 0x04, 0x80, 0x52, 0x08, 0x00, 0x00, 0xB9, 0xE0, 0x03, 0x1F, 0x2A, 0xC0, 0x03, 0x5F, 0xD6};
    u64 at = 0;
    u32 hits = 0;
    for (u64 k = 0; k + 16 <= text; k += 4)
        if (img[k] == 0xA8 && !memcmp(img + k, fmod_default, 16)) at = k, hits++;
    if (hits == 1 && has_text(img, image_size, "FMOD NX Output") && has_text(img, image_size, "FMOD Ounce Output")) {
        // The measured Silksong output takes 16-bit samples. Match the two
        // format edits in prepare.py only for this build and original code.
        const u64 audio_at[] = {at, 0xc13cc, 0xc13f0};
        const u32 audio_to[] = {0x52800488, 0x52800048, 0xb90000a8};
        const int pcm16 = !strcmp(build, "6B6A7A79C9F2D96BE0115CD1901EB0DB") && at == 0xc1320 && text >= 0xc13f4 &&
                          code32(img + audio_at[1]) == 0xb94000a8 && code32(img + audio_at[2]) == 0xb9042008;
        if (words_written("exefs_patches/audio-nx-output", build, audio_at, audio_to, pcm16 ? 3 : 1)) {
            if (pcm16) nx2_log("[patch] Silksong FMOD mixer set to the output's 16-bit sample format\n");
            snprintf(made + strlen(made), sizeof made - strlen(made), "its sound output (audio-nx-output)");
            nx2_log("[patch] by rule, a Unity game's sound: main+%x %x -> %x, the output a Switch game's SDK calls make (\"FMOD NX Output\"), not the one that "
                    "lists devices through a service this process isn't given; written to exefs_patches/audio-nx-output/%s.ips\n", at, (u64)0x528004A8u, (u64)audio_to[0], build);
        }
    } else if (hits)
        nx2_log("[patch] the function that names a Unity game's default sound output is there %u times, or not both outputs are: left as it is\n", (u64)hits);
    // ... and its movies' clock
    u64 where[2];
    u32 words[2];
    if (hits && clock_found(img, text, where, words) == 1) {
        const int a = words_written("exefs_patches/video-unscaled-clock", build, where, words, 2);
        const int b = words_written("exefs_patches-fallback/video-unscaled-clock", build, where, words, 2);
        if (a || b) {
            snprintf(made + strlen(made), sizeof made - strlen(made), "%sthe clock of its movies (video-unscaled-clock)", made[0] ? ", and " : "");
            nx2_log("[patch] by rule, a Unity game's movies: main+%x and main+%x, a movie timed by the sound clock is timed by the unscaled game time; written "
                    "to exefs_patches/video-unscaled-clock/%s.ips (and to exefs_patches-fallback, used if the changes are left out)\n", where[0], where[1], build);
        }
    }
    if (!made[0]) return;
    if (essential) {
        nx2_notice("Changes to this game's code were made here by rule and are used from this start on: %s. These changes are kept on for every start "
                   "(also copied to exefs_patches-fallback, so they stay even if other automatic changes are on trial). To have none made: put an empty "
                   "file named noauto in the game's folder (nx2-flow menu > the game's options > Advanced > Automatic changes).", made);
        return;
    }
    file_write(nx2_file("patch-trial"), (const u8 *)"0\n", 2);
    nx2_notice("Changes to this game's code were made here by rule and are used from this start on: %s. They are on trial: if the game ends itself in its "
               "first 90 seconds with them, the next start leaves them out by itself. To have none made: put an empty file named noauto in the game's "
               "folder (nx2-flow menu > the game's options > Advanced > Automatic changes).", made);
}
