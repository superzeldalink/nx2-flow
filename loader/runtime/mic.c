// A game's microphone streams, when it was given no microphone.
//
// nn::audio::InputStreamType is one pointer, to the SDK's own stream object: OpenInputStream sets it only when the stream opened, and
// CloseInputStream and GetInputStreamState look at it first (null: nothing to close; state 0, stopped). The rest don't look: each is
// `ldr x0, [x0]` and on into the stream object (sdk.img of Ocarina of Time, 0x1f5f90-0x1f6060). Started over Civ VII, a game doesn't
// get the console's audio device manager (auddmg:u, refused: result 1015): the port stands in for it (svc.c), so the game is told of
// no microphone and opens no stream. Ocarina of Time then, when Link hums, purges and restarts its two streams without asking whether
// they opened (main+336ee78: PurgeInputStream, PurgeInputStream, StartInputStream, StartInputStream), and ended reading address 0x340
// (2168-0002; log and console report, 2026-12-12 19:32). Here those calls, on a stream that never opened, do nothing: the stream stays
// what GetInputStreamState already says of it, stopped, with no frames. On an open stream each goes to the SDK's own, unchanged.
// These run on the game's threads: no C library in them (nx2_log is the port's own).
#ifdef __SWITCH2__
#include <switch.h>

#include <string.h>

#include "nx2.h"

typedef struct {
    void *impl;  // the SDK's stream object, or null: never opened (or closed)
} in_stream;
typedef struct {
    u64 w[3];  // GetInputStreamStatistics' answer: 24 bytes, given back through x8 (sdk 0x1f6fd0)
} in_stats;

static u32 (*real_start)(in_stream *);
static u32 (*real_stop)(in_stream *);
static u32 (*real_purge)(in_stream *);
static s32 (*real_read)(in_stream *, void *, s32);
static s32 (*real_filled)(const in_stream *);
static s32 (*real_free)(const in_stream *);
static s32 (*real_capacity)(const in_stream *);
static in_stats (*real_statistics)(in_stream *, bool);
static void (*real_set_gain)(in_stream *, float, s64);
static float (*real_get_gain)(const in_stream *);

static u32 said;  // one line in the log for each function, the first time it is given a stream that never opened
static const char *const names[] = {"StartInputStream", "StopInputStream", "PurgeInputStream", "ReadInputStream", "GetInputStreamFilledFrameCount",
                                    "GetInputStreamFreeFrameCount", "GetInputStreamCapacityFrameCount", "GetInputStreamStatistics", "SetInputStreamGain",
                                    "GetInputStreamGain"};
static void unopened(u32 k) {
    if (!(__atomic_fetch_or(&said, 1u << k, __ATOMIC_RELAXED) & 1u << k))
        nx2_log("[mic] %s on a microphone stream the game never opened (it was told of no microphone): answered as a stopped stream, with nothing\n",
                names[k]);
}

static u32 in_start(in_stream *s) {
    if (s && s->impl) return real_start(s);
    unopened(0);
    return 0;
}
static u32 in_stop(in_stream *s) {
    if (s && s->impl) return real_stop(s);
    unopened(1);
    return 0;
}
static u32 in_purge(in_stream *s) {
    if (s && s->impl) return real_purge(s);
    unopened(2);
    return 0;
}
static s32 in_read(in_stream *s, void *buffer, s32 frames) {
    if (s && s->impl) return real_read(s, buffer, frames);
    unopened(3);
    return 0;
}
static s32 in_filled(const in_stream *s) {
    if (s && s->impl) return real_filled(s);
    unopened(4);
    return 0;
}
static s32 in_free(const in_stream *s) {
    if (s && s->impl) return real_free(s);
    unopened(5);
    return 0;
}
static s32 in_capacity(const in_stream *s) {
    if (s && s->impl) return real_capacity(s);
    unopened(6);
    return 0;
}
static in_stats in_statistics(in_stream *s, bool reset) {
    if (s && s->impl) return real_statistics(s, reset);
    unopened(7);
    in_stats none = {{0, 0, 0}};
    return none;
}
static void in_set_gain(in_stream *s, float gain, s64 fade) {
    if (s && s->impl) {
        real_set_gain(s, gain, fade);
        return;
    }
    unopened(8);
}
static float in_get_gain(const in_stream *s) {
    if (s && s->impl) return real_get_gain(s);
    unopened(9);
    return 1.0f;
}

void *nx2_mic_override(const char *name) {
    if (strncmp(name, "_ZN2nn5audio", 12)) return NULL;
    static const struct {
        const char *name;
        void **real;
        void *with;
    } table[] = {
        {"_ZN2nn5audio16StartInputStreamEPNS0_15InputStreamTypeE", (void **)&real_start, in_start},
        {"_ZN2nn5audio15StopInputStreamEPNS0_15InputStreamTypeE", (void **)&real_stop, in_stop},
        {"_ZN2nn5audio16PurgeInputStreamEPNS0_15InputStreamTypeE", (void **)&real_purge, in_purge},
        {"_ZN2nn5audio15ReadInputStreamEPNS0_15InputStreamTypeEPvi", (void **)&real_read, in_read},
        {"_ZN2nn5audio30GetInputStreamFilledFrameCountEPKNS0_15InputStreamTypeE", (void **)&real_filled, in_filled},
        {"_ZN2nn5audio28GetInputStreamFreeFrameCountEPKNS0_15InputStreamTypeE", (void **)&real_free, in_free},
        {"_ZN2nn5audio32GetInputStreamCapacityFrameCountEPKNS0_15InputStreamTypeE", (void **)&real_capacity, in_capacity},
        {"_ZN2nn5audio24GetInputStreamStatisticsEPNS0_15InputStreamTypeEb", (void **)&real_statistics, in_statistics},
        {"_ZN2nn5audio18SetInputStreamGainEPNS0_15InputStreamTypeEfNS_8TimeSpanE", (void **)&real_set_gain, in_set_gain},
        {"_ZN2nn5audio18GetInputStreamGainEPKNS0_15InputStreamTypeE", (void **)&real_get_gain, in_get_gain},
    };
    for (u32 k = 0; k < sizeof table / sizeof *table; k++) {
        if (strcmp(table[k].name, name)) continue;
        void *real = nx2_symbol(name);
        if (!real) return NULL;  // (no module defines it: left to the loader, as before)
        *table[k].real = real;
        static int bound;
        if (!bound++) nx2_log("[mic] the game's microphone streams: a stream that never opened is answered as stopped (mic.c)\n");
        return table[k].with;
    }
    return NULL;
}
#endif
