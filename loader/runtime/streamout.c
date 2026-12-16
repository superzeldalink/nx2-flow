// Virtual output streams (e.g. the movie player) are separate from the audio renderer and AudioOut.
// On a Switch host without audsmx:u the SDK aborts inside OpenOutputStream, before returning a Result.
// Use the game's own AudioOut on such hosts. Its buffer event wakes the movie player and its released
// buffers tell us how many frames we may write. No timer thread or microphone is needed.
#if defined(__SWITCH2__) && defined(NX2_LOADER)
#include <switch.h>
#include <stdio.h>
#include <string.h>
#include "nx2.h"
#include "spinlock.h"

typedef struct {
    void *next, *data;
    u64 size, bytes, offset;
} Buffer;
typedef struct { u64 words[3]; } Statistics;
typedef struct {
    u32 rate;
    u16 channels, tag;
} Parameter;

static void (*init_parameter)(Parameter *);
static u32 (*open_default)(void *, const Parameter *);
static u32 (*open_event)(void *, void *, const Parameter *);
static u32 (*start)(void *);
static void (*stop)(void *), (*close_out)(void *), (*destroy_event)(void *);
static bool (*append)(void *, Buffer *), (*flush)(void *);
static Buffer *(*released)(void *);

// Keep the audio data in the game's page-aligned stream work area, never in its decoder's
// transient input buffer. An AudioOutBuffer must stay put until AudioOut gives it back.
enum { PAGE_BYTES = 4096, MAX_BUFFERS = 8 };
typedef struct {
    u64 out[64];  // AudioOut (SDK 22: through +0x167)
    Buffer buffers[MAX_BUFFERS];
    void *event;
    u32 lock, used, state, sample, channels;
    s32 count, capacity, queued;
    u64 written;
} Output;
static Output outputs[4];
typedef struct { Output *impl; } Stream;

static u32 out_open_event(Stream *s, void *event, void *work, u64 size, const char *name, const u32 *format, s32 frames, s32 threshold) {
    (void)name;
    (void)threshold;
    if (!s || !work || !format || frames <= 0 || size < PAGE_BYTES || ((uintptr_t)work & (PAGE_BYTES - 1))) return 0x499;
    if ((format[0] != 2 && format[0] != 5) || (format[1] != 1 && format[1] != 2) || format[2] != 48000) {
        nx2_log("[streamout] unsupported format %u, %u channels, %u Hz\n", (u64)format[0], (u64)format[1], (u64)format[2]);
        return 0x499;
    }
    for (u32 k = 0; k < sizeof outputs / sizeof *outputs; k++) {
        Output *o = &outputs[k];
        if (__atomic_exchange_n(&o->used, 1, __ATOMIC_ACQUIRE)) continue;
        Parameter param;
        init_parameter(&param);
        param.rate = 48000;
        param.channels = 2;
        memset(o->out, 0, sizeof o->out);
        u32 rc = event ? open_event(o->out, event, &param) : open_default(o->out, &param);
        if (rc) {
            __atomic_store_n(&o->used, 0, __ATOMIC_RELEASE);
            nx2_log("[streamout] OpenDefaultAudioOut: %x\n", (u64)rc);
            return rc;
        }
        o->event = event;
        o->sample = format[0];
        o->channels = format[1];
        o->count = size / PAGE_BYTES > MAX_BUFFERS ? MAX_BUFFERS : (s32)(size / PAGE_BYTES);
        o->capacity = frames < o->count * 1024 ? frames : o->count * 1024;
        o->queued = o->written = 0;
        for (s32 i = 0; i < o->count; i++)
            o->buffers[i] = (Buffer){NULL, (u8 *)work + i * PAGE_BYTES, PAGE_BYTES, 0, 0};
        o->state = 1;
        s->impl = o;
        nx2_log_async("[streamout] AudioOut opened: format %u, %u channels, 48000 Hz, %d frames, %d buffers, event %u\n",
                      (u64)o->sample, (u64)o->channels, (s64)o->capacity, (s64)o->count, (u64)!!event);
        return 0;
    }
    return 0x1299;
}

static u32 out_open(Stream *s, void *work, u64 size, const char *name, const u32 *format, s32 frames) {
    return out_open_event(s, NULL, work, size, name, format, frames, 0);
}

static u32 out_start(Stream *s) {
    Output *o = s->impl;
    if (!o) return 0x499;
    u32 rc = start(o->out);
    if (!rc) __atomic_store_n(&o->state, 2, __ATOMIC_RELEASE);
    else nx2_log("[streamout] StartAudioOut: %x\n", (u64)rc);
    return rc;
}

static u32 out_state(const Stream *s) {
    return s && s->impl ? __atomic_load_n(&s->impl->state, __ATOMIC_ACQUIRE) : 0;
}

static void out_stop(Stream *s) {
    if (out_state(s) != 2) return;
    stop(s->impl->out);
    __atomic_store_n(&s->impl->state, 1, __ATOMIC_RELEASE);
}

static void reap(Output *o) {
    while (o->queued) {
        Buffer *b = released(o->out);
        if (!b) break;
        o->queued -= b->bytes / 4;
        b->bytes = 0;
    }
}

static void out_purge(Stream *s) {
    Output *o = s->impl;
    if (!o) return;
    nx2_spin_lock(&o->lock);
    if (o->queued) flush(o->out);
    reap(o);
    nx2_spin_unlock(&o->lock);
}

static void out_close(Stream *s) {
    if (!s || !s->impl) return;
    Output *o = s->impl;
    out_stop(s);
    out_purge(s);
    if (o->event) destroy_event(o->event);
    close_out(o->out);
    nx2_log_async("[streamout] closed after %u frames written, %d outstanding\n", o->written, (s64)o->queued);
    s->impl = NULL;
    __atomic_store_n(&o->used, 0, __ATOMIC_RELEASE);
}

static s32 out_filled(const Stream *s) {
    Output *o = s->impl;
    if (!o) return 0;
    nx2_spin_lock(&o->lock);
    reap(o);
    s32 n = o->queued;
    nx2_spin_unlock(&o->lock);
    return n;
}

static s32 out_free(const Stream *s) {
    Output *o = s->impl;
    if (!o) return 0;
    nx2_spin_lock(&o->lock);
    reap(o);
    s32 room = 0;
    for (s32 i = 0; i < o->count; i++)
        if (!o->buffers[i].bytes) room += 1024;
    if (room > o->capacity - o->queued) room = o->capacity - o->queued;
    nx2_spin_unlock(&o->lock);
    return room;
}

static s16 pcm(const Output *o, const void *data, u32 i) {
    if (o->sample == 2) return ((const s16 *)data)[i];
    const float f = ((const float *)data)[i];
    return f >= 1 ? 32767 : f <= -1 ? -32768 : (s16)(f * 32768);
}

static s32 out_write(Stream *s, const void *data, s32 frames) {
    Output *o = s->impl;
    if (!o || !data || frames <= 0) return 0;
    nx2_spin_lock(&o->lock);
    reap(o);
    s32 done = 0;
    if (frames > o->capacity - o->queued) frames = o->capacity - o->queued;
    for (s32 i = 0; i < o->count && done < frames; i++) {
        Buffer *b = &o->buffers[i];
        if (b->bytes) continue;
        s16 *dst = b->data;
        s32 n = frames - done < 1024 ? frames - done : 1024;
        for (s32 j = 0; j < n; j++) {
            u32 src = (done + j) * o->channels;
            dst[2*j] = pcm(o, data, src);
            dst[2*j+1] = pcm(o, data, src + o->channels - 1);
        }
        b->bytes = n * 4;
        if (!append(o->out, b)) {
            b->bytes = 0;
            break;
        }
        o->queued += n;
        done += n;
    }
    o->written += done;
    nx2_spin_unlock(&o->lock);
    return done;
}

// No sysmix underrun statistics are available through AudioOut.
static Statistics out_statistics(Stream *s, bool reset) {
    (void)s;
    (void)reset;
    return (Statistics){{0}};
}

// The loader's CMIF sm: session can give a different answer from the SDK's own TIPC
// session. Use the same protocol and registration as the game. Never close a borrowed sm:.
static Result probe_sysmix(void) {
    Handle sm = 0, h = 0;
    Result rc = svcConnectToNamedPort(&sm, "sm:");
    const bool own = R_SUCCEEDED(rc);
    if (!own) {
        if (!serviceIsActive(smGetServiceSession())) return rc;
        sm = smGetServiceSession()->session;
    }
    TipcService t;
    tipcCreate(&t, sm);
    if (own) rc = tipcDispatch(&t, 0, .in_send_pid = true);
    if (!own || R_SUCCEEDED(rc)) {
        const SmServiceName name = smEncodeName("audsmx:u");
        rc = tipcDispatchIn(&t, 1, name, .out_handle_attrs = {SfOutHandleAttr_HipcMove}, .out_handles = &h);
        if (R_SUCCEEDED(rc)) {
            if (h) svcCloseHandle(h);
            else rc = 0xE401;
        }
    }
    if (own) svcCloseHandle(sm);
    return rc;
}

static int use_audio_out(void) {
    FILE *f = fopen(NX2_F("streamout"), "rb");
    const bool forced = f != NULL;
    if (forced) fclose(f);
    else {
        Result rc = probe_sysmix();
        nx2_log("[streamout] SDK-style audsmx:u probe: %x\n", (u64)rc);
        if (rc != 0x1015) return 0;
    }
    init_parameter = nx2_symbol("_ZN2nn5audio27InitializeAudioOutParameterEPNS0_17AudioOutParameterE");
    open_default = nx2_symbol("_ZN2nn5audio19OpenDefaultAudioOutEPNS0_8AudioOutERKNS0_17AudioOutParameterE");
    open_event = nx2_symbol("_ZN2nn5audio19OpenDefaultAudioOutEPNS0_8AudioOutEPNS_2os11SystemEventERKNS0_17AudioOutParameterE");
    start = nx2_symbol("_ZN2nn5audio13StartAudioOutEPNS0_8AudioOutE");
    stop = nx2_symbol("_ZN2nn5audio12StopAudioOutEPNS0_8AudioOutE");
    close_out = nx2_symbol("_ZN2nn5audio13CloseAudioOutEPNS0_8AudioOutE");
    append = nx2_symbol("_ZN2nn5audio20AppendAudioOutBufferEPNS0_8AudioOutEPNS0_14AudioOutBufferE");
    released = nx2_symbol("_ZN2nn5audio25GetReleasedAudioOutBufferEPNS0_8AudioOutE");
    flush = nx2_symbol("_ZN2nn5audio20FlushAudioOutBuffersEPNS0_8AudioOutE");
    destroy_event = nx2_symbol("_ZN2nn2os18DestroySystemEventEPNS0_15SystemEventTypeE");
    if (!init_parameter || !open_default || !open_event || !start || !stop || !close_out || !append || !released || !flush || !destroy_event) {
        nx2_log("[streamout] SDK AudioOut functions missing; keeping native streams\n");
        return 0;
    }
    nx2_log("[streamout] %s: using SDK AudioOut for output streams\n", forced ? "<folder>/streamout" : "audsmx:u refused (1015)");
    return 1;
}

void *nx2_streamout_override(const char *name) {
    if (strncmp(name, "_ZN2nn5audio", 12) || !strstr(name, "OutputStream")) return NULL;
    static int use = -1;
    if (use < 0) use = use_audio_out();
    if (!use) return NULL;
    // Both Open overloads also exist with a trailing OutputStreamFlag set. The buffer and
    // sample arguments are identical; AudioOut doesn't have the virtual device's flags.
#define EVENT "16OpenOutputStreamEPNS0_16OutputStreamTypeEPNS_2os11SystemEventEPvmRKNS0_15AudioDeviceNameERKNS0_12StreamFormatEii"
#define PLAIN "16OpenOutputStreamEPNS0_16OutputStreamTypeEPvmRKNS0_15AudioDeviceNameERKNS0_12StreamFormatEi"
#define FLAGS "NS_4util10BitFlagSetILi32ENS0_16OutputStreamFlagEEE"
    static const struct { const char *name; void *fn; } calls[] = {
        {EVENT, out_open_event}, {EVENT FLAGS, out_open_event}, {PLAIN, out_open}, {PLAIN FLAGS, out_open},
        {"17StartOutputStreamEPNS0_16OutputStreamTypeE", out_start},
        {"16StopOutputStreamEPNS0_16OutputStreamTypeE", out_stop},
        {"17CloseOutputStreamEPNS0_16OutputStreamTypeE", out_close},
        {"17PurgeOutputStreamEPNS0_16OutputStreamTypeE", out_purge},
        {"20GetOutputStreamStateEPKNS0_16OutputStreamTypeE", out_state},
        {"29GetOutputStreamFreeFrameCountEPKNS0_16OutputStreamTypeE", out_free},
        {"31GetOutputStreamFilledFrameCountEPKNS0_16OutputStreamTypeE", out_filled},
        {"17WriteOutputStreamEPNS0_16OutputStreamTypeEPKvi", out_write},
        {"25GetOutputStreamStatisticsEPNS0_16OutputStreamTypeEb", out_statistics},
    };
    for (u32 i = 0; i < sizeof calls / sizeof *calls; i++)
        if (!strcmp(name + 12, calls[i].name)) return calls[i].fn;
    return NULL;
}
#endif
