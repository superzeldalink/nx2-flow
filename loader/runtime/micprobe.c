// <folder>/micprobe: is there a microphone for a game started over this title, through the Switch 1 audio input service?
//
// A Switch 2 game reads its microphone through auddmg:u and the Switch 2's audio streams; neither is in Civ VII's list of services
// (sm: 1015), so the port tells the game of no microphone (svc.c's stand-in; mic.c for the streams it then never opens). Civ VII's
// own, signed list does have audin:u, the Switch 1 audio input manager, and its sound already reaches the console through audout:u
// and audren:u, which the same audio service registers (svc.c's audio factory). This asks sm: for audin:u on a session of its own
// (sm: holds a request for a service no one has registered until someone does: on its own session, nothing else waits behind it),
// lists the inputs, opens the first (or the default), and takes some 0.7 s from it, saying how loud each piece was. Its own thread:
// nothing waits for it, and the game starts as before. What the log says decides whether a game's microphone can be given through
// audin:u (2026-12-12).
#ifdef __SWITCH2__
#include <switch.h>

#include <malloc.h>
#include <stdio.h>
#include <string.h>

#include "nx2.h"

#define NAME 0x100         // an input's name
#define PIECE 0x8000       // one buffer: 32 KB, a sixth of a second of 48 kHz, 16-bit, stereo
static Thread probe_thread;
static u8 *pieces;         // two buffers, 0x1000-aligned (made before the thread starts)
static AudioInBuffer heads[2];
static char names[8 * NAME];

static u64 ms_since(u64 t0) {
    return (armGetSystemTick() - t0) * 1000 / armGetSystemTickFreq();
}

// One service, from sm: on a session of this probe's own. RegisterClient and GetServiceHandle as libnx sends them (CMIF, with
// the PID and an 8-byte placeholder), the form the loader's own library uses on the console. (The first try sent RegisterClient
// as TIPC with that placeholder: the console's sm: closed the session, f601; the emulator took it. 2026-12-12 20:07.) If the CMIF
// RegisterClient is refused, TIPC's, without the placeholder, on a new session.
static Result sm_get(const char *service, Handle *out, Result *cmif_rc) {
    Handle sm = 0;
    Result rc = svcConnectToNamedPort(&sm, "sm:");
    if (R_FAILED(rc)) return rc;
    Service s;
    serviceCreate(&s, sm);
    const u64 pid_placeholder = 0;
    rc = serviceDispatchIn(&s, 0, pid_placeholder, .in_send_pid = true);  // RegisterClient (CMIF)
    *cmif_rc = rc;
    const SmServiceName name = smEncodeName(service);
    *out = 0;
    if (R_SUCCEEDED(rc)) {
        rc = serviceDispatchIn(&s, 1, name, .out_handle_attrs = {SfOutHandleAttr_HipcMove}, .out_handles = out);  // GetServiceHandle (CMIF)
    } else {
        svcCloseHandle(sm), sm = 0;
        rc = svcConnectToNamedPort(&sm, "sm:");
        if (R_FAILED(rc)) return rc;
        TipcService t;
        tipcCreate(&t, sm);
        rc = tipcDispatch(&t, 0, .in_send_pid = true);  // RegisterClient (TIPC)
        if (R_SUCCEEDED(rc)) rc = tipcDispatchIn(&t, 1, name, .out_handle_attrs = {SfOutHandleAttr_HipcMove}, .out_handles = out);
    }
    if (R_SUCCEEDED(rc) && !*out) rc = 0xE401;
    svcCloseHandle(sm);
    return rc;
}

static void level(const AudioInBuffer *b, u32 format, u32 channels, u32 k, u64 t0) {
    const u64 bytes = b->data_size <= b->buffer_size ? b->data_size : b->buffer_size;
    if (format != 2) {  // (PcmFormat_Int16)
        const u8 *p = (const u8 *)b->buffer;
        nx2_log("[mic-probe]   piece %u at %u ms: %u bytes, not 16-bit (format %u): first bytes %x %x %x %x\n", (u64)k, ms_since(t0), bytes,
                (u64)format, (u64)p[0], (u64)p[1], (u64)p[2], (u64)p[3]);
        return;
    }
    const s16 *s = (const s16 *)b->buffer;
    const u64 n = bytes / 2;
    u64 peak = 0, sum = 0;
    for (u64 i = 0; i < n; i++) {
        const u64 a = s[i] < 0 ? (u64)(-(s64)s[i]) : (u64)s[i];
        if (a > peak) peak = a;
        sum += a;
    }
    nx2_log("[mic-probe]   piece %u at %u ms: %u bytes (%u frames of %u channels), loudest %u of 32768, mean %u\n", (u64)k, ms_since(t0), bytes,
            channels ? n / channels : 0, (u64)channels, peak, n ? sum / n : 0);
}

static void probe(void *arg) {
    (void)arg;
    const u64 t0 = armGetSystemTick();
    Handle h = 0;
    Result registered = 0;
    Result rc = sm_get("audin:u", &h, &registered);
    nx2_log("[mic-probe] sm: RegisterClient %x; audin:u: %x, after %u ms%s\n", (u64)registered, (u64)rc, ms_since(t0),
            R_SUCCEEDED(rc) ? "" : ": no microphone this way");
    if (R_FAILED(rc)) return;
    Service manager;
    serviceCreate(&manager, h);

    u32 count = 0;
    memset(names, 0, sizeof names);
    rc = serviceDispatchOut(&manager, 2, count, .buffer_attrs = {SfBufferAttr_HipcAutoSelect | SfBufferAttr_Out}, .buffers = {{names, sizeof names}});
    if (R_FAILED(rc) || !count) {  // (ListAudioIns, the first form: also when the second form names none)
        count = 0;
        const Result rc0 = serviceDispatchOut(&manager, 0, count, .buffer_attrs = {SfBufferAttr_HipcMapAlias | SfBufferAttr_Out}, .buffers = {{names, sizeof names}});
        nx2_log("[mic-probe] ListAudioInsAuto: %x; ListAudioIns: %x\n", (u64)rc, (u64)rc0);
        rc = rc0;
    }
    if (count > 8) count = 8;
    nx2_log("[mic-probe] the inputs it lists: %x, %u of them\n", (u64)rc, R_SUCCEEDED(rc) ? (u64)count : 0);
    for (u32 k = 0; R_SUCCEEDED(rc) && k < count; k++) {
        names[k * NAME + NAME - 1] = 0;
        nx2_log("[mic-probe]   %u: \"%s\"\n", (u64)k, names + k * NAME);
    }

    // The first input it named, or the default (an empty name), at 48 kHz, two channels (as libnx asks).
    static char in_name[NAME], out_name[NAME];
    memset(in_name, 0, sizeof in_name), memset(out_name, 0, sizeof out_name);
    if (R_SUCCEEDED(rc) && count) memcpy(in_name, names, NAME - 1);
    const struct {
        u32 sample_rate;
        u32 channel_count;
        u64 client_pid;
    } in = {48000, 0x00020000, 0};
    struct {
        u32 sample_rate, channel_count, pcm_format, state;
    } out = {0, 0, 0, 0};
    Service input;
    memset(&input, 0, sizeof input);
    rc = serviceDispatchInOut(&manager, 3, in, out,
                              .buffer_attrs = {SfBufferAttr_HipcAutoSelect | SfBufferAttr_In, SfBufferAttr_HipcAutoSelect | SfBufferAttr_Out},
                              .buffers = {{in_name, NAME}, {out_name, NAME}}, .in_send_pid = true, .in_num_handles = 1, .in_handles = {CUR_PROCESS_HANDLE},
                              .out_num_objects = 1, .out_objects = &input);
    if (R_FAILED(rc)) {  // (OpenAudioIn, the first form)
        const Result rc1 = serviceDispatchInOut(&manager, 1, in, out,
                                                .buffer_attrs = {SfBufferAttr_HipcMapAlias | SfBufferAttr_In, SfBufferAttr_HipcMapAlias | SfBufferAttr_Out},
                                                .buffers = {{in_name, NAME}, {out_name, NAME}}, .in_send_pid = true, .in_num_handles = 1,
                                                .in_handles = {CUR_PROCESS_HANDLE}, .out_num_objects = 1, .out_objects = &input);
        nx2_log("[mic-probe] OpenAudioInAuto: %x; OpenAudioIn: %x\n", (u64)rc, (u64)rc1);
        rc = rc1;
    }
    out_name[NAME - 1] = 0;
    nx2_log("[mic-probe] open \"%s\": %x: \"%s\", %u Hz, %u channels, sample format %u, state %u\n", in_name, (u64)rc, out_name, (u64)out.sample_rate,
            (u64)out.channel_count, (u64)out.pcm_format, (u64)out.state);
    if (R_FAILED(rc)) {
        serviceClose(&manager);
        return;
    }

    Handle event = 0;
    rc = serviceDispatch(&input, 4, .out_handle_attrs = {SfOutHandleAttr_HipcCopy}, .out_handles = &event);  // RegisterBufferEvent
    Result started = R_SUCCEEDED(rc) ? serviceDispatch(&input, 1) : rc;                                         // StartAudioIn
    nx2_log("[mic-probe] its buffer event: %x; start: %x\n", (u64)rc, (u64)started);
    u32 appended = 0;
    for (u32 k = 0; R_SUCCEEDED(started) && k < 2; k++) {
        heads[k].next = NULL, heads[k].buffer = pieces + k * PIECE, heads[k].buffer_size = PIECE, heads[k].data_size = PIECE, heads[k].data_offset = 0;
        const u64 tag = (u64)&heads[k];
        rc = serviceDispatchIn(&input, 8, tag, .buffer_attrs = {SfBufferAttr_HipcAutoSelect | SfBufferAttr_In}, .buffers = {{&heads[k], sizeof heads[k]}});
        if (R_FAILED(rc)) {
            nx2_log("[mic-probe] AppendAudioInBufferAuto: %x\n", (u64)rc);
            break;
        }
        appended++;
    }
    u32 got = 0;
    for (u32 tries = 0; appended && got < 4 && tries < 12; tries++) {
        rc = svcWaitSynchronizationSingle(event, 1000000000ull);
        if (R_FAILED(rc)) {
            nx2_log("[mic-probe] no piece came back in 1 s (%x), after %u pieces\n", (u64)rc, (u64)got);
            break;
        }
        svcResetSignal(event);
        for (;;) {
            AudioInBuffer *back = NULL;
            u32 n = 0;
            rc = serviceDispatchOut(&input, 9, n, .buffer_attrs = {SfBufferAttr_HipcAutoSelect | SfBufferAttr_Out}, .buffers = {{&back, sizeof back}});
            if (R_FAILED(rc) || !n || !back) {
                if (R_FAILED(rc)) nx2_log("[mic-probe] GetReleasedAudioInBufferAuto: %x\n", (u64)rc);
                break;
            }
            if (back != &heads[0] && back != &heads[1]) {
                nx2_log("[mic-probe] a piece came back that isn't one of ours: %p\n", (u64)back);
                break;
            }
            level(back, out.pcm_format, out.channel_count, got++, t0);
            if (got >= 4) break;
            back->data_size = PIECE, back->data_offset = 0;
            const u64 tag = (u64)back;
            serviceDispatchIn(&input, 8, tag, .buffer_attrs = {SfBufferAttr_HipcAutoSelect | SfBufferAttr_In}, .buffers = {{back, sizeof *back}});
        }
    }
    const Result stopped = serviceDispatch(&input, 2);  // StopAudioIn
    if (event) svcCloseHandle(event);
    serviceClose(&input);
    serviceClose(&manager);
    nx2_log("[mic-probe] %u pieces in all; stop: %x; done after %u ms\n", (u64)got, (u64)stopped, ms_since(t0));
}

void nx2_micprobe_start(void) {
    FILE *f = fopen(NX2_F("micprobe"), "rb");
    if (!f) return;
    fclose(f);
    pieces = (u8 *)memalign(0x1000, 2 * PIECE);
    if (!pieces) {
        nx2_log("[mic-probe] <folder>/micprobe is there, but no memory for its buffers\n");
        return;
    }
    memset(pieces, 0, 2 * PIECE);
    if (R_FAILED(threadCreate(&probe_thread, probe, NULL, NULL, 0x8000, 0x2C, -2)) || R_FAILED(threadStart(&probe_thread))) {
        nx2_log("[mic-probe] <folder>/micprobe is there, but its thread couldn't be started\n");
        return;
    }
    nx2_log("[mic-probe] <folder>/micprobe is there: asking for a microphone through audin:u, on a thread of its own (the game doesn't wait)\n");
}
#else
void nx2_micprobe_start(void) {}
#endif
