// Build from nx2-flow with cc -Itools/bench/hud-stubs tools/bench/hud_test.c
// Run in a scratch directory. No NVN or game binaries are required.
#define NX2_LOADER
#include <assert.h>
#include <sys/stat.h>
#include "../../loader/runtime/hud.c"
_Alignas(4096) u8 nx2_launch_scratch[960 * 1024];
u32 nx2_hdr_mode = 2, nx2_rumble_mode = 2;
u64 nx2_game_title_id;
static int submitted, fences, flushed, waited, timeout;
void nx2_log(const char *fmt, ...) { (void)fmt; }
void nx2_log_async(const char *fmt, ...) { (void)fmt; }
static void submit(void *q, int count, const u64 *handle) {
    assert(q && count == 1 && *handle == 42);
    ++submitted;
}
static void fence(void *q, void *s, int flags, int condition) {
    assert(q && s && !flags && !condition);
    ++fences;
}
static void flush(void *pool, s64 off, size_t bytes) {
    assert(pool && off == 0 && bytes == 81920);
    ++flushed;
}
static int poll(const void *sync, u64 duration) {
    assert(sync && !duration);
    ++waited;
    return timeout ? 2 : 0;
}
int main(void) {
    nx2_hud_start();
    assert(!nx2_hud_visible);
    mkdir("sdmc:", 0700);
    mkdir("sdmc:/nx2-flow", 0700);
    FILE *f = fopen("sdmc:/nx2-flow/menu.cfg", "wx");
    assert(f);
    fputs("game_diagnostics = on\r\n", f);
    fclose(f);
    nx2_hud_start();
    assert(nx2_hud_visible);
    f = fopen("sdmc:/nx2-flow/menu.cfg", "w");
    assert(f);
    fputs("game_diagnostics = off\r\n", f);
    fclose(f);
    nx2_hud_start();
    assert(!nx2_hud_visible);
    remove("sdmc:/nx2-flow/menu.cfg");
    const u32 chord = 0x330;
    for (ticks = 1; ticks < 3000000000ull; ticks += 100000000) {
        nx2_hud_buttons(0x300, 0);
        nx2_hud_buttons(0x030, 1);
    }
    assert(!nx2_hud_visible);
    nx2_hud_buttons(chord, 1);
    ticks += 3000000000ull; // A paused game cannot satisfy the hold.
    nx2_hud_buttons(chord, 1);
    for (int i = 1; i <= 50; i++) {
        ticks += 100000000;
        nx2_hud_buttons(chord, 1);
        nx2_hud_buttons(0, 0);
        assert(nx2_hud_visible == (i >= 20));
    }
    nx2_hud_buttons(0, 1);
    hud.ready = true;
    hud.scale = 2;
    hud.format = 61;
    hud.count = 1;
    hud.window = &hud;
    hud.memory = nx2_launch_scratch + SLOT;
    hud.slots[0].handle = 42;
    hud.QueueSubmitCommands = submit;
    hud.QueueFenceSync = fence;
    hud.MemoryPoolFlushMappedRange = flush;
    hud.SyncWait = poll;
    for (int i = 0; i <= 60; i++) nx2_hud_present(&hud, &hud, 0, ticks + (u64)i * 1000000000 / 60);
    assert(!strcmp(hud.line, " 60FPS  869MB HDR HD2"));
    assert(submitted == 61 && fences == 61 && flushed == 2 && queries == 4 && waited == 1);
    timeout = 1;
    ticks += 2000000000ull;
    nx2_hud_present(&hud, &hud, 0, ticks);
    assert(waited == 2 && submitted == 61 && flushed == 2);
    timeout = 0;
    tls[128] = 1;
    nx2_hud_present(&hud, &hud, 0, ticks);
    assert(waited == 2 && submitted == 61);
    tls[128] = 0;
    nx2_hud_visible = 0;
    for (int i = 0; i < 100000; i++) nx2_hud_present(&hud, &hud, 0, ++ticks);
    assert(submitted == 61 && fences == 61 && flushed == 2 && waited == 2 && queries == 6);
    puts("HUD config, two-second hold, release, per-player input, 60 FPS, fence skip and hidden path passed");
}
