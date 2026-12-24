// A small, opaque strip copied onto the game's native present texture. One
// reusable command per back buffer. No graphics state changes or CPU readback.
#ifdef NX2_LOADER
#include <stdbool.h>
#include <stdio.h>
#include <string.h>
#include <switch.h>
#include "nx2.h"

u32 nx2_hud_visible = 1;
static u32 tracking, changing;
static u64 held, last;
static u32 owner, latched;

void nx2_hud_buttons(u64 buttons, u32 id) {
    const u32 chord = (1u << 8) | (1u << 9) | (1u << 4) | (1u << 5);
    const bool down = (buttons & chord) == chord;
    if (!down && !__atomic_load_n(&tracking, __ATOMIC_RELAXED)) return;
    if (__atomic_exchange_n(&changing, 1, __ATOMIC_ACQUIRE)) return;
    if (!down) {
        if (owner == id) {
            held = latched = 0;
            __atomic_store_n(&tracking, 0, __ATOMIC_RELAXED);
        }
    } else {
        const u64 now = armGetSystemTick();
        const u64 gap = armNsToTicks(500000000);
        if (!held || owner == id || now - last > gap) {
            if (!held || owner != id || (!latched && now - last > gap)) {
                held = now;
                owner = id;
                latched = 0;
                __atomic_store_n(&tracking, 1, __ATOMIC_RELAXED);
            }
            last = now;
            if (!latched && now - held >= armNsToTicks(2000000000ull)) {
                latched = 1;
                const u32 on = __atomic_xor_fetch(&nx2_hud_visible, 1, __ATOMIC_RELAXED);
                nx2_log_async("[hud] diagnostics %s for this run\n", on ? "on" : "off");
            }
        }
    }
    __atomic_store_n(&changing, 0, __ATOMIC_RELEASE);
}

enum { WIDTH = 256, HEIGHT = 20, BUFFERS = 4, SLOT = 131072, PIXELS = 98304 };
typedef struct { int x, y, z, w, h, d; } Region;
typedef struct {
    _Alignas(64) u8 command[2048], sync[256], control[4096];
    void *texture;
    u64 handle;
    u32 updated;
    bool initialized, fenced, submitted;
} Slot;
typedef struct {
    _Alignas(64) u8 pool[2048], builder[1024];
    Slot slots[BUFFERS];
    void *device, *window;
    u8 *memory;
    int count, format, scale;
    bool ready, failed, allocated;
    u64 since;
    u32 frames, generation;
    char line[28];
    void (*MemoryPoolBuilderSetDefaults)(void *);
    void (*MemoryPoolBuilderSetDevice)(void *, void *);
    void (*MemoryPoolBuilderSetStorage)(void *, void *, size_t);
    void (*MemoryPoolBuilderSetFlags)(void *, int);
    bool (*MemoryPoolInitialize)(void *, const void *);
    void (*MemoryPoolFinalize)(void *);
    u64 (*MemoryPoolGetBufferAddress)(const void *);
    void (*MemoryPoolFlushMappedRange)(void *, s64, size_t);
    bool (*CommandBufferInitialize)(void *, void *);
    void (*CommandBufferFinalize)(void *);
    void (*CommandBufferAddCommandMemory)(void *, const void *, s64, size_t);
    void (*CommandBufferAddControlMemory)(void *, void *, size_t);
    void (*CommandBufferBeginRecording)(void *);
    void (*CommandBufferBarrier)(void *, int);
    void (*CommandBufferCopyBufferToTexture)(void *, u64, const void *, const void *, const Region *, int);
    u64 (*CommandBufferEndRecording)(void *);
    void (*DeviceFinalizeCommandHandle)(void *, u64);
    bool (*SyncInitialize)(void *, void *);
    void (*SyncFinalize)(void *);
    int (*SyncWait)(const void *, u64);
    void (*QueueSubmitCommands)(void *, int, const u64 *);
    void (*QueueFenceSync)(void *, void *, int, int);
} Hud;

// read_test finishes before starting the SDK. Keep pool pages disjoint from
// objects and control memory, even when the loader is only 4 KiB aligned.
#define hud (*(Hud *)(void *)nx2_launch_scratch)
_Static_assert(sizeof(Hud) + (BUFFERS + 1) * SLOT <= sizeof nx2_launch_scratch, "HUD scratch");
_Static_assert(WIDTH * HEIGHT * 4 * sizeof(u32) <= PIXELS, "strip size");

void nx2_hud_start(void) {
    memset(&hud, 0, sizeof hud);
    nx2_hud_visible = 1;
    FILE *f = fopen("sdmc:/nx2-flow/menu.cfg", "rb");
    if (f) {
        char line[256];
        while (fgets(line, sizeof line, f)) {
            char value[8];
            if (sscanf(line, " game_diagnostics = %7s", value) == 1) nx2_hud_visible = strcmp(value, "off") != 0;
        }
        fclose(f);
    }
    nx2_log("[hud] diagnostics %s at launch, hold ZL+ZR+both sticks for 2 s\n", nx2_hud_visible ? "on" : "off");
}

static bool complete(const Slot *s) {
    return !s->submitted || (unsigned)hud.SyncWait(s->sync, 0) <= 1;
}
void nx2_hud_close(void *window) {
    if (!window || window != hud.window) return;
    hud.window = NULL;
    for (int i = 0; i < hud.count; i++) {
        Slot *s = hud.slots + i;
        if (!complete(s)) {
            // The driver can still be reading these pages. Leave them alone.
            hud.failed = true;
            return;
        }
        if (s->handle && hud.DeviceFinalizeCommandHandle) hud.DeviceFinalizeCommandHandle(hud.device, s->handle);
        if (s->initialized) hud.CommandBufferFinalize(s->command);
        if (s->fenced) hud.SyncFinalize(s->sync);
    }
    if (hud.allocated) hud.MemoryPoolFinalize(hud.pool);
    memset(&hud, 0, sizeof hud);
}
void nx2_hud_window(void *(*get)(void *, const char *), void *device, void *window, void *builder) {
    if (!device || !window || !builder || hud.window || hud.failed || !get) return;
    int (*count)(const void *) = get(device, "nvnWindowBuilderGetNumTextures");
    void *(*texture)(const void *, int) = get(device, "nvnWindowBuilderGetTexture");
    int (*width)(const void *) = get(device, "nvnTextureGetWidth");
    int (*height)(const void *) = get(device, "nvnTextureGetHeight");
    int (*format)(const void *) = get(device, "nvnTextureGetFormat");
    if (!count || !texture || !width || !height || !format) return;
    const int n = count(builder);
    if (n < 1 || n > BUFFERS) return;
    for (int i = 0; i < n; ++i) {
        void *t = texture(builder, i);
        if (!t || width(t) < 640 || height(t) < 360) return;
        const int f = format(t);
        if (i && f != hud.format) return;
        if (f != 37 && f != 56 && f != 61 && f != 154) {
            nx2_log_async("[hud] unsupported present format %u\n", (u64)f);
            return;
        }
        hud.slots[i].texture = t;
        hud.format = f;
        hud.scale = width(t) >= 2560 ? 2 : 1;
    }
#define LOAD(fn) if (!(hud.fn = get(device, "nvn" #fn))) return
    LOAD(MemoryPoolBuilderSetDefaults);
    LOAD(MemoryPoolBuilderSetDevice);
    LOAD(MemoryPoolBuilderSetStorage);
    LOAD(MemoryPoolBuilderSetFlags);
    LOAD(MemoryPoolInitialize);
    LOAD(MemoryPoolFinalize);
    LOAD(MemoryPoolGetBufferAddress);
    LOAD(MemoryPoolFlushMappedRange);
    LOAD(CommandBufferInitialize);
    LOAD(CommandBufferFinalize);
    LOAD(CommandBufferAddCommandMemory);
    LOAD(CommandBufferAddControlMemory);
    LOAD(CommandBufferBeginRecording);
    LOAD(CommandBufferBarrier);
    LOAD(CommandBufferCopyBufferToTexture);
    LOAD(CommandBufferEndRecording);
    LOAD(SyncInitialize);
    LOAD(SyncWait);
    LOAD(SyncFinalize);
    LOAD(QueueSubmitCommands);
    LOAD(QueueFenceSync);
#undef LOAD
    hud.DeviceFinalizeCommandHandle = get(device, "nvnDeviceFinalizeCommandHandle");
    hud.count = n;
    hud.device = device;
    hud.window = window;
    nx2_log_async("[hud] %u present textures, format %u, width %u\n", (u64)n, (u64)hud.format, (u64)width(hud.slots[0].texture));
}

static bool prepare(void) {
    hud.memory = (void *)(((uintptr_t)(&hud + 1) + SLOT - 1) & ~(uintptr_t)(SLOT - 1));
    hud.MemoryPoolBuilderSetDevice(hud.builder, hud.device);
    hud.MemoryPoolBuilderSetDefaults(hud.builder);
    hud.MemoryPoolBuilderSetFlags(hud.builder, 0x24); // CPU cached, GPU cached
    hud.MemoryPoolBuilderSetStorage(hud.builder, hud.memory, hud.count * SLOT);
    if (!hud.MemoryPoolInitialize(hud.pool, hud.builder)) return false;
    hud.allocated = true;
    const u64 base = hud.MemoryPoolGetBufferAddress(hud.pool);
    if (!base) return false;
    const Region area = {16 * hud.scale, 16 * hud.scale, 0, WIDTH * hud.scale, HEIGHT * hud.scale, 1};
    for (int i = 0; i < hud.count; ++i) {
        Slot *s = hud.slots + i;
        if (!(s->fenced = hud.SyncInitialize(s->sync, hud.device))) return false;
        if (!(s->initialized = hud.CommandBufferInitialize(s->command, hud.device))) return false;
        hud.CommandBufferAddCommandMemory(s->command, hud.pool, i * SLOT + PIXELS, SLOT - PIXELS);
        hud.CommandBufferAddControlMemory(s->command, s->control, sizeof s->control);
        hud.CommandBufferBeginRecording(s->command);
        hud.CommandBufferBarrier(s->command, 1);
        hud.CommandBufferCopyBufferToTexture(s->command, base + i * SLOT, s->texture, NULL, &area, 0);
        s->handle = hud.CommandBufferEndRecording(s->command);
        if (!s->handle) return false;
    }
    return true;
}

// Five columns, seven rows. The label fits even with a three-digit frame rate.
static const u8 font[91][5] = {
    ['0']={62,65,65,65,62}, ['1']={0,66,127,64,0}, ['2']={98,81,73,73,70},
    ['3']={34,65,73,73,54}, ['4']={24,20,18,127,16}, ['5']={39,69,69,69,57},
    ['6']={62,73,73,73,50}, ['7']={1,113,9,5,3}, ['8']={54,73,73,73,54},
    ['9']={38,73,73,73,62}, ['-']={8,8,8,8,8}, ['B']={127,73,73,73,54},
    ['D']={127,65,65,34,28}, ['F']={127,9,9,9,1}, ['H']={127,8,8,8,127},
    ['M']={127,2,12,2,127}, ['N']={127,2,4,8,127}, ['P']={127,9,9,9,6},
    ['R']={127,9,25,41,70}, ['S']={38,73,73,73,50}, ['X']={99,20,8,20,99}
};
static void number(char *end, int width, u32 value) {
    while (width-- && value) {
        *--end = '0' + value % 10;
        value /= 10;
    }
}
static void sample(u64 now, u64 elapsed) {
    u64 total = 0, used = 0;
    memcpy(hud.line, "   FPS     MB --- ---", 22);
    if (elapsed && elapsed < 2000000000ull) {
        const u64 fps = (hud.frames * 1000000000ull + elapsed / 2) / elapsed;
        number(hud.line + 3, 3, fps > 999 ? 999 : fps);
    } else memcpy(hud.line, " --", 3);
    if (!svcGetInfo(&total, InfoType_TotalMemorySize, CUR_PROCESS_HANDLE, 0) &&
        !svcGetInfo(&used, InfoType_UsedMemorySize, CUR_PROCESS_HANDLE, 0) && total >= used) {
        const u64 free_mb = (total - used) >> 20;
        number(hud.line + 11, 4, free_mb > 9999 ? 9999 : free_mb);
        if (!free_mb) hud.line[10] = '0';
    } else memcpy(hud.line + 7, "----", 4);
    const u32 hdr = __atomic_load_n(&nx2_hdr_mode, __ATOMIC_RELAXED);
    const u32 rumble = __atomic_load_n(&nx2_rumble_mode, __ATOMIC_RELAXED);
    if (hdr) memcpy(hud.line + 14, hdr == 2 ? "HDR" : "SDR", 3);
    if (rumble) memcpy(hud.line + 18, rumble == 2 ? "HD2" : " NX", 3);
    hud.since = now;
    hud.frames = 0;
    ++hud.generation;
}
static void paint(int index) {
    u32 *pixels = (u32 *)(hud.memory + SLOT * index);
    const bool ten = hud.format == 61;
    const u32 bg = ten ? 0xc4010040 : 0xff241910;
    const u32 white = ten ? 0xe4892248 : 0xfff9f6f0;
    const u32 accent = ten ? 0xe338c530 : hud.format == 154 ? 0xff4cebc3 : 0xffc3eb4c;
    const int pitch = WIDTH * hud.scale, block = 2 * hud.scale;
    const int size = pitch * HEIGHT * hud.scale;
    for (int i = 0; i < size; ++i) pixels[i] = bg;
    for (int i = 0; i < 21; ++i) {
        const u32 color = (i < 3 || (i >= 7 && i < 11) || i >= 14) ? accent : white;
        for (int x = 0; x < 5; ++x) {
            const u8 bits = font[(u8)hud.line[i]][x];
            for (int y = 0; y < 7; ++y) {
                if (!(bits & (1 << y))) continue;
                // Metroid Prime 4 Edition presents the diagnostic strip bottom-up.
                const int line = nx2_game_title_id == 0x040019a01e2f2001ULL ? 6 - y : y;
                u32 *p = pixels + ((3 + line * 2) * pitch + 3 + i * 12 + x * 2) * hud.scale;
                for (int row = 0; row < block; row++, p += pitch)
                    for (int col = 0; col < block; col++) p[col] = color;
            }
        }
    }
    hud.MemoryPoolFlushMappedRange(hud.pool, index * SLOT, size * sizeof(u32));
}
void nx2_hud_present(void *queue, void *window, u32 index, u64 tick) {
    if (window != hud.window || index >= (u32)hud.count || hud.failed) return;
    if (!__atomic_load_n(&nx2_hud_visible, __ATOMIC_RELAXED)) {
        hud.since = 0;
        return;
    }
    // As in log.c, skip extra system calls in an SDK critical section.
    if (*(const volatile u16 *)((const u8 *)armGetTls() + 0x100)) return;
    if (!hud.ready) {
        hud.ready = prepare();
        if (!hud.ready) {
            hud.failed = true;
            nx2_log_async("[hud] NVN setup failed, continuing without diagnostics\n");
            return;
        }
        nx2_log_async("[hud] using launch scratch for %u cached commands\n", (u64)hud.count);
    }
    const u64 elapsed = hud.since ? armTicksToNs(tick - hud.since) : 0;
    ++hud.frames;
    if (!hud.since || elapsed >= 1000000000ull) sample(tick, elapsed);
    Slot *s = hud.slots + index;
    if (s->updated != hud.generation) {
        if (!complete(s)) return;
        paint(index);
        s->updated = hud.generation;
    }
    hud.QueueSubmitCommands(queue, 1, &s->handle);
    hud.QueueFenceSync(queue, s->sync, 0, 0);
    s->submitted = true;
}
#endif
