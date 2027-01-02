// nx2-recomp: a Switch game's modules relinked into this program (tools/relink.py) and run in place.
#pragma once
#include <stddef.h>
#include <stdint.h>

typedef uint8_t u8;
typedef uint16_t u16;
typedef uint32_t u32;
typedef uint64_t u64;
typedef int64_t s64;
typedef int32_t s32;

// Where a port keeps everything of its own on the card: one folder for each port, at the card's root, under the tool's name.
// "<folder>" in this code's comments and messages is that folder.
//     sdmc:/nx2-relink/<name>/     a Switch 2's port            sdmc:/nx-relink/<name>/     a Switch's
//     (the port itself is in the homebrew menu's folder, /switch/<tool>/<name>.nro, with nothing else: tools/install.py)
//       romfs.bin              the game's files (or romfs.bin.00, .01, ...: parts of 2 GB, for a FAT32 card)
//       aoc<n>.romfs           its add-on content's
//       save/                  the game's saved data
//       log.txt, log.prev.txt  the log of the last run, and of the one before it
//       crash.txt              the last run that ended badly: the file to send with a report of it (log.c)
//       debug, ...             switch files (empty will do): "debug" turns the long log on
#ifdef __SWITCH2__
#define NX2_TOOL "nx2-relink"
#else
#define NX2_TOOL "nx-relink"
#endif
#ifdef NX2_LOADER
// The game loader of nx2-flow: one program for every game, which reads a game from its NUP file as it starts (game.c). What a
// port is built with is found then: the game's folder (sdmc:/nx2-flow/<title id>/), its modules, what it is told of memory.
#undef NX2_TOOL
#define NX2_TOOL "nx2-flow"
#define NX2_NAME nx2_game_id
extern char nx2_game_id[17];               // the title id, 16 hex digits
extern char nx2_game_display_version[16];  // display version from the NUP file's metadata/NACP (empty if absent)
int nx2_nup_meta_display_version(const u8 *block, u32 block_size, char out[16]);
extern u64 nx2_game_title_id;          // the title id, as a 64-bit integer
extern char nx2_game_update_label[16];  // "update 2": the newest package's number, as nx2-relink's tools name a version (hook.c)
extern char nx2_mods_code[];           // "sdmc:<the mod set>/Code", its code (hook.c); empty: mods=off or hooks=off in game.cfg
const char *nx2_home(void);            // "/nx2-flow/<title id>", as the file system service is given it
const char *nx2_file(const char *name);  // "sdmc:/nx2-flow/<title id>/<name>": good until eight more have been asked for
#define NX2_F(name) nx2_file(name)
extern u32 nx2_game_cfg_mb;
// What the game was told of at this start and why (0 the loader's own figure, 1 game.cfg, 2 learned, 3 <folder>/told): written
// to <folder>/told-last for the menu. Learned: <folder>/told-learned, written by the watcher when a game stands still at its start.
extern u32 nx2_told_mb, nx2_told_from;
extern u32 nx2_told_learn;  // game.cfg's memory_learn=on: what a start that stood still learned is used (off by default)
extern u32 nx2_shown;  // pictures the game has shown (nvnwatch.c)
extern u64 nx2_read_longest;  // the longest read of the game's files since this was last taken, in microseconds << 24 | its KB (game.c)
void nx2_told_ran_short(u32 rc);  // a mapping refused for lack of memory (svc.c)
void nx2_mem_census(const char *when);
void nx2_heaps_watch(void);               // heaps.c: the game's own heaps, measured as it runs (<folder>/heaps.txt)
void nx2_heaps_said(const char *when);    // ... and the table as it stands, in the log
void nx2_heaps_end(const char *when);     // ... and once more as the game ends: said, and written by the thread that measures
// fit.c: a table of heaps that fits, from what heaps.c measured; kept for the next start, which puts it in place (or takes one back)
typedef struct {
    u64 at, parent, size, hole, fresh;  // (hole: its largest free block at the least; fresh: the longest never-written run in its free blocks at the least)
    u32 exp, looks, checks, gone, seen;
    const char *name;
} Nx2FitHeap;
typedef struct {
    u64 heap, size, most;
    u32 failed;
    char name[40];
} Nx2FitMiss;
int nx2_allocs_miss(Nx2FitMiss *out);
void nx2_fit_balance(const Nx2FitHeap *m, u32 n, const Nx2FitMiss *miss, u32 looks, u32 seconds);
void nx2_fit_cancel_balance(void);
int nx2_fit_table(const u8 *byml, u64 size, u8 *out, const Nx2FitHeap *m, u32 n, u32 torn, u32 looks, u32 told, s64 take, u32 *told_new, u32 *there,
                  u32 *taken, char *said, u32 said_room);
u32 nx2_fit_packed(const u8 *d, u32 size, u8 *out);
void nx2_fit_start(const char *folder, int off);
void nx2_fit_table_is(const u8 *byml, u64 size, const u8 *raw, u64 raw_size, int loose, const char *name);
int nx2_fit_table_known(char *name, u32 room, u32 *size, u64 *sum);
void nx2_fit_propose(const Nx2FitHeap *m, u32 n, u32 torn, u32 looks, u32 seconds, u64 mapped, u32 apart, u32 told, u32 told_from, int last);
void nx2_fit_looked(u32 looks);
extern int nx2_auto_oot, nx2_auto_totk;
void nx2_measured_table(const u8 *data, u64 size, u8 *main_image, u64 text);
void nx2_fit_gameshare(u32 reason, u64 elapsed_ns);
void nx2_fit_died(u32 looks, int ran_short);
const char *nx2_patch_folder(void);
void nx2_notice(const char *fmt, ...);  // a paragraph for the one who starts the game: <folder>/notice.txt, shown by the menu (printf's own format)
void nx2_fit_ran(u32 seconds);          // a table on trial, in a game whose heaps heaps.c can't read: it has run so long with it
// (changes to a game's code made here by rule, before its patch files are applied: `text` is the size of its code)
void nx2_own_patches(const char *module, const u8 *img, u64 image_size, u64 text, const char *build);  // (fit.c: the folder of changes to the game's code to take at this start; they may be on trial)
void nx2_patch_looked(u32 seconds);
void nx2_patch_died(u32 seconds, int ran_short);
u64 nx2_game_mapped(void);  // (svc.c: bytes the game has mapped beside its heap)
void nx2_heaps_short(u64 mapped);  // (heaps.c: the game's first refused mapping, and what it had mapped beside its heap then)
void nx2_allocs_watch(u64 vtable);  // allocs.c: who takes the memory of the game's heaps (<folder>/allocs, <folder>/allocs.txt)
void nx2_allocs_noted(u64 heap, u64 size, s32 align, u64 r, u64 most, u64 back, u64 frame);
void nx2_allocs_checked(u64 (*zeros)(u64 from, u64 to));
void nx2_allocs_written(void);
u32 nx2_mem_callers(u64 back, u64 frame, u64 *out, u32 most);  // census.c: the game's own callers, past its SDK's
void nx2_mem_callers_text(const u64 *from, u32 n, char *line, u32 room);
void nx2_nvn_textures_said(void);          // nvnwatch.c: the game's large textures, by size
void nx2_mem_big_mapped(u64 at, u64 size, u64 back, u64 frame);  // a mapping of the game's, kept with its callers if large (census.c)
void nx2_mem_touched(const char *when);  // how much of the game's memory was ever written to, by 256 MB window (census.c)  // where the process's memory is, by kind, in the log (census.c)
void nx2_host_code_dump(void);  // census.c: the unnamed code of the process, written to the card once
extern u32 nx2_game_mb, nx2_game_room_mb, nx2_game_apart_mb, nx2_game_fixed_mb, nx2_game_auto_heaps, nx2_game_remote_mb, nx2_game_sysres_kb, nx2_game_stack_bytes;
extern s64 nx2_game_save_data_size, nx2_game_save_journal_size;
extern int nx2_game_startup_user_account;  // control.nacp StartupUserAccount (-1: unknown/none found, 0: None, 1+: Required)
int nx2_nup_meta_first_fact(const u8 *meta, u64 meta_size);
int nx2_nup_meta_save_sizes(const u8 *meta, u64 meta_size, int first_fact, s64 *out_data, s64 *out_journal);
int nx2_nup_meta_startup_user_account(const u8 *meta, u64 meta_size, int first_fact, int *out_mode);
int nx2_game_open(const char *nup_path);  // 0: the game's NUP file was read and its modules are in memory
extern u8 *nx2_big_at;                    // the stretch of the program's memory kept for the loader's large pieces (game.c)
extern u64 nx2_big_size;
void *nx2_big_alloc(u64 size, int low);   // whole pages of it (low: from its bottom, for what stays); null when there is none
void nx2_big_free(void *piece);
void *nx2_big_alloc_heap(u64 size, int low);  // of the heap's stretch alone: what the loader service maps code from, what a stack is mapped from
void nx2_big_spare(u64 at, u64 size);         // a stretch of the process's own spare code pages joins the large pieces' memory (spare.c)
void nx2_big_spare_left(u64 *all, u64 *largest, u64 *second);  // what is free of the spare pages there, and its two largest pieces
extern u64 nx2_spare_cache_need;  // contiguous bytes set aside by nx2_game_room_end, including its margin
// spare.c: the pages of the process's own code that nothing uses (a Switch title's on a Switch 2), handed over by kaiHEN's loader service
void nx2_spare_claim(void);              // at the start, before the game is opened
int nx2_spare_code_want(u64 bytes);      // 1: a module of that size (image, bss, thunks) can be put in place there
void nx2_mp4mem_start(void);             // mp4mem.c: Metroid Prime 4's own allocator, given the spare pages for what its heap has no room for
void nx2_bwmem_picture(void);            // bwmem.c: how full Breath of the Wild's own heaps are, in the log
void nx2_sbmem_start(void);              // sbmem.c: Stellar Blade's allocator, given the spare pages for its large pieces
extern int nx2_sbmem_watched;           // <folder>/sbmem says "watch"
void nx2_sbmem_tick(void);   // (the watcher's thread, about once a second: what the game really uses, in the log)
void nx2_sbmem_stood(void);  // (... and all there is to say, when the picture stands still)
void nx2_sbmem_unmapped(u64 at, u64 size);
void nx2_sbmem_mapped(u64 at, u64 size, u64 now, u64 back, u64 frame);  // (svc.c: pages the game had mapped, and all it has so)
void nx2_spare_settle(void);             // once the game is opened: what the modules won't take joins the large pieces' memory
void nx2_spare_tried(void);              // the modules are in place, or the game isn't started: the try is over (its file is taken off the card)
int nx2_spare_has(const void *p);
int nx2_spare_placed(u64 at);            // whether an address is in a module that was put in place there
// a module's image (header page and thunks, code, read-only data, data) put in place, its bss after it: 0 and where, or -1
int nx2_spare_place(const u8 *image, u64 image_size, u64 ro_at, u64 data_at, u64 bss_size, u64 *at);
u64 nx2_game_room_end(void);              // how far that stretch has to reach for the game that was opened (0: as far as it does)
void nx2_game_room_trimmed(u64 end);      // ... and that it ends there now: what was past it is the game's
int nx2_merge_plan(const char *wish);     // merge.c: the modules that needn't be whole made into one image, when the game needs the room
int nx2_merge_map(void *ro_service);      // ... and that image mapped by the loader service, after the modules kept whole
void nx2_game_read_init(void);            // set up <folder>/bounce and <folder>/romtrace before the game's threads start
u64 nx2_game_rom_size(void);               // the game's files as one image, made from the NUP's (and a mods folder's) as it is read
u32 nx2_game_rom_read(u64 offset, u8 *to, u64 size, u64 *got);
u32 nx2_game_aoc_count(void);              // its add-on content (kind 2 packages of the NUP file), each an image of its own
u32 nx2_game_aoc_index(u32 which);
u64 nx2_game_aoc_size(u32 which);
u32 nx2_game_aoc_read(u32 which, u64 offset, u8 *to, u64 size, u64 *got);
#else
#define NX2_HOME "/" NX2_TOOL "/" NX2_NAME  // (as the file system service is given it)
#define NX2_DIR "sdmc:" NX2_HOME "/"
#define NX2_F(name) (NX2_DIR name)       // a file of the port's folder
#endif

// One module of the game. Addresses are the module's own (0 = its first byte of code) unless they are pointers. Code and read-only
// data are at text, as they were; data and bss, which followed them at data_off, are at data.
typedef struct {
    const char *name;
    u8 *text, *data;
    u64 data_off, end;  // where the data began, and where the bss ends (page rounded)
    u64 mod0, dynamic;
    u64 dynsym, nsyms, dynstr, dynstr_size;
    u64 module_object;  // rtld's record for the module, in its bss
} Nx2Module;
extern Nx2Module nx2_modules[];
// A module kept whole (tools/relink.py --whole): its image as the NSO has it, where its code ends, where its read-only data is, and
// where its system calls are (pairs: the place in the code, the call's number). The loader maps it at run time (nx2_map_modules).
typedef struct {
    const u8 *image;
    u64 image_size, text_size, ro_off, ro_size;
    const u32 *svcs;
    u32 nsvcs;
    u64 prefix;  // bytes kept before image for the NRO header and SVC thunks (0 = page-rounded to fit nsvcs)
} Nx2Image;
#ifdef NX2_LOADER  // (filled in as the game's NUP file is read)
extern Nx2Image nx2_images[];
extern int nx2_whole;
extern unsigned nx2_module_count;
#else
extern const Nx2Image nx2_images[];
extern const int nx2_whole;  // 1: the modules are kept whole, and text and data above are set when they are mapped
extern const unsigned nx2_module_count;
#endif

static inline u8 *nx2_host(const Nx2Module *m, u64 a) { return a < m->data_off ? m->text + a : m->data + (a - m->data_off); }

// loader.c: the modules' relocations and symbols (what rtld does on the console), then the game's start
int nx2_load(void);                  // 0: done
void *nx2_symbol(const char *name);  // a symbol some module defines, or null
void nx2_start(u32 main_thread);     // doesn't return
int nx2_where(u64 host, const char **module, u64 *offset);  // which module an address is in

// svc.c: every system call of the game's comes here first (svc_entry.s). regs: x0-x7 in and out. 1: answered here; 0: the real one runs.
int nx2_svc(u64 *regs, u32 number);
void nx2_svc_verbose(int on);  // 1: every call logged (a budget of them)
void nx2_heap_set(void *base, u64 size);  // the block SetHeapSize hands the game
// ro.c: the modules a Switch 2 game loads as it runs (nn::ro), through kaiHEN's loader service
void nx2_ro_start(void);
// hook.c: the code of the mods (.nxh files in the mod set's Code/ folder), mapped and called once, the modules in memory and
// their relocations done, before any initializer of the game's runs
void nx2_hooks_install(void);
void nx2_port_hooks(void) __attribute__((weak));
int nx2_ro_ipc(u8 *m, const u8 *q, u32 cmd, const char *module, u64 off);  // 1: the message was seen to (the kernel's word in nx2_ro_kernel)
extern u32 nx2_ro_kernel;
void nx2_crash(const char *why);  // the run is ending badly, and why: <folder>/crash.txt is written as it ends (log.c)
void nx2_crash_now(const char *why);  // the same, written before it returns (a fault's handler)
void nx2_closing(void);           // the user is closing the game: not a run that ended badly
void nx2_log_end(void);           // the program returns to where it was started from
void nx2_heap_live(u64 base, u64 host, u64 most);  // (a Switch 2 game's: no block; the kernel's heap grows after the host's part)
void nx2_heap_pool(u64 mb);  // svc.c: a pool for the game's address regions put after the host's part (<folder>/vam; vam.c)

// vam.c: the SDK's address regions answered from a pool of the heap, for a title with no system resource (<folder>/vam)
extern int nx2_vam;
u64 nx2_vam_init(u64 base, u64 host, u64 mb);  // the pool taken: its bytes, or 0
void *nx2_vam_override(const char *name);       // the imports it answers, or null
// lend.c: with <folder>/lend, the spare pages the loader has no use for are the game's large address regions
void *nx2_lend_override(const char *name);
int nx2_lend_has(u64 p);  // whether an address is in the pages lent
// peek.c: with <folder>/debug, the files the game opens and the strings it compares, said when it ends itself
void *nx2_peek_override(const char *name);
// texhalf.c: with <folder>/texhalf, textures lose their largest level as the game has them relocated (nn::util's Relocate)
void *nx2_texhalf_override(const char *name);
u8 *nx2_texhalf_file(u8 *file, u32 smallest);  // a texture file before its relocation, made smaller: its table's new place, or null

// gl2.c (Switch 2): the game's imports that go to the host's OpenGL, or nowhere, in place of the SDK's graphics driver
void *nx2_override(const char *name);  // what an import of this name is bound to, or null: the modules' own
void *nx2_hdr_override(const char *name);    // hdr.c: a Switch 2 game's QueryDisplayHdrStatus
// The optional read benchmark finishes before the SDK starts using this space.
extern u8 nx2_launch_scratch[960 * 1024];
extern u32 nx2_hdr_mode, nx2_rumble_mode, nx2_hud_visible;
void nx2_hud_start(void);
void nx2_hud_buttons(u64 buttons, u32 id);
void nx2_hud_window(void *(*get)(void *, const char *), void *device, void *window, void *builder);
void nx2_hud_close(void *window);
void nx2_hud_present(void *queue, void *window, u32 index, u64 tick);
void *nx2_rumble_override(const char *name); // rumble.c: optional Welcome Tour vibration diagnostics
void *nx2_rumble_batch(void *original);      // SDK's internal SendVibrationValues call
void *nx2_mic_override(const char *name);    // mic.c: the game's microphone streams, null-safe
void *nx2_audio_override(const char *name);  // audio2.c: the same for the game's sound
void *nx2_nvn_override(const char *name);    // nvn2.c: the same for a game that draws with NVN
void *nx2_through_host(void *target);        // a host function, as the game may call it (through nx2_host_call)
u32 nx2_present(void *display, void *surface);  // a picture is done: shown, after the menu's check
void *nx2_traced(const char *name, void *target);  // loader.c: a function whose first call is said in the log
void nx2_gl_config(void);              // the picture's size, from the menu's file
// menu2.c (Switch 2): the port's menu. Its functions run as the host.
typedef struct {
    int screen_w, screen_h;  // the window
    int selected;            // 0: continue; 1: resolution; 2: the long log; 3: close the game
    int res_h, current_h;    // the resolution chosen for the next start, and the one in use
    int debug;               // the long log is on
} Nx2Menu;
void nx2_menu_begin(void);
void nx2_menu_draw(const Nx2Menu *m);
void nx2_menu_end(void);
void nx2_menu_quit(void);  // the system asked to close the program (it does so itself, with no error shown)
void nx2_menu_save(int res_h);
void nx2_menu_debug(int on);
int nx2_menu_load(void);
extern u32 nx2_audren_master;  // ... and of its audio renderer manager
extern u32 nx2_audio_master;  // a session of the Switch 2's audio output manager (0: none; the game's sound is then a silent one)
void nx2_host_capture(void);          // on the main thread, before the game has it

// rom.c: the game's files (RomFS), served from <folder>/romfs.bin in place of the ones the system would give
void nx2_rom_open(void);
int nx2_rom_ipc(u8 *message);  // a message to the file system service: 1 if answered here
int nx2_aoc_ipc(u8 *message);  // a message to the add-on content service: 1 if answered here
void nx2_save_open(void);      // the game's saved data: a folder of the card (<folder>/save)
int nx2_has_sd_save_fs(void);
u32 nx2_create_cache_storage(s32 index, s64 data_size, s64 journal_size);
u32 nx2_extend_save_data(const void *uid, s64 data_size, s64 journal_size);
u32 nx2_get_save_data_size(s64 *out_data, s64 *out_journal, const void *uid, u32 (*real)(s64 *, s64 *, const void *));
int nx2_save_before(u8 *message, char (*paths)[0x301], u32 *handle);
void nx2_save_after(u8 *message, int how);

const u8 *nx2_ipc_data(const u8 *message, u64 *buf, u64 *buf_size);  // a request's data, and its first receive buffer
void nx2_ipc_answer(u8 *message, u32 result, const u8 *raw, u32 raw_size, u32 object);  // an answer in a domain, written

// log.c: a log any thread can write, the game's included (no C library, no thread-local storage: the game's threads have the
// console's own in theirs). %s %x %X (64 bit) %u %d %p %c only. A thread of the port's writes it to <folder>/log.txt.
void nx2_log(const char *fmt, ...);
void nx2_log_async(const char *fmt, ...);  // never wait for the card on a timing-sensitive thread
void nx2_log_settle(void);  // wait briefly for the writer; safe on the game's threads
void nx2_log_start(void);
void nx2_log_wait(int on);  // 1: every line is on the card before nx2_log returns
// 1: the long log, every system call the game makes for its first 1500 and more besides. For finding out why a game doesn't run;
// each line is on the card before the game goes on, which took the first sixty pictures of a game 3.3 seconds in place of
// one (a Switch 2, 2026-11-23). It is on when the file <folder>/debug is there (empty will do). Without it the log still has
// what ends a game: a request the system refused, a function called for the first time, the SDK's own abort.
extern int nx2_debug;
extern int nx2_ownapplet;  // the SDK registers with the system itself, as on a Switch (<folder>/ownapplet)
extern int nx2_noplt;  // calls between modules go straight to the function, none logged (<folder>/noplt)
extern int nx2_stackwatch;  // a thread's stack left at each system call, its least said (<folder>/stackwatch)
extern int nx2_bounce;  // the game's files are read into the port's memory first, then copied (<folder>/bounce)
extern int nx2_nvnlock;  // the watched calls of the game's graphics driver, one at a time (<folder>/nvnlock)
extern int nx2_hold_from, nx2_hold_to;  // the game's threads of these numbers are never started (<folder>/hold)
extern int nx2_pin;      // each of the game's threads stays on one core for good (<folder>/pin)
extern int nx2_ipclog;   // every message to a service is logged, with no budget (<folder>/ipclog)
extern int nx2_onecore;  // the game's threads stay on the system's default core (<folder>/onecore)
void nx2_log_flush(void);  // to the card now (the port's own threads only: it uses the C library)
void nx2_exit(void) __attribute__((noreturn));  // the log written out, then the process ends

// lazy.c: lazy memory (game.cfg's lazy=on): the game's heap mapped a chunk at a time, as it is touched. The state is read by
// lazy_entry.s by its symbol: its first fields' offsets are fixed.
typedef struct {
    u32 on, shift;  // 0x00, 0x04: in use; log2 of a chunk's size
    u64 base;       // 0x08: the heap's start
    u64 limit;      // 0x10: the heap's size as the game has set it (SetHeapSize)
    u64 cap;        // the range kept for the heap
    u64 *bitmap;    // a bit for each chunk: mapped
    u64 chunks, faults, pre, repeats, oom_waits;
    u64 fail_addr;
    u32 fail_rc, fail_count;
    u64 rep_far;    // (the fault's path alone: one thread at a time is in it)
    u32 rep_run, gave_up;
} Nx2Lazy;
_Static_assert(offsetof(Nx2Lazy, on) == 0x00 && offsetof(Nx2Lazy, base) == 0x08 && offsetof(Nx2Lazy, limit) == 0x10, "lazy_entry.s");
extern Nx2Lazy nx2_lazy;
extern int nx2_lazy_want;
extern u32 nx2_lazy_chunk_kib;
int nx2_lazy_start(u64 most);                  // 1: on (its self-test passed)
u32 nx2_lazy_commit(u64 addr, u64 size);       // what of it is the heap's, mapped now (any thread)
void nx2_lazy_svc(u32 n, const u64 *regs);     // what a system call hands the kernel, mapped (svc.c)
int nx2_lazy_heap(u64 size, u32 *rc, u64 *at);  // SetHeapSize answered (svc.c): 1 if it was
int nx2_lazy_info(u32 type, u64 *out);         // GetInfo answered (svc.c): 1 if it was
u64 nx2_lazy_mapped(void);                     // bytes of the heap mapped
void nx2_lazy_status(const char *when);        // a line of the log of how it goes
// (and nx2_lazy_meminfo(MemoryInfo *, u64), QueryMemory's answer made to agree: declared where MemoryInfo is known, svc.c)

// svc.c: the game's threads' handles, in the order they were made (0: not made, or more than these). 96 were too few: Bananza
// ends on the console right after making its 98th (log, 2026-12-11), and the recorder (recorder.c) is to see those.
enum { NX2_THREADS = 256 };
extern u32 nx2_threads[NX2_THREADS];

// nvnwatch.c, netwatch.c: the watched calls of a game's own graphics driver, each one's beginning and end
enum { NX2_NVN_RING = 65536 };
struct nx2_nvn_mark {
    u64 thread, a, b, r;
    u32 call;
    u16 what, phase;
};
extern struct nx2_nvn_mark nx2_nvn_ring[NX2_NVN_RING];
extern u32 nx2_nvn_ring_in;
