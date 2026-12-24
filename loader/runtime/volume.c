// SPDX-License-Identifier: GPL-2.0-or-later
// Keep device tuning and applet balance under game control, except for a game that asks
// for no device tuning at all: the auto tune mode is turned on for it. Read host levels once
// when imports are bound; the wrappers on game threads call only the game's SDK.
// Only an explicit game.cfg volume other than 100 scales the final mix and AudioOut PCM.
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
static int (*r_out_channels)(const void *), (*r_out_rate)(const void *);
static u64 (*r_buffer_room)(const void *);

static u32 percent = 100;
static u64 (*r_get_balance)(float *, float *);
static u64 (*r_set_balance)(float, float);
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

// Loader thread only. A six-channel renderer can still feed a stereo output.
// Query the applet and device independently, without writing system settings.
static void host_levels(void) {
    float main = 0, library = 0, master = 0;
    Service *ctl = appletGetServiceSession_AudioController();
    if (ctl && serviceIsActive(ctl)) {
        Result rc = appletGetExpectedMasterVolume(&main, &library);
        if (R_SUCCEEDED(rc))
            nx2_log("[audio-check] expected applet volume /1000: main %u, library %u\n", thousandths(main), thousandths(library));
        else nx2_log("[audio-check] expected applet volume unavailable: %x\n", (u64)rc);
    } else nx2_log("[audio-check] no host audio controller\n");
    Result rc = audctlInitialize();
    if (R_FAILED(rc)) {
        nx2_log("[audio-check] audio controls unavailable: %x\n", (u64)rc);
        return;
    }
    rc = audctlGetSystemOutputMasterVolume(&master);
    if (R_SUCCEEDED(rc)) nx2_log("[audio-check] system master %u/1000\n", thousandths(master));
    else nx2_log("[audio-check] system master unavailable: %x\n", (u64)rc);
    AudioTarget target = AudioTarget_Invalid;
    rc = audctlGetActiveOutputTarget(&target);
    if (R_SUCCEEDED(rc) && target != AudioTarget_Invalid) {
        AudioOutputMode mode = AudioOutputMode_Invalid;
        s32 level = -1, max = -1;
        Result mr = audctlGetAudioOutputMode(&mode, target);
        Result lr = audctlGetTargetVolume(&level, target);
        Result xr = audctlGetTargetVolumeMax(&max);
        nx2_log("[audio-check] target %u, mode %u (1 mono, 2 stereo, 3 surround, 4 auto), level %d/%d; results %x/%x/%x\n",
                (u64)target, (u64)mode, (s64)level, (s64)max, (u64)mr, (u64)lr, (u64)xr);
    } else nx2_log("[audio-check] active target unavailable: %x\n", (u64)rc);
    audctlExit();
}

static u64 w_get_balance(float *main, float *library) {
    static int said;
    u64 result = r_get_balance(main, library);
    if (main && library && few(&said, 8))
        nx2_log("[audio-check] game read balance /1000: main %u, library %u\n", thousandths(*main), thousandths(*library));
    return result;
}
static u64 w_set_balance(float main, float library) {
    static int said;
    if (few(&said, 8))
        nx2_log("[audio-check] game requests balance /1000: main %u, library %u\n", thousandths(main), thousandths(library));
    return r_set_balance(main, library);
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
    r_set_auto(on);
    if (few(&said, 8))
        nx2_log("[audio-check] device auto tune: requested %d, read back %d\n",
                (s64)(on & 1), r_is_auto ? (s64)(r_is_auto() & 1) : (s64)-1);
}
static int w_is_auto(void) {
    static int said;
    const int on = r_is_auto();
    if (few(&said, 8)) nx2_log("[audio] the device output volume's auto tune mode is %s\n", (on & 1) ? "on" : "off");
    return on;
}
// Metroid Prime 4 never touches the devices' volumes, where the other games end with the auto tune mode on: without it the
// speaker stays at 1000/1000. Turned on once, on the game's thread, as those games do after they add their sink.
static void auto_for_game(void) {
    static int done;
    if (r_set_auto || r_set_device || __atomic_exchange_n(&done, 1, __ATOMIC_RELAXED)) return;
    void (*set)(int) = (void (*)(int))nx2_symbol("_ZN2nn5audio40SetDeviceOutputVolumeAutoTuneModeEnabledEb");
    int (*is)(void) = (int (*)(void))nx2_symbol("_ZN2nn5audio39IsDeviceOutputVolumeAutoTuneModeEnabledEv");
    float (*get)(const Name *) = (float (*)(const Name *))nx2_symbol("_ZN2nn5audio26GetAudioDeviceOutputVolumeEPKNS0_15AudioDeviceNameE");
    if (!set || !is || !get) {
        nx2_log("[audio] the game sets no device's volume, and its SDK has no auto tune mode\n");
        return;
    }
    static const Name speaker = {"AudioBuiltInSpeakerOutput"};
    const u64 before = thousandths(get(&speaker));
    set(1);
    nx2_log("[audio] the game sets no device's volume: auto tune mode turned on for it (read back %d); the speaker's was %u/1000, is %u/1000\n",
            (s64)(is() & 1), before, thousandths(get(&speaker)));
}
static u32 w_add_sink(void *config, void *sink, void *mix, const s8 *input, int count, const char *name) {
    static int said;
    const u32 rc = r_add_sink(config, sink, mix, input, count, name);
    char b[48];
    if (few(&said, 4)) nx2_log("[audio] the game's audio renderer plays to the device \"%s\" over %d channels (result %x)\n", shown(name, b, sizeof b), (s64)count, (u64)rc);
    if (!rc && input && count > 0 && count <= 6) {
        static int maps;
        if (few(&maps, 4)) {
            s64 ch[6] = {-1, -1, -1, -1, -1, -1};
            for (int i = 0; i < count; ++i) ch[i] = input[i];
            nx2_log("[audio-check] sink input indices: %d %d %d %d %d %d\n", ch[0], ch[1], ch[2], ch[3], ch[4], ch[5]);
        }
    }
    if (!rc) auto_for_game();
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
// An AudioOut's samples, as the game hands each buffer over. The first few are said in the log as they are: what the console's
// output is (rate, channels, format, as the service answered when it was opened), where the game's samples lie (the kind of
// memory, for the service reads them there itself) and what they look like. (A game made with Unity was heard as noise through an
// AudioOut, 2026-12-10: whether it mixes other channels or another format than the output has is read from these lines.)
static void append_said(void *out, void *buffer) {
    static int said, loud, loud_said;
    const int nth = __atomic_fetch_add(&said, 1, __ATOMIC_RELAXED);
    // (the first three as they come, which are often silence; then the first three that are not silent, and three more once 400 of
    // those have gone by. 2026-12-10: the six said by their number alone were all zeros, and told nothing about the noise heard)
    if (nth >= 3 && __atomic_load_n(&loud_said, __ATOMIC_RELAXED) >= 6) return;
    const s16 *s = r_buffer ? r_buffer(buffer) : NULL;
    const u64 size = r_buffer_size ? r_buffer_size(buffer) : 0, room = r_buffer_room ? r_buffer_room(buffer) : 0;
    int nth_loud = -1;
    if (nth >= 3) {
        if (!s || size < 64 || size > (1u << 20)) return;
        u64 some = 0;
        for (u64 k = 0; k < size / 2 && some < 64; k++) some += s[k] != 0;
        if (some < 64) return;
        nth_loud = __atomic_fetch_add(&loud, 1, __ATOMIC_RELAXED);
        if (!(nth_loud < 3 || (nth_loud >= 400 && nth_loud < 403))) return;
        __atomic_fetch_add(&loud_said, 1, __ATOMIC_RELAXED);
    }
    MemoryInfo info = {0};
    u32 page = 0;
    const u32 rc = s ? svcQueryMemory(&info, &page, (u64)s) : 1;
    nx2_log("[audio] AudioOut buffer %d%s: the output is %d Hz, %d channels, format %d (2 is 16-bit); %u bytes of samples (room %u) at %p: "
            "memory of type %x, attribute %x, access %x (answer %x)\n",
            (s64)nth, nth_loud >= 0 ? " (not silent)" : "", (s64)(r_out_rate ? r_out_rate(out) : -1), (s64)(r_out_channels ? r_out_channels(out) : -1),
            (s64)r_format(out), size, room, s, (u64)info.type, (u64)info.attr, (u64)info.perm, (u64)rc);
    if (!s || rc || !(info.perm & Perm_R) || size < 64) return;
    const u64 n = size / 2;
    u64 nonzero_a = 0, nonzero_b = 0, level = 0, step = 0, first = n;
    s32 peak = 0;
    for (u64 k = 0; k < n; k++) {
        const s32 v = s[k] < 0 ? -s[k] : s[k];
        if (v > peak) peak = v;
        if (s[k]) *(k < n / 2 ? &nonzero_a : &nonzero_b) += 1;
        if (s[k] && first == n) first = k;
        level += (u64)v;
        if (k + 2 < n) step += (u64)(s[k + 2] > s[k] ? s[k + 2] - s[k] : s[k] - s[k + 2]);
    }
    nx2_log("[audio]   as 16-bit: %u of the first half's %u are not zero, %u of the second half's; the largest %u\n", nonzero_a, n / 2, nonzero_b, (u64)peak);
    // (sound in 16 bits changes little from one sample of a channel to the next: the steps sum to less than the samples do. Noise,
    // or samples of another format read as 16 bits, step about as far as they reach)
    nx2_log("[audio]   as 16-bit, two channels: the samples sum to %u, the steps from each to the same channel's next to %u (%u hundredths of it)\n", level, step,
            level ? step * 100 / level : 0);
    // (the same bytes as 32-bit float samples: zero, of a size sound has (2^-40 to 4), or neither)
    const u32 *w = (const u32 *)s;
    u64 zero = 0, sound = 0, other = 0;
    for (u64 k = 0; k < size / 4; k++) {
        const u32 e = w[k] >> 23 & 0xFF;
        if (!(w[k] << 1)) zero++;
        else if (e >= 87 && e <= 129) sound++;
        else other++;
    }
    nx2_log("[audio]   as 32-bit float: %u are zero, %u of a size sound has, %u neither\n", zero, sound, other);
    // (what lies behind the buffer, as far again: a game that mixes more than the output takes writes there)
    if ((u64)s + 2 * size <= info.addr + info.size) {
        const u32 *more = (const u32 *)((const u8 *)s + size);
        u64 mzero = 0, msound = 0, mother = 0;
        for (u64 k = 0; k < size / 4; k++) {
            const u32 e = more[k] >> 23 & 0xFF;
            if (!(more[k] << 1)) mzero++;
            else if (e >= 87 && e <= 129) msound++;
            else mother++;
        }
        nx2_log("[audio]   the %u bytes behind it, as 32-bit float: %u are zero, %u of a size sound has, %u neither\n", size, mzero, msound, mother);
    }
    for (int part = 0; part < 2; part++) {
        const s16 *p = s + (part ? (n / 2) & ~1ull : 0);
        nx2_log("[audio]   %s: %d %d %d %d %d %d %d %d %d %d %d %d %d %d %d %d\n", part ? "from its middle" : "its first", (s64)p[0], (s64)p[1], (s64)p[2],
                (s64)p[3], (s64)p[4], (s64)p[5], (s64)p[6], (s64)p[7], (s64)p[8], (s64)p[9], (s64)p[10], (s64)p[11], (s64)p[12], (s64)p[13], (s64)p[14],
                (s64)p[15]);
    }
    if (first + 16 <= n) {
        const u32 *h = (const u32 *)(s + (first & ~1ull));
        nx2_log("[audio]   from its first that is not zero (sample %u), as words: %x %x %x %x %x %x %x %x\n", first, (u64)h[0], (u64)h[1], (u64)h[2], (u64)h[3],
                (u64)h[4], (u64)h[5], (u64)h[6], (u64)h[7]);
    }
}
// 16-bit samples are made louder here when a volume is asked for, each held to what 16 bits take.
static u32 w_append(void *out, void *buffer) {
    append_said(out, buffer);
    if (percent != 100 && r_format(out) == 2) {  // (PcmInt16)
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
    nx2_log("[audio-check] gain %u percent; device auto tune: game control\n", (u64)percent);
    host_levels();
    if (percent != 100)
        nx2_log("[audio] game.cfg says volume=%u: what the game plays is made %s by that much (its audio renderer's final mix, and the samples of "
                "an AudioOut). Above 100 the loudest passages can be cut off at the top\n", (u64)percent, percent > 100 ? "louder" : "quieter");
}

void *nx2_volume_override(const char *name) {
    if (!strcmp(name, "_ZN2nn2oe24GetExpectedVolumeBalanceEPfS1_") || !strcmp(name, "_ZN2nn2oe24SetExpectedVolumeBalanceEff")) {
        settings();
        void *real = nx2_symbol(name);
        if (!real) return NULL;
        if (strstr(name, "GetExpected")) {
            r_get_balance = real;
            return w_get_balance;
        }
        r_set_balance = real;
        return w_set_balance;
    }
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
    // (an AudioOut's samples: when the output is the SDK's own, not the silent one of audio2.c)
    if (!strcmp(name, "_ZN2nn5audio20AppendAudioOutBufferEPNS0_8AudioOutEPNS0_14AudioOutBufferE")) {
        FILE *silent = fopen(NX2_F("silentaudio"), "rb");  // (gl2.c: then the output is the silent one)
        if (silent) {
            fclose(silent);
            return NULL;
        }
        r_append = (u32 (*)(void *, void *))nx2_symbol(name);
        r_buffer = (void *(*)(const void *))nx2_symbol("_ZN2nn5audio28GetAudioOutBufferDataPointerEPKNS0_14AudioOutBufferE");
        r_buffer_size = (u64 (*)(const void *))nx2_symbol("_ZN2nn5audio25GetAudioOutBufferDataSizeEPKNS0_14AudioOutBufferE");
        r_format = (int (*)(const void *))nx2_symbol("_ZN2nn5audio23GetAudioOutSampleFormatEPKNS0_8AudioOutE");
        r_out_channels = (int (*)(const void *))nx2_symbol("_ZN2nn5audio23GetAudioOutChannelCountEPKNS0_8AudioOutE");
        r_out_rate = (int (*)(const void *))nx2_symbol("_ZN2nn5audio21GetAudioOutSampleRateEPKNS0_8AudioOutE");
        r_buffer_room = (u64 (*)(const void *))nx2_symbol("_ZN2nn5audio27GetAudioOutBufferBufferSizeEPKNS0_14AudioOutBufferE");
        if (r_append && r_buffer && r_buffer_size && r_format) return w_append;
    }
    return NULL;
}
#endif
