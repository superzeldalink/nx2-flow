// A game's microphone: the console's own, through audin:u, or none.
//
// nn::audio::InputStreamType is one pointer, to the SDK's stream object: OpenInputStream sets it only when the stream opened, and
// CloseInputStream and GetInputStreamState look at it first (null: nothing to close; state 0). The rest don't look: each is
// `ldr x0, [x0]` and on into the stream object (sdk.img of Ocarina of Time, 0x1f5f90-0x1f6060).
//
// Started over Civ VII, a game doesn't get the Switch 2's audio device manager (auddmg:u) or its streams: they aren't in Civ VII's
// list (sm: 1015). The port stands in for auddmg:u (svc.c), so the game is told of no microphone and opens no stream. Ocarina of
// Time then, when Link hums, purges and restarts its two streams without asking whether they opened (main+336ee78), and ended
// reading address 0x340 (2168-0002; 2026-12-12 19:32). So, always: those calls, on a stream that never opened, do nothing (the
// stream stays what GetInputStreamState says of it, 0, with no frames); on the SDK's own stream, they go to the SDK.
//
// <folder>/mic: the game is given the console's microphone. Civ VII's own list has audin:u, the Switch 1 audio input manager, and
// on the console it lists "BuiltInHeadset", opens at 48 kHz, 2 channels, 16-bit, and gives sound (micprobe.c, 2026-12-12 20:15).
// ListVirtualInputDevices names that input; OpenInputStream (the form without an event) gives the game a stream of the port's own;
// a capture thread runs audin while any such stream is started and puts its frames in a ring (mic_ring.c, about 0.7 s); each stream
// reads the ring in the format it asked for (Ocarina of Time: 16-bit, one channel, 48 kHz: the mean of the two). A stream of ours
// keeps its state, format and capacity where the SDK's object keeps them (+0x110, +0x114, +0x120), so the SDK's own getters read
// them too. The game's calls run on its threads: no C library in them, and no requests (the capture thread makes those).
//
// The form with an event (Welcome Tour's noise level, main+1644b4: 16-bit, 2 channels, 48 kHz): the SDK gives the game's event
// (nn::os::SystemEvent, uninitialized) a readable handle of the stream service, auto clear, managed (sysmix's
// AcquireStreamDataEventImpl, sdk 0x26d780 of Welcome Tour), signalled once the stream holds the last argument's frames; its
// close destroys the event (ReleaseStreamDataEventImpl). Without a stream service here, the SDK ended the game at that open
// (audsmx:u, 1015; 2026-12-13 17:17). Welcome Tour waits for it in a multi-wait (InitializeMultiWaitHolder, main+1640c0), so the
// event needs a kernel handle; and the port can't make one: Civ VII's description doesn't allow CreateEvent (system call 0x45, not
// in its list: the kernel ended the program at the first try, 2026-12-13 17:28). So, with <folder>/mic, a stream of ours, and for
// its event a copy of audin's own: IAudioIn's command 4 gives a new copy of its buffer event's readable handle each time it is
// asked, and audin signals it each time a piece of sound comes back (some 43 ms). The capture thread asks for it (no requests on
// the game's threads), the game's thread attaches it to the game's event in the SDK's own way (managed, auto clear); closed, the
// game's event is destroyed as the SDK does (and the copy with it). While such a stream is open, the capture thread keeps audin
// open and capturing (the copy stays one of a live event), and doesn't wait on the event itself: it takes what came back every
// 10 ms, so the game's clearing of the event takes nothing from it. Once the last of them is closed (the game's copy destroyed
// with its event), audin is stopped and closed again as before, when no stream is started. Welcome Tour's SDK (20.5) keeps the same offsets as Ocarina
// of Time's (22.2): state +0x110, format +0x114 (GetInputStreamFormat gives a pointer to it), capacity +0x120.
#ifdef __SWITCH2__
#include <switch.h>

#include <malloc.h>
#include <stddef.h>
#include <stdio.h>
#include <string.h>

#include "mic_ring.h"
#include "nx2.h"

typedef struct {
    void *impl;  // the SDK's stream object, or one of ours, or null: never opened (or closed)
} in_stream;
typedef struct {
    u64 w[3];  // GetInputStreamStatistics' answer: 24 bytes, given back through x8 (sdk 0x1f6fd0)
} in_stats;

#define NAME 0x100
#define POOL 4
typedef struct {
    u8 head[0x110];
    u32 state;     // +0x110: 0 closed, 1 opened (stopped), 2 started: the SDK's values (Open stores 1, Stop 1, Close 0)
    u32 format;    // +0x114: the StreamFormat as given: its sample format (2: 16-bit, 5: float),
    u32 channels;  // +0x118: its channels,
    s32 rate;      // +0x11c: its rate
    s32 capacity;  // +0x120: frames (OpenInputStream's last argument)
    u32 used;
    u32 reads;
    mic_reader reader;
    void *event;  // the form with an event: the game's nn::os::SystemEventType, given a copy of audin's buffer event
} mic_stream;
_Static_assert(offsetof(mic_stream, state) == 0x110 && offsetof(mic_stream, format) == 0x114 && offsetof(mic_stream, rate) == 0x11c &&
                   offsetof(mic_stream, capacity) == 0x120,
               "a stream of ours keeps its fields where the SDK's does");

static mic_stream pool[POOL];
static mic_ring ring;
static int mic_on;               // <folder>/mic
static int mic_ready;            // 0: not yet known, 1: the console's microphone is there, -1: it isn't
static u32 wanted;               // streams of ours started
static char device[NAME];        // the input audin:u named first ("BuiltInHeadset")

static mic_stream *ours(const in_stream *s) {
    if (!s) return NULL;
    mic_stream *m = (mic_stream *)s->impl;
    return m >= pool && m < pool + POOL ? m : NULL;
}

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
static s32 (*real_list)(char *, s32);
static u32 (*real_open)(in_stream *, void *, u64, const char *, const u32 *, s32);
static u32 (*real_open_event)(in_stream *, void *, void *, u64, const char *, const u32 *, s32, s32);
static void (*os_attach)(void *, Handle, bool, u32);  // nn::os::AttachReadableHandleToSystemEvent (the SDK's: on the game's thread)
static void (*os_destroy)(void *);                     // nn::os::DestroySystemEvent
static void (*real_close)(in_stream *);
static u32 (*real_state)(const in_stream *);

static u32 said;  // one line in the log for each function, the first time it is given a stream that never opened
static const char *const names[] = {"StartInputStream", "StopInputStream", "PurgeInputStream", "ReadInputStream", "GetInputStreamFilledFrameCount",
                                    "GetInputStreamFreeFrameCount", "GetInputStreamCapacityFrameCount", "GetInputStreamStatistics", "SetInputStreamGain",
                                    "GetInputStreamGain"};
static void unopened(u32 k) {
    if (!(__atomic_fetch_or(&said, 1u << k, __ATOMIC_RELAXED) & 1u << k))
        nx2_log("[mic] %s on a microphone stream the game never opened (it was told of no microphone): answered as a stopped stream, with nothing\n",
                names[k]);
}

static s32 filled_of(mic_stream *m) {
    return __atomic_load_n(&m->state, __ATOMIC_RELAXED) == 2 ? mic_reader_filled(&m->reader, &ring, m->capacity) : 0;
}

static u32 in_start(in_stream *s) {
    mic_stream *m = ours(s);
    if (m) {
        if (__atomic_load_n(&m->state, __ATOMIC_RELAXED) == 1) {
            mic_reader_reset(&m->reader, &ring);
            __atomic_store_n(&m->state, 2, __ATOMIC_RELAXED);
            const u32 now = __atomic_add_fetch(&wanted, 1, __ATOMIC_RELEASE);
            static u32 told;
            if (__atomic_fetch_add(&told, 1, __ATOMIC_RELAXED) < 8) nx2_log("[mic] the game starts a microphone stream (%u started)\n", (u64)now);
        }
        return 0;
    }
    if (s && s->impl) return real_start(s);
    unopened(0);
    return 0;
}
static u32 in_stop(in_stream *s) {
    mic_stream *m = ours(s);
    if (m) {
        if (__atomic_load_n(&m->state, __ATOMIC_RELAXED) == 2) {
            __atomic_store_n(&m->state, 1, __ATOMIC_RELAXED);
            __atomic_sub_fetch(&wanted, 1, __ATOMIC_RELEASE);
        }
        return 0;
    }
    if (s && s->impl) return real_stop(s);
    unopened(1);
    return 0;
}
static u32 in_purge(in_stream *s) {
    mic_stream *m = ours(s);
    if (m) {
        mic_reader_reset(&m->reader, &ring);
        return 0;
    }
    if (s && s->impl) return real_purge(s);
    unopened(2);
    return 0;
}
static s32 in_read(in_stream *s, void *buffer, s32 frames) {
    mic_stream *m = ours(s);
    if (m) {
        if (__atomic_load_n(&m->state, __ATOMIC_RELAXED) != 2) return 0;
        const s32 n = mic_reader_read(&m->reader, &ring, buffer, frames, m->capacity);
        if (n > 0 && !m->reads++) nx2_log("[mic] the game reads its microphone: %d frames the first time\n", (s64)n);
        return n;
    }
    if (s && s->impl) return real_read(s, buffer, frames);
    unopened(3);
    return 0;
}
static s32 in_filled(const in_stream *s) {
    mic_stream *m = ours(s);
    if (m) return filled_of(m);
    if (s && s->impl) return real_filled(s);
    unopened(4);
    return 0;
}
static s32 in_free(const in_stream *s) {
    mic_stream *m = ours(s);
    if (m) {
        const s32 f = m->capacity - filled_of(m);
        return f > 0 ? f : 0;
    }
    if (s && s->impl) return real_free(s);
    unopened(5);
    return 0;
}
static s32 in_capacity(const in_stream *s) {
    mic_stream *m = ours(s);
    if (m) return m->capacity;
    if (s && s->impl) return real_capacity(s);
    unopened(6);
    return 0;
}
static in_stats in_statistics(in_stream *s, bool reset) {
    in_stats none = {{0, 0, 0}};
    if (ours(s)) return none;
    if (s && s->impl) return real_statistics(s, reset);
    unopened(7);
    return none;
}
static void in_set_gain(in_stream *s, float gain, s64 fade) {
    mic_stream *m = ours(s);
    if (m) {
        m->reader.gain = gain;
        return;
    }
    if (s && s->impl) {
        real_set_gain(s, gain, fade);
        return;
    }
    unopened(8);
}
static float in_get_gain(const in_stream *s) {
    mic_stream *m = ours(s);
    if (m) return m->reader.gain;
    if (s && s->impl) return real_get_gain(s);
    unopened(9);
    return 1.0f;
}

// <folder>/mic only: the input, the streams' opening and closing, and their state.
static int ready_now(void) {
    for (u32 k = 0; k < 200 && !__atomic_load_n(&mic_ready, __ATOMIC_ACQUIRE); k++) svcSleepThread(10000000ull);  // (at most 2 s)
    return __atomic_load_n(&mic_ready, __ATOMIC_ACQUIRE) == 1;
}
static s32 in_list(char *out, s32 most) {
    if (!out || most < 1 || !ready_now()) return real_list(out, most);
    for (u32 i = 0; i < NAME; i++) out[i] = 0;
    for (u32 i = 0; i < NAME - 1 && device[i]; i++) out[i] = device[i];
    static u32 told;
    if (__atomic_fetch_add(&told, 1, __ATOMIC_RELAXED) < 4) nx2_log("[mic] the game asks for its microphones: given the console's, \"%s\"\n", device);
    return 1;
}
static mic_stream *open_ours(in_stream *s, const char *name, const u32 *format, s32 frames, u32 *rc);
static u32 in_open(in_stream *s, void *work, u64 work_size, const char *name, const u32 *format, s32 frames) {
    if (!ready_now()) return real_open(s, work, work_size, name, format, frames);
    u32 rc = 0;
    open_ours(s, name, format, frames, &rc);
    return rc;
}
static u32 sticky;         // streams with an event open: while there is one, audin stays open and capturing
static u32 give_asked;     // 0 nothing asked, 1 asked of the capture thread, 2 answered (give_handle: the copy, or 0)
static Handle give_handle;
static u32 give_rc;
static Handle copy_of_event(void) {  // (on the game's thread: asks the capture thread, which makes the request; at most 3 s)
    u32 idle = 0;
    while (!__atomic_compare_exchange_n(&give_asked, &idle, 1, 0, __ATOMIC_ACQ_REL, __ATOMIC_RELAXED)) idle = 0, svcSleepThread(1000000ull);
    u32 k = 0;
    for (; k < 3000 && __atomic_load_n(&give_asked, __ATOMIC_ACQUIRE) != 2; k++) svcSleepThread(1000000ull);
    Handle h = 0;
    if (k < 3000) h = give_handle, give_handle = 0;
    else nx2_log("[mic] the capture thread didn't answer in 3 s: no event for the game's stream\n");
    __atomic_store_n(&give_asked, 0, __ATOMIC_RELEASE);  // (if it answers later, its copy is closed there: give_asked isn't 1)
    return h;
}
static void close_ours(in_stream *s, mic_stream *m);
static u32 in_open_event(in_stream *s, void *event, void *work, u64 work_size, const char *name, const u32 *format, s32 frames, s32 threshold) {
    if (!ready_now() || (event && (!os_attach || !os_destroy))) return real_open_event(s, event, work, work_size, name, format, frames, threshold);
    u32 rc = 0;
    mic_stream *m = open_ours(s, name, format, frames, &rc);
    if (!m || !event) return rc;
    __atomic_add_fetch(&sticky, 1, __ATOMIC_ACQ_REL);
    const Handle h = copy_of_event();
    if (!h) {
        nx2_log("[mic] audin gave no copy of its event (%x): the game's stream with an event is refused\n", (u64)give_rc);
        __atomic_sub_fetch(&sticky, 1, __ATOMIC_ACQ_REL);
        close_ours(s, m);
        return 0xA99;
    }
    os_attach(event, h, true, 1);  // (managed: the game's event closes the copy when destroyed; auto clear, as the SDK attaches it)
    m->event = event;
    *(void **)(m->head + 0x108) = event;  // (where the SDK's object keeps it)
    static u32 told;
    if (__atomic_fetch_add(&told, 1, __ATOMIC_RELAXED) < 8)
        nx2_log("[mic]   with an event: a copy of audin's (handle %x), signalled as sound comes back; the game asks for %d frames at a time\n", (u64)h,
                (s64)threshold);
    return 0;
}
static mic_stream *open_ours(in_stream *s, const char *name, const u32 *format, s32 frames, u32 *rc) {
    *rc = 0xA99;
    if (!s || !format) return NULL;
    const u32 sample = format[0], channels = format[1];
    const s32 rate = (s32)format[2];
    if ((sample != MIC_FORMAT_INT16 && sample != MIC_FORMAT_FLOAT) || channels < 1 || channels > 2 || rate < 1000 || rate > 384000) {
        nx2_log("[mic] the game asks for a microphone stream the port can't give: sample format %u, %u channels, %d Hz\n", (u64)sample, (u64)channels,
                (s64)rate);
        return NULL;
    }
    for (u32 k = 0; k < POOL; k++) {
        u32 free_ = 0;
        if (!__atomic_compare_exchange_n(&pool[k].used, &free_, 1, 0, __ATOMIC_ACQ_REL, __ATOMIC_RELAXED)) continue;
        mic_stream *m = &pool[k];
        m->format = sample, m->channels = channels, m->rate = rate, m->capacity = frames > 0 ? frames : rate / 10, m->reads = 0;
        m->event = NULL;
        m->reader.rate = rate, m->reader.channels = (s32)channels, m->reader.format = (s32)sample, m->reader.gain = 1.0f, m->reader.overruns = 0;
        mic_reader_reset(&m->reader, &ring);
        __atomic_store_n(&m->state, 1, __ATOMIC_RELEASE);
        s->impl = m;
        static u32 told;
        if (__atomic_fetch_add(&told, 1, __ATOMIC_RELAXED) < 8)
            nx2_log("[mic] the game opens a microphone stream (\"%s\"): sample format %u, %u channels, %d Hz, %d frames: given one of the port's\n",
                    name ? name : "", (u64)sample, (u64)channels, (s64)rate, (s64)m->capacity);
        *rc = 0;
        return m;
    }
    nx2_log("[mic] the game opens more than %u microphone streams: refused\n", (u64)POOL);
    return NULL;
}
static void close_ours(in_stream *s, mic_stream *m) {
    if (__atomic_load_n(&m->state, __ATOMIC_RELAXED) == 2) __atomic_sub_fetch(&wanted, 1, __ATOMIC_RELEASE);
    __atomic_store_n(&m->state, 0, __ATOMIC_RELAXED);
    if (m->event) {
        os_destroy(m->event), m->event = NULL;  // (as the SDK's close: the event, and the readable handle it manages)
        __atomic_sub_fetch(&sticky, 1, __ATOMIC_ACQ_REL);  // (the last of them: audin is stopped and closed when no stream is started)
    }
    s->impl = NULL;
    __atomic_store_n(&m->used, 0, __ATOMIC_RELEASE);
}
static void in_close(in_stream *s) {
    mic_stream *m = ours(s);
    if (!m) {
        real_close(s);  // (the SDK's: null is nothing to close)
        return;
    }
    close_ours(s, m);
}
static u32 in_state(const in_stream *s) {
    mic_stream *m = ours(s);
    return m ? __atomic_load_n(&m->state, __ATOMIC_RELAXED) : real_state(s);
}

// ---- the capture thread: audin:u, run while the game has a stream of ours started
#define PIECES 6
#define PIECE 0x2000  // 2048 frames of 48 kHz, 2 channels, 16-bit: some 43 ms
static Thread capture_thread;
static u8 *buffers;
static AudioInBuffer heads[PIECES];
static Service manager, input;
static Handle event;
static u32 in_channels, in_auto = 1;
static int running;  // audin open and capturing
static int opened;   // audin open (its session and event), capturing or not

// One service, from sm: on a session of this thread's own (micprobe.c: the form libnx sends, CMIF; TIPC if that is refused).
static Result sm_get(const char *service, Handle *out) {
    Handle sm = 0;
    Result rc = svcConnectToNamedPort(&sm, "sm:");
    if (R_FAILED(rc)) return rc;
    Service s;
    serviceCreate(&s, sm);
    const u64 pid_placeholder = 0;
    const SmServiceName name = smEncodeName(service);
    *out = 0;
    rc = serviceDispatchIn(&s, 0, pid_placeholder, .in_send_pid = true);
    if (R_SUCCEEDED(rc)) {
        rc = serviceDispatchIn(&s, 1, name, .out_handle_attrs = {SfOutHandleAttr_HipcMove}, .out_handles = out);
    } else {
        svcCloseHandle(sm), sm = 0;
        rc = svcConnectToNamedPort(&sm, "sm:");
        if (R_FAILED(rc)) return rc;
        TipcService t;
        tipcCreate(&t, sm);
        rc = tipcDispatch(&t, 0, .in_send_pid = true);
        if (R_SUCCEEDED(rc)) rc = tipcDispatchIn(&t, 1, name, .out_handle_attrs = {SfOutHandleAttr_HipcMove}, .out_handles = out);
    }
    if (R_SUCCEEDED(rc) && !*out) rc = 0xE401;
    svcCloseHandle(sm);
    return rc;
}

static Result append(AudioInBuffer *b) {
    b->next = NULL, b->data_size = PIECE, b->data_offset = 0;
    const u64 tag = (u64)b;
    return in_auto ? serviceDispatchIn(&input, 8, tag, .buffer_attrs = {SfBufferAttr_HipcAutoSelect | SfBufferAttr_In}, .buffers = {{b, sizeof *b}})
                   : serviceDispatchIn(&input, 3, tag, .buffer_attrs = {SfBufferAttr_HipcMapAlias | SfBufferAttr_In}, .buffers = {{b, sizeof *b}});
}

static u64 captured, loudest;
static u32 starts;
static char out_name[NAME];
static int open_session(void) {
    static char in_name[NAME];
    memset(in_name, 0, sizeof in_name), memset(out_name, 0, sizeof out_name);
    out_name[0] = 0;
    memcpy(in_name, device, NAME - 1);
    const struct {
        u32 sample_rate;
        u32 channel_count;
        u64 client_pid;
    } in = {48000, 0x00020000, 0};
    struct {
        u32 sample_rate, channel_count, pcm_format, state;
    } out = {0, 0, 0, 0};
    memset(&input, 0, sizeof input);
    Result rc = serviceDispatchInOut(&manager, 3, in, out,
                                     .buffer_attrs = {SfBufferAttr_HipcAutoSelect | SfBufferAttr_In, SfBufferAttr_HipcAutoSelect | SfBufferAttr_Out},
                                     .buffers = {{in_name, NAME}, {out_name, NAME}}, .in_send_pid = true, .in_num_handles = 1, .in_handles = {CUR_PROCESS_HANDLE},
                                     .out_num_objects = 1, .out_objects = &input);
    in_auto = R_SUCCEEDED(rc);
    if (R_FAILED(rc))
        rc = serviceDispatchInOut(&manager, 1, in, out,
                                  .buffer_attrs = {SfBufferAttr_HipcMapAlias | SfBufferAttr_In, SfBufferAttr_HipcMapAlias | SfBufferAttr_Out},
                                  .buffers = {{in_name, NAME}, {out_name, NAME}}, .in_send_pid = true, .in_num_handles = 1, .in_handles = {CUR_PROCESS_HANDLE},
                                  .out_num_objects = 1, .out_objects = &input);
    if (R_FAILED(rc) || out.pcm_format != 2 || !out.channel_count || out.channel_count > 2 || !out.sample_rate) {
        nx2_log("[mic] audin: open \"%s\": %x, %u Hz, %u channels, format %u: no sound for the game this time\n", in_name, (u64)rc, (u64)out.sample_rate,
                (u64)out.channel_count, (u64)out.pcm_format);
        if (R_SUCCEEDED(rc)) serviceClose(&input);
        return 0;
    }
    in_channels = out.channel_count;
    ring.rate = out.sample_rate;
    event = 0;
    rc = serviceDispatch(&input, 4, .out_handle_attrs = {SfOutHandleAttr_HipcCopy}, .out_handles = &event);
    if (R_FAILED(rc)) {
        nx2_log("[mic] audin: its event: %x: no sound for the game this time\n", (u64)rc);
        serviceClose(&input);
        return 0;
    }
    opened = 1;
    return 1;
}
static void close_session(void) {
    if (event) svcCloseHandle(event), event = 0;
    serviceClose(&input);
    opened = 0;
}
static int open_and_start(void) {
    if (!opened && !open_session()) return 0;
    Result rc = serviceDispatch(&input, 1);
    for (u32 k = 0; R_SUCCEEDED(rc) && k < PIECES; k++) {
        heads[k].buffer = buffers + k * PIECE, heads[k].buffer_size = PIECE;
        rc = append(&heads[k]);
    }
    if (R_FAILED(rc)) {
        nx2_log("[mic] audin: start: %x: no sound for the game this time\n", (u64)rc);
        serviceDispatch(&input, 2);
        close_session();
        return 0;
    }
    captured = 0, loudest = 0;
    if (starts++ < 8) nx2_log("[mic] audin: \"%s\" capturing, %u Hz, %u channels\n", out_name, (u64)ring.rate, (u64)in_channels);
    return 1;
}
static void stop_and_close(void) {
    serviceDispatch(&input, 2);
    close_session();
    if (starts <= 8)
        nx2_log("[mic] audin: stopped after %u frames (%u ms), the loudest %u of 32768\n", captured, ring.rate ? captured * 1000 / ring.rate : 0,
                loudest);
}
static void drain(void) {
    for (u32 guard = 0; guard < PIECES * 2; guard++) {
        AudioInBuffer *back = NULL;
        u32 n = 0;
        const Result rc = in_auto ? serviceDispatchOut(&input, 9, n, .buffer_attrs = {SfBufferAttr_HipcAutoSelect | SfBufferAttr_Out}, .buffers = {{&back, sizeof back}})
                                  : serviceDispatchOut(&input, 5, n, .buffer_attrs = {SfBufferAttr_HipcMapAlias | SfBufferAttr_Out}, .buffers = {{&back, sizeof back}});
        if (R_FAILED(rc) || !n || !back) return;
        if (back < heads || back >= heads + PIECES) return;  // (not one of ours: left alone)
        const u64 bytes = back->data_size <= back->buffer_size ? back->data_size : back->buffer_size;
        const u32 frames = (u32)(bytes / (2 * in_channels));
        const s16 *pcm = (const s16 *)back->buffer;
        for (u32 i = 0; i < frames * in_channels; i++) {
            const u64 a = pcm[i] < 0 ? (u64)(-(s64)pcm[i]) : (u64)pcm[i];
            if (a > loudest) loudest = a;
        }
        mic_ring_put(&ring, pcm, frames, in_channels);
        captured += frames;
        append(back);
    }
}
static void capture(void *arg) {
    (void)arg;
    Handle h = 0;
    Result rc = sm_get("audin:u", &h);
    u32 count = 0;
    static char listed[8 * NAME];
    if (R_SUCCEEDED(rc)) {
        serviceCreate(&manager, h);
        rc = serviceDispatchOut(&manager, 2, count, .buffer_attrs = {SfBufferAttr_HipcAutoSelect | SfBufferAttr_Out}, .buffers = {{listed, sizeof listed}});
        if (R_FAILED(rc) || !count) {
            count = 0;
            rc = serviceDispatchOut(&manager, 0, count, .buffer_attrs = {SfBufferAttr_HipcMapAlias | SfBufferAttr_Out}, .buffers = {{listed, sizeof listed}});
        }
    }
    if (R_FAILED(rc) || !count) {
        nx2_log("[mic] <folder>/mic: audin:u gives no input (%x, %u): the game is told of no microphone, as without the switch\n", (u64)rc, (u64)count);
        __atomic_store_n(&mic_ready, -1, __ATOMIC_RELEASE);
        return;
    }
    memcpy(device, listed, NAME - 1);
    nx2_log("[mic] <folder>/mic: the console's microphone \"%s\" (audin:u) is given to the game; it runs only while the game has a stream started\n", device);
    __atomic_store_n(&mic_ready, 1, __ATOMIC_RELEASE);
    for (;;) {
        if (__atomic_load_n(&give_asked, __ATOMIC_ACQUIRE) == 1) {  // (a stream with an event: a copy of audin's for the game)
            Handle copy = 0;
            Result r = 0xA99;
            if (opened || open_session()) r = serviceDispatch(&input, 4, .out_handle_attrs = {SfOutHandleAttr_HipcCopy}, .out_handles = &copy);
            if (R_FAILED(r)) copy = 0;
            give_rc = (u32)r, give_handle = copy;
            u32 asked = 1;
            if (!__atomic_compare_exchange_n(&give_asked, &asked, 2, 0, __ATOMIC_ACQ_REL, __ATOMIC_RELAXED) && copy)
                svcCloseHandle(copy), give_handle = 0;  // (the game's thread gave up waiting)
        }
        const int keep = __atomic_load_n(&sticky, __ATOMIC_ACQUIRE) > 0;
        const int want = keep || __atomic_load_n(&wanted, __ATOMIC_ACQUIRE) > 0;
        if (!want) {
            if (running) stop_and_close(), running = 0;
            else if (opened) close_session();
            svcSleepThread(20000000ull);
            continue;
        }
        if (!running) {
            running = open_and_start();
            if (!running) svcSleepThread(1000000000ull);  // (a failed start: tried again in a second)
            continue;
        }
        if (keep) {
            svcSleepThread(10000000ull);  // (the event is the game's too: not waited on here, nor cleared)
        } else {
            if (R_FAILED(svcWaitSynchronizationSingle(event, 20000000ull))) continue;
            svcResetSignal(event);
        }
        drain();
    }
}

static void mic_begin(void) {  // (asked as the modules are bound: on the loader's thread; the C library may run here)
    static int checked;
    if (checked) return;
    checked = 1;
    FILE *f = fopen(NX2_F("mic"), "rb");
    if (!f) return;
    fclose(f);
    buffers = (u8 *)memalign(0x1000, PIECES * PIECE);
    if (!buffers) {
        nx2_log("[mic] <folder>/mic is there, but no memory for its buffers: no microphone\n");
        return;
    }
    memset(buffers, 0, PIECES * PIECE);
    ring.rate = 48000;
    if (R_FAILED(threadCreate(&capture_thread, capture, NULL, NULL, 0x8000, 0x28, -2)) || R_FAILED(threadStart(&capture_thread))) {
        nx2_log("[mic] <folder>/mic is there, but its thread couldn't be started: no microphone\n");
        return;
    }
    mic_on = 1;
}

void *nx2_mic_override(const char *name) {
    if (strncmp(name, "_ZN2nn5audio", 12)) return NULL;
    static const struct {
        const char *name;
        void **real;
        void *with;
        int mic_only;  // only with <folder>/mic
    } table[] = {
        {"_ZN2nn5audio16StartInputStreamEPNS0_15InputStreamTypeE", (void **)&real_start, in_start, 0},
        {"_ZN2nn5audio15StopInputStreamEPNS0_15InputStreamTypeE", (void **)&real_stop, in_stop, 0},
        {"_ZN2nn5audio16PurgeInputStreamEPNS0_15InputStreamTypeE", (void **)&real_purge, in_purge, 0},
        {"_ZN2nn5audio15ReadInputStreamEPNS0_15InputStreamTypeEPvi", (void **)&real_read, in_read, 0},
        {"_ZN2nn5audio30GetInputStreamFilledFrameCountEPKNS0_15InputStreamTypeE", (void **)&real_filled, in_filled, 0},
        {"_ZN2nn5audio28GetInputStreamFreeFrameCountEPKNS0_15InputStreamTypeE", (void **)&real_free, in_free, 0},
        {"_ZN2nn5audio32GetInputStreamCapacityFrameCountEPKNS0_15InputStreamTypeE", (void **)&real_capacity, in_capacity, 0},
        {"_ZN2nn5audio24GetInputStreamStatisticsEPNS0_15InputStreamTypeEb", (void **)&real_statistics, in_statistics, 0},
        {"_ZN2nn5audio18SetInputStreamGainEPNS0_15InputStreamTypeEfNS_8TimeSpanE", (void **)&real_set_gain, in_set_gain, 0},
        {"_ZN2nn5audio18GetInputStreamGainEPKNS0_15InputStreamTypeE", (void **)&real_get_gain, in_get_gain, 0},
        {"_ZN2nn5audio23ListVirtualInputDevicesEPNS0_15AudioDeviceNameEi", (void **)&real_list, in_list, 1},
        {"_ZN2nn5audio15OpenInputStreamEPNS0_15InputStreamTypeEPvmRKNS0_15AudioDeviceNameERKNS0_12StreamFormatEi", (void **)&real_open, in_open, 1},
        {"_ZN2nn5audio15OpenInputStreamEPNS0_15InputStreamTypeEPNS_2os11SystemEventEPvmRKNS0_15AudioDeviceNameERKNS0_12StreamFormatEii",
         (void **)&real_open_event, in_open_event, 1},
        {"_ZN2nn5audio16CloseInputStreamEPNS0_15InputStreamTypeE", (void **)&real_close, in_close, 1},
        {"_ZN2nn5audio19GetInputStreamStateEPKNS0_15InputStreamTypeE", (void **)&real_state, in_state, 1},
    };
    for (u32 k = 0; k < sizeof table / sizeof *table; k++) {
        if (strcmp(table[k].name, name)) continue;
        mic_begin();
        if (table[k].mic_only && !mic_on) return NULL;
        void *real = nx2_symbol(name);
        if (!real) return NULL;  // (no module defines it: left to the loader, as before)
        *table[k].real = real;
        if (table[k].with == (void *)in_open_event) {
            os_attach = (void (*)(void *, Handle, bool, u32))nx2_symbol("_ZN2nn2os33AttachReadableHandleToSystemEventEPNS0_15SystemEventTypeEjbNS0_14EventClearModeE");
            os_destroy = (void (*)(void *))nx2_symbol("_ZN2nn2os18DestroySystemEventEPNS0_15SystemEventTypeE");
            if (!os_attach || !os_destroy) nx2_log("[mic] the SDK's event functions aren't there: a stream with an event is left to the SDK\n");
        }
        static int bound;
        if (!bound++)
            nx2_log("[mic] the game's microphone streams: %s (mic.c)\n",
                    mic_on ? "<folder>/mic is there: the console's microphone, through audin:u, if it gives one" : "a stream that never opened is answered as stopped");
        return table[k].with;
    }
    return NULL;
}
#endif
