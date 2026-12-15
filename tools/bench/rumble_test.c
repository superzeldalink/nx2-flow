// Run in a scratch folder after compiling with -DNX2_LOADER -Iloader/runtime and loader/runtime/rumble.c.
#include <assert.h>
#include <stdbool.h>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>
#include "nx2.h"

int nx2_compat;
u32 nx2_hud_visible;
u64 nx2_game_title_id;
static bool legacy, fail, missing;
static u32 calls, logs, checks, handle;
static float bands[4] = {0, 160, 0, 320};
static const char *want_mode, *want_mounted;
static u32 count, lo, hi;
static u32 devices[] = {0x2004, 0x12004};
static float values[][4] = {{.25f, 160, .5f, 320}, {.75f, 160, .125f, 320}};
static u32 batch_calls, batch_rc, batch_logs;
static bool batching;

static u32 send_batch(const void *ids, const void *data, int n) {
    assert(ids == devices && data == values && n == 2);
    ++batch_calls;
    return batch_rc;
}

const char *nx2_file(const char *name) {
    assert(!strcmp(name, "rumblelog"));
    return name;
}
static void send(const void *device, const void *value) {
    assert(device == &handle && value == bands);
    ++calls;
}
static u32 mode(bool *out) {
    ++checks;
    *out = legacy;
    return fail ? 1 : 0;
}
static u32 mounted(bool *out, const void *device) {
    assert(device == (batching ? &devices[batch_logs % 2] : &handle));
    *out = batching || handle != 7;
    return fail ? 2 : 0;
}
void *nx2_symbol(const char *name) {
    if (!strcmp(name, "send")) return send;
    if (strstr(name, "IsVibrationNxCompatibleModeEnabled")) return mode;
    assert(strstr(name, "IsOunceVibrationDeviceMounted"));
    return missing ? NULL : mounted;
}
void nx2_log(const char *fmt, ...) { assert(strstr(fmt, missing ? "unavailable" : "batch sampling enabled")); }
void nx2_log_async(const char *fmt, ...) {
    va_list ap;
    va_start(ap, fmt);
    u32 i = batch_logs % 2;
    assert(va_arg(ap, u64) == (batching ? devices[i] : handle));
    assert(va_arg(ap, u64) == count);
    assert(!strcmp(va_arg(ap, const char *), want_mode));
    assert(va_arg(ap, u64) == (fail ? 1 : 0));
    assert(!strcmp(va_arg(ap, const char *), want_mounted));
    assert(va_arg(ap, u64) == (fail ? 2 : 0));
    if (batching) {
        u32 low = i ? 7500 : 2500, high = i ? 1250 : 5000;
        assert(va_arg(ap, u64) == low && va_arg(ap, u64) == low);
        assert(va_arg(ap, u64) == high && va_arg(ap, u64) == high);
        ++batch_logs;
    } else {
        assert(va_arg(ap, u64) == lo && va_arg(ap, u64) == hi);
        assert(va_arg(ap, u64) == 0 && va_arg(ap, u64) == 0);
    }
    assert(!strcmp(va_arg(ap, const char *), batching ? "batch" : "single"));
    va_end(ap);
    ++logs;
}
int main(void) {
    nx2_game_title_id = 0x040057c02159a000ull;
    FILE *flag = fopen("rumblelog", "wx");
    assert(flag);
    fclose(flag);
    missing = true;
    assert(!nx2_rumble_override("send"));
    assert(!nx2_rumble_batch(send_batch));
    missing = false;
    nx2_game_title_id++;
    assert(nx2_rumble_override("send"));
    assert(nx2_rumble_batch(send_batch));
    nx2_game_title_id--;
    nx2_compat = 1;
    assert(!nx2_rumble_override("send"));
    assert(!nx2_rumble_batch(send_batch));
    nx2_compat = 0;
    void (*wrapped)(const void *, const void *) = nx2_rumble_override("send");
    assert(wrapped);
    handle = 3;
    want_mode = "no";
    want_mounted = "yes";
    for (int i = 0; i < 100; ++i) wrapped(&handle, bands);
    assert(logs == 1 && calls == 100);
    for (count = 1; count <= 257; ++count) {
        bands[0] = count == 2 ? 0.75f : 0.25f;
        lo = 2500;
        hi = count == 1 ? lo : 7500;
        wrapped(&handle, bands);
        assert(bands[0] == (count == 2 ? 0.75f : 0.25f));
    }
    assert(logs == 4 && calls == 357);
    legacy = true;
    want_mode = "yes";
    want_mounted = "no";
    handle = 7;
    count = 1;
    hi = lo;
    wrapped(&handle, bands);
    fail = true;
    want_mode = want_mounted = "?";
    handle = 0x10003;
    wrapped(&handle, bands);
    assert(calls == 359 && checks == 6 && logs == 6);
    assert(!nx2_rumble_batch(NULL));
    u32 (*batch)(const void *, const void *, int) = nx2_rumble_batch(send_batch);
    assert(batch);
    batching = true;
    fail = legacy = false;
    want_mode = "no";
    want_mounted = "yes";
    float original[2][4];
    memcpy(original, values, sizeof values);
    batch_rc = 0x1234;
    assert(batch(devices, values, 2) == batch_rc && !batch_logs);
    batch_rc = 0;
    for (count = 1; count <= 257; ++count) assert(!batch(devices, values, 2));
    assert(batch_calls == 258 && batch_logs == 6 && checks == 12);
    assert(!memcmp(original, values, sizeof values) && devices[0] == 0x2004 && devices[1] == 0x12004);
    assert(!remove("rumblelog"));
    batching = legacy = fail = false;
    handle = 3;
    wrapped = nx2_rumble_override("send");
    assert(wrapped);
    unsigned before = checks, logged = logs;
    wrapped(&handle, bands);
    assert(checks == before);
    nx2_hud_visible = 1;
    for (int i = 0; i < 500; i++) wrapped(&handle, bands);
    assert(nx2_rumble_mode == 2 && checks == before + 1 && logs == logged);
    handle = 7;
    wrapped(&handle, bands);
    assert(nx2_rumble_mode == 1 && checks == before + 2 && logs == logged);
    puts("PASS: single and batch sends, two controllers, activation, sampling, compatibility and error propagation");
}
