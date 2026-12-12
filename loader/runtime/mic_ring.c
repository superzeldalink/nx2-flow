// mic_ring.c: see mic_ring.h. These run on the game's threads (the readers) and the loader's capture thread (put): no C library.
#include "mic_ring.h"

void mic_ring_put(mic_ring *r, const int16_t *pcm, uint32_t frames, uint32_t channels) {
    const uint64_t w = __atomic_load_n(&r->written, __ATOMIC_RELAXED);
    for (uint32_t i = 0; i < frames; i++) {
        const int16_t left = pcm[(uint64_t)i * channels], right = channels > 1 ? pcm[(uint64_t)i * channels + 1] : left;
        r->frames[(w + i) & MIC_RING_MASK] = (uint32_t)(uint16_t)left | (uint32_t)(uint16_t)right << 16;
    }
    __atomic_store_n(&r->written, w + frames, __ATOMIC_RELEASE);
}

void mic_reader_reset(mic_reader *s, const mic_ring *r) {
    s->pos = __atomic_load_n(&r->written, __ATOMIC_ACQUIRE);
    s->frac = 0;
}

// Source frames for each of the stream's, in 32.32.
static uint64_t step_of(const mic_reader *s, const mic_ring *r) {
    const uint64_t source = r->rate ? r->rate : 48000;
    return s->rate > 0 ? (source << 32) / (uint64_t)s->rate : (uint64_t)1 << 32;
}

int32_t mic_reader_filled(mic_reader *s, const mic_ring *r, int32_t capacity) {
    const uint64_t w = __atomic_load_n(&r->written, __ATOMIC_ACQUIRE);
    if (w < s->pos) s->pos = w, s->frac = 0;  // (a ring started anew)
    if (w - s->pos > MIC_RING_FRAMES - 1024) {  // too far behind: the oldest are written over; keep the newest half
        s->pos = w - MIC_RING_FRAMES / 2, s->frac = 0;
        s->overruns++;
    }
    const uint64_t have = (w - s->pos) << 32;  // (at most 2^15 frames: no overflow)
    if (have <= s->frac) return 0;
    // Frames k of the stream's whose whole span of source frames is in: frac + (k + 1) * step <= have.
    const uint64_t step = step_of(s, r);
    uint64_t k = (have - s->frac) / step;
    if (capacity > 0 && k > (uint64_t)capacity) k = (uint64_t)capacity;
    if (k > 0x7FFFFFFF) k = 0x7FFFFFFF;
    return (int32_t)k;
}

static int32_t clamp16(int64_t v) {
    return v > 32767 ? 32767 : v < -32768 ? -32768 : (int32_t)v;
}

int32_t mic_reader_read(mic_reader *s, const mic_ring *r, void *out, int32_t frames, int32_t capacity) {
    int32_t n = mic_reader_filled(s, r, capacity);
    if (n > frames) n = frames;
    if (n <= 0 || !out) return 0;
    const uint64_t step = step_of(s, r);
    const int gained = s->gain != 1.0f;
    int16_t *o16 = (int16_t *)out;
    float *of = (float *)out;
    for (int32_t k = 0; k < n; k++) {
        // The source frames this one spans, [frac, frac + step) from pos: their mean (a stream slower than the source gets the
        // mean of each span; a faster one repeats the frame it is in).
        const uint64_t end = (uint64_t)s->frac + step;
        uint32_t count = (uint32_t)(end >> 32);
        const uint32_t take = count ? count : 1;
        int64_t left = 0, right = 0;
        for (uint32_t i = 0; i < take; i++) {
            const uint32_t f = r->frames[(s->pos + i) & MIC_RING_MASK];
            left += (int16_t)(uint16_t)f, right += (int16_t)(uint16_t)(f >> 16);
        }
        left /= take, right /= take;
        s->pos += count, s->frac = (uint32_t)end;
        if (gained) left = (int64_t)((float)left * s->gain), right = (int64_t)((float)right * s->gain);
        if (s->channels == 1) {
            const int32_t mono = clamp16((left + right) / 2);
            if (s->format == MIC_FORMAT_FLOAT) of[k] = (float)mono / 32768.0f;
            else o16[k] = (int16_t)mono;
        } else {
            const int32_t l = clamp16(left), rr = clamp16(right);
            if (s->format == MIC_FORMAT_FLOAT) of[2 * k] = (float)l / 32768.0f, of[2 * k + 1] = (float)rr / 32768.0f;
            else o16[2 * k] = (int16_t)l, o16[2 * k + 1] = (int16_t)rr;
        }
    }
    return n;
}
