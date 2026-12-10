// SPDX-License-Identifier: GPL-2.0-or-later
// How loud a Switch 2 game plays. A game started over a Switch title was reported to play quietly: the console's volume had to be
// all the way up (report, 2026-12-10). What is known: the game's SDK reaches the console's own audio renderer (aud:u is refused,
// the session of audren:u it is given instead is the same service, svc.c), as the process of the title it was started over; and a
// Switch 2 game asks things of it a Switch game doesn't (which device plays, how many channels it has, a "device output volume
// auto tune mode" that it turns on, a volume for each device by name). What the service answers, and what the game then sets, was
// in no log. So:
//   - what a game asks about its output and what it is told is said in the log (a few lines of each kind): the next log says
//     whether a device's volume, the channels or the mode is where the level goes;
//   - game.cfg's "volume" (a percentage, 100 when it isn't there: the menu's Advanced options, "Volume boost") is applied to
//     what the game plays: to the volume of the audio renderer's final mix (whatever the game sets there, times it), and to
//     the samples of an AudioOut (a game that mixes its own sound, as one made with Unity does), held to what 16 bits take.
//     Above 100 the loudest passages can be cut off at the top (the mix has no more room than its samples): it is a remedy, and
//     off unless asked for.
// These run on the game's threads: no host library in them (the settings are read where the imports are bound, on the port's own).
#if defined(__SWITCH2__) && defined(NX2_LOADER)
#include <switch.h>

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "nx2.h"

typedef struct {
    char name[0x100];
} Name;

static int (*r_list)(Name *, int), (*r_list_out)(Name *, int);
static u64 (*r_active)(Name *), (*r_active_out)(Name *);
static int (*r_channels)(void);
static void (*r_set_device)(const Name *, float);
static float (*r_get_device)(const Name *);
static void (*r_set_auto)(int);
static int (*r_is_auto)(void);
static int (*r_acquire)(void *, void *, int);
static void (*r_set_mix)(void *, float);
static float (*r_get_mix)(const void *);
static u32 (*r_add_sink)(void *, void *, void *, const s8 *, int, const char *);
static u32 (*r_append)(void *, void *);
static void *(*r_buffer)(const void *);
static u64 (*r_buffer_size)(const void *);
static int (*r_format)(const void *);

static u32 percent = 100;
static float gain(void) {
    return (float)percent / 100.0f;
}
static u64 thousandths(float v) {
    return v <= 0 ? 0 : v > 1000000.0f ? 1000000000ull : (u64)(v * 1000.0f + 0.5f);
}
// (a name of the game's memory, held to what a line of the log takes)
static const char *shown(const char *name, char *to, u32 room) {
    u32 k = 0;
    for (; name && k + 1 < room && name[k]; k++) to[k] = name[k] >= 32 && name[k] < 127 ? name[k] : '?';
    to[k] = 0;
    return to;
}
static int few(int *said, int most) {
    return __atomic_fetch_add(said, 1, __ATOMIC_RELAXED) < most;
}

static int list_said(const char *what, int (*real)(Name *, int), Name *names, int room, int *said) {
    const int n = real(names, room);
    if (few(said, 3)) {
        nx2_log("[audio] the game asks for %s (room for %d): %d\n", what, (s64)room, (s64)n);
        char b[48];
        for (int k = 0; names && k < n && k < room && k < 8; k++) nx2_log("[audio]   %d: \"%s\"\n", (s64)k, shown(names[k].name, b, sizeof b));
    }
    return n;
}
static int w_list(Name *names, int room) {
    static int said;
    return list_said("the names of the audio devices", r_list, names, room, &said);
}
static int w_list_out(Name *names, int room) {
    static int said;
    return list_said("the names of the audio output devices", r_list_out, names, room, &said);
}
static u64 w_active(Name *name) {
    static int said;
    const u64 r = r_active(name);
    char b[48];
    if (few(&said, 6)) nx2_log("[audio] the audio device that plays now: \"%s\"\n", shown(name ? name->name : NULL, b, sizeof b));
    return r;
}
static u64 w_active_out(Name *name) {
    static int said;
    const u64 r = r_active_out(name);
    char b[48];
    if (few(&said, 6)) nx2_log("[audio] the audio output device that plays now: \"%s\"\n", shown(name ? name->name : NULL, b, sizeof b));
    return r;
}
static int w_channels(void) {
    static int said;
    const int n = r_channels();
    if (few(&said, 6)) nx2_log("[audio] the channels of the device that plays now: %d\n", (s64)n);
    return n;
}
static void w_set_device(const Name *name, float volume) {
    static int said;
    char b[48];
    if (few(&said, 24)) nx2_log("[audio] the game sets the output volume of \"%s\" to %u/1000\n", shown(name ? name->name : NULL, b, sizeof b), thousandths(volume));
    r_set_device(name, volume);
}
static float w_get_device(const Name *name) {
    static int said;
    const float v = r_get_device(name);
    char b[48];
    if (few(&said, 12)) nx2_log("[audio] the output volume of \"%s\" is %u/1000\n", shown(name ? name->name : NULL, b, sizeof b), thousandths(v));
    return v;
}
static void w_set_auto(int on) {
    static int said;
    if (few(&said, 8)) nx2_log("[audio] the game turns the device output volume's auto tune mode %s\n", (on & 1) ? "on" : "off");
    r_set_auto(on & 1);
}
static int w_is_auto(void) {
    static int said;
    const int on = r_is_auto();
    if (few(&said, 8)) nx2_log("[audio] the device output volume's auto tune mode is %s\n", (on & 1) ? "on" : "off");
    return on;
}
static u32 w_add_sink(void *config, void *sink, void *mix, const s8 *input, int count, const char *name) {
    static int said;
    const u32 rc = r_add_sink(config, sink, mix, input, count, name);
    char b[48];
    if (few(&said, 4)) nx2_log("[audio] the game's audio renderer plays to the device \"%s\" over %d channels (result %x)\n", shown(name, b, sizeof b), (s64)count, (u64)rc);
    return rc;
}
// The final mix: all that the audio renderer plays passes through it, at a volume of the game's (1 when it sets none).
static int w_acquire(void *config, void *mix, int buffers) {
    static int said;
    const int got = r_acquire(config, mix, buffers);
    if (few(&said, 4))
        nx2_log("[audio] the game's audio renderer has its final mix, of %d buffers%s\n", (s64)buffers,
                !(got & 1) ? ": refused" : percent != 100 && r_set_mix ? ", its volume set by game.cfg's \"volume\"" : "");
    if ((got & 1) && percent != 100 && r_set_mix) r_set_mix(mix, gain());
    return got;
}
static void w_set_mix(void *mix, float volume) {
    static int said;
    if (few(&said, 12)) nx2_log("[audio] the game sets the final mix's volume to %u/1000%s\n", thousandths(volume), percent != 100 ? ", times game.cfg's \"volume\"" : "");
    r_set_mix(mix, percent != 100 ? volume * gain() : volume);
}
static float w_get_mix(const void *mix) {  // (the game's own figure back, should it step from what it reads)
    const float v = r_get_mix(mix);
    return percent != 100 ? v / gain() : v;
}
// An AudioOut's samples, as the game hands each buffer over: 16-bit ones are made louder here, each held to what 16 bits take.
static u32 w_append(void *out, void *buffer) {
    if (r_format(out) == 2) {  // (PcmInt16)
        s16 *s = r_buffer(buffer);
        const u64 n = r_buffer_size(buffer) / 2;
        const s32 g = (s32)(percent * 256 / 100);
        for (u64 k = 0; s && k < n; k++) {
            const s32 v = (s[k] * g) >> 8;
            s[k] = (s16)(v > 32767 ? 32767 : v < -32768 ? -32768 : v);
        }
    }
    return r_append(out, buffer);
}

// game.cfg's "volume": 100 when it isn't there, 25 to 800 otherwise.
void nx2_game_setting(const char *key, char *to, u64 room);  // game.c
static void settings(void) {
    static int read;
    if (read) return;
    read = 1;
    char said[16];
    nx2_game_setting("volume", said, sizeof said);
    const u32 v = (u32)strtoul(said, NULL, 10);
    if (said[0] && v >= 25 && v <= 800) percent = v;
    else if (said[0]) nx2_log("[audio] game.cfg's volume=%s isn't a percentage from 25 to 800: left at 100\n", said);
    if (percent != 100)
        nx2_log("[audio] game.cfg says volume=%u: what the game plays is made %s by that much (its audio renderer's final mix, and the samples of "
                "an AudioOut). Above 100 the loudest passages can be cut off at the top\n", (u64)percent, percent > 100 ? "louder" : "quieter");
}

void *nx2_volume_override(const char *name) {
    if (strncmp(name, "_ZN2nn5audio", 12)) return NULL;
    settings();
    static const struct {
        const char *name;
        void *mine, *real;
    } table[] = {
        {"_ZN2nn5audio19ListAudioDeviceNameEPNS0_15AudioDeviceNameEi", w_list, &r_list},
        {"_ZN2nn5audio25ListAudioOutputDeviceNameEPNS0_15AudioDeviceNameEi", w_list_out, &r_list_out},
        {"_ZN2nn5audio24GetActiveAudioDeviceNameEPNS0_15AudioDeviceNameE", w_active, &r_active},
        {"_ZN2nn5audio30GetActiveAudioOutputDeviceNameEPNS0_15AudioDeviceNameE", w_active_out, &r_active_out},
        {"_ZN2nn5audio41GetActiveAudioDeviceChannelCountForOutputEv", w_channels, &r_channels},
        {"_ZN2nn5audio26SetAudioDeviceOutputVolumeEPKNS0_15AudioDeviceNameEf", w_set_device, &r_set_device},
        {"_ZN2nn5audio26GetAudioDeviceOutputVolumeEPKNS0_15AudioDeviceNameE", w_get_device, &r_get_device},
        {"_ZN2nn5audio40SetDeviceOutputVolumeAutoTuneModeEnabledEb", w_set_auto, &r_set_auto},
        {"_ZN2nn5audio39IsDeviceOutputVolumeAutoTuneModeEnabledEv", w_is_auto, &r_is_auto},
        {"_ZN2nn5audio13AddDeviceSinkEPNS0_19AudioRendererConfigEPNS0_14DeviceSinkTypeEPNS0_12FinalMixTypeEPKaiPKc", w_add_sink, &r_add_sink},
        {"_ZN2nn5audio15AcquireFinalMixEPNS0_19AudioRendererConfigEPNS0_12FinalMixTypeEi", w_acquire, &r_acquire},
        {"_ZN2nn5audio17SetFinalMixVolumeEPNS0_12FinalMixTypeEf", w_set_mix, &r_set_mix},
        {"_ZN2nn5audio17GetFinalMixVolumeEPKNS0_12FinalMixTypeE", w_get_mix, &r_get_mix},
    };
    for (u32 k = 0; k < sizeof table / sizeof *table; k++) {
        if (strcmp(table[k].name, name)) continue;
        void *real = nx2_symbol(name);
        if (!real) return NULL;
        *(void **)table[k].real = real;
        // (the final mix's volume is set after it is acquired, whichever of the two the game binds first)
        if (!r_set_mix) r_set_mix = (void (*)(void *, float))nx2_symbol("_ZN2nn5audio17SetFinalMixVolumeEPNS0_12FinalMixTypeEf");
        return table[k].mine;
    }
    // (an AudioOut's samples: only when a volume is asked for, and the output is the SDK's own, not the silent one of audio2.c)
    if (percent != 100 && !strcmp(name, "_ZN2nn5audio20AppendAudioOutBufferEPNS0_8AudioOutEPNS0_14AudioOutBufferE")) {
        FILE *silent = fopen(NX2_F("silentaudio"), "rb");  // (gl2.c: then the output is the silent one)
        if (silent) {
            fclose(silent);
            return NULL;
        }
        r_append = (u32 (*)(void *, void *))nx2_symbol(name);
        r_buffer = (void *(*)(const void *))nx2_symbol("_ZN2nn5audio28GetAudioOutBufferDataPointerEPKNS0_14AudioOutBufferE");
        r_buffer_size = (u64 (*)(const void *))nx2_symbol("_ZN2nn5audio25GetAudioOutBufferDataSizeEPKNS0_14AudioOutBufferE");
        r_format = (int (*)(const void *))nx2_symbol("_ZN2nn5audio23GetAudioOutSampleFormatEPKNS0_8AudioOutE");
        if (r_append && r_buffer && r_buffer_size && r_format) return w_append;
    }
    return NULL;
}
#endif
