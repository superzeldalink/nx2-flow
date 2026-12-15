// The HUD checks the SDK mode on a device change. Welcome Tour's optional
// <folder>/rumblelog also measures command amplitudes.
// The reported amplitudes describe commands, not physical motor output.
#ifdef NX2_LOADER
#include <stdbool.h>
#include <stdio.h>
#include <string.h>
#include "nx2.h"
#ifdef __SWITCH2__
#include <switch.h>
#endif

extern int nx2_compat;
static void (*send_value)(const void *, const void *);
static u32 (*send_values)(const void *, const void *, int);
static u32 (*nx_mode)(bool *);
static u32 (*ounce_mounted)(bool *, const void *);

// Keep separate samples when the Joy-Con are detached or used individually.
typedef struct {
    u32 handle, active, low_min, low_max, high_min, high_max;
    bool used;
} Sample;
static Sample samples[2][16]; // single sends and the SDK mixer have independent counters
static u32 busy;
u32 nx2_rumble_mode;
static bool detailed;

// Query on a new device only. A controller pair differs in the actuator byte.
// Never poll the motor service from the display thread.
static void mode(const void *device) {
    static u32 previous;
    u32 handle;
    memcpy(&handle, device, sizeof handle);
    const u32 key = 1 + (handle & 0xffff);
    if (previous == key) return;
#ifdef __SWITCH2__
    if (*(const volatile u16 *)((const u8 *)armGetTls() + 0x100)) return;
    // Two active players may alternate handles on every tick.
    static u64 checked;
    const u64 now = armGetSystemTick();
    if (checked && now - checked < armNsToTicks(1000000000)) return;
    checked = now;
#endif
    previous = key;
    bool compat = false, mounted = false;
    u32 value = 0;
    if (!nx_mode(&compat) && !ounce_mounted(&mounted, device))
        value = compat || !mounted ? 1 : 2;
    __atomic_store_n(&nx2_rumble_mode, value, __ATOMIC_RELAXED);
}

static u32 amplitude(float value) {
    if (!(value > 0)) return 0;
    return value >= 1 ? 10000 : (u32)(value * 10000 + 0.5f);
}

static void observe(const void *device, const void *value, bool batch) {
    u32 handle;
    float bands[4];
    memcpy(&handle, device, sizeof handle);
    memcpy(bands, value, sizeof bands);
    Sample *s = samples[batch], *end = s + 16;
    while (s < end && s->used && s->handle != handle) ++s;
    if (s == end) return;
    const bool first = !s->used;
    s->used = true;
    s->handle = handle;
    const u32 low = amplitude(bands[0]), high = amplitude(bands[2]);
    if (low || high) {
        // Report the first send and a short preview, then groups of 256 per handle.
        if ((s->active & 255) == 1 || !s->active) {
            s->low_min = s->low_max = low;
            s->high_min = s->high_max = high;
        }
        if (low < s->low_min) s->low_min = low;
        if (low > s->low_max) s->low_max = low;
        if (high < s->high_min) s->high_min = high;
        if (high > s->high_max) s->high_max = high;
        ++s->active;
        if (s->active != 17 && (s->active & 255) != 1) return;
    } else if (!first) return;

    // Use result-returning queries. The public SDK wrapper can abort on a service error.
    bool compat = false, mounted = false;
    const u32 rc = nx_mode(&compat);
    const u32 device_rc = ounce_mounted(&mounted, device);
    __atomic_store_n(&nx2_rumble_mode, rc || device_rc ? 0 : compat || !mounted ? 1 : 2, __ATOMIC_RELAXED);
    nx2_log_async("[rumble] handle=%x active=%u nx_compat=%s rc=%x ounce_mounted=%s rc=%x low=%u..%u high=%u..%u /10000 source=%s\n",
            (u64)handle, (u64)s->active, rc ? "?" : compat ? "yes" : "no", (u64)rc,
            device_rc ? "?" : mounted ? "yes" : "no", (u64)device_rc,
            (u64)s->low_min, (u64)s->low_max, (u64)s->high_min, (u64)s->high_max, batch ? "batch" : "single");
}

static void observed_send(const void *device, const void *value) {
    send_value(device, value);
    // Never block another vibration send on sampling or logging.
    if ((!detailed && !__atomic_load_n(&nx2_hud_visible, __ATOMIC_RELAXED)) || !device || !value || __atomic_exchange_n(&busy, 1, __ATOMIC_ACQUIRE)) return;
    if (detailed) observe(device, value, false);
    else mode(device);
    __atomic_store_n(&busy, 0, __ATOMIC_RELEASE);
}

static u32 observed_batch(const void *devices, const void *values, int count) {
    const u32 rc = send_values(devices, values, count);
    // The SDK owns two parallel arrays until this call returns. Its mixer queues at most 12.
    if ((!detailed && !__atomic_load_n(&nx2_hud_visible, __ATOMIC_RELAXED)) || rc || !devices || !values || count < 1 || count > 12 || __atomic_exchange_n(&busy, 1, __ATOMIC_ACQUIRE)) return rc;
    if (!detailed) mode(devices);
    else for (int i = 0; i < count; ++i)
        observe((const u8 *)devices + 4 * i, (const u8 *)values + 16 * i, true);
    __atomic_store_n(&busy, 0, __ATOMIC_RELEASE);
    return rc;
}

static bool enabled(void) {
    if (nx2_compat) return false;
    FILE *f = nx2_game_title_id == 0x040057c02159a000ull ? fopen(NX2_F("rumblelog"), "rb") : NULL;
    detailed = f != NULL;
    if (f) fclose(f);
    // Keep the hooks available when the menu starts hidden. The send path
    // skips both queries until the player turns the HUD on.
    if (!nx_mode) nx_mode = nx2_symbol("_ZN2nn3hid6detail34IsVibrationNxCompatibleModeEnabledEPb");
    if (!ounce_mounted) ounce_mounted = nx2_symbol("_ZN2nn3hid6detail29IsOunceVibrationDeviceMountedEPbRKNS0_21VibrationDeviceHandleE");
    if (!nx_mode || !ounce_mounted) {
        if (detailed) nx2_log("[rumble] SDK queries unavailable, sampling disabled\n");
        return false;
    }
    return true;
}

void *nx2_rumble_override(const char *name) {
    if (!enabled()) return NULL;
    send_value = nx2_symbol(name);
    return send_value ? observed_send : NULL;
}

void *nx2_rumble_batch(void *original) {
    if (!original || !enabled()) return NULL;
    send_values = original;
    if (detailed) nx2_log("[rumble] SDK batch sampling enabled\n");
    return observed_batch;
}
#endif
