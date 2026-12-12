// mic_ring.h: the console microphone's frames as they come in, and a game's stream reading them in its own format (mic.c).
// No libnx here: tools/bench/mic_ring_test.c builds mic_ring.c on the PC.
#pragma once
#include <stdint.h>

#define MIC_RING_FRAMES 32768u  // some 0.68 s at 48 kHz
#define MIC_RING_MASK (MIC_RING_FRAMES - 1)
#define MIC_FORMAT_INT16 2      // nn::audio::SampleFormat: PcmInt16
#define MIC_FORMAT_FLOAT 5      // PcmFloat

typedef struct {
    uint64_t written;                  // frames put in, in all (the number of the next one); written last, with release
    uint32_t rate;                     // the source's frames a second
    uint32_t frames[MIC_RING_FRAMES];  // left | right << 16, 16-bit each
} mic_ring;

typedef struct {
    uint64_t pos;       // the next source frame this stream reads
    uint32_t frac;      // and how far into it, of 2^32 (a stream at a rate other than the source's)
    int32_t rate;       // the stream's frames a second
    int32_t channels;   // 1 or 2
    int32_t format;     // MIC_FORMAT_*
    float gain;
    uint32_t overruns;  // times the stream fell so far behind that its oldest frames were gone
} mic_reader;

void mic_ring_put(mic_ring *r, const int16_t *pcm, uint32_t frames, uint32_t channels);
void mic_reader_reset(mic_reader *s, const mic_ring *r);  // from the next frame to come in
int32_t mic_reader_filled(mic_reader *s, const mic_ring *r, int32_t capacity);
int32_t mic_reader_read(mic_reader *s, const mic_ring *r, void *out, int32_t frames, int32_t capacity);
