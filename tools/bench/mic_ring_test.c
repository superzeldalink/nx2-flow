// mic_ring_test.c: the loader's microphone ring and stream conversion (loader/runtime/mic_ring.c), on the PC.
// cc -O1 -Wall -Wextra -fsanitize=address,undefined -I loader/runtime tools/bench/mic_ring_test.c loader/runtime/mic_ring.c
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "mic_ring.h"

static int failed;
#define CHECK(c, ...) do { if (!(c)) { failed++; printf("FAIL %s:%d: ", __FILE__, __LINE__); printf(__VA_ARGS__); printf("\n"); } } while (0)

static mic_ring ring;
static void put_ramp(uint32_t frames, uint32_t channels, int start) {  // left = start + i, right = start + i + 2
    int16_t *pcm = malloc(sizeof(int16_t) * frames * channels);
    for (uint32_t i = 0; i < frames; i++) {
        pcm[i * channels] = (int16_t)(start + (int)i);
        if (channels > 1) pcm[i * channels + 1] = (int16_t)(start + (int)i + 2);
    }
    mic_ring_put(&ring, pcm, frames, channels);
    free(pcm);
}
static mic_reader reader(int rate, int channels, int format) {
    mic_reader s;
    memset(&s, 0, sizeof s);
    s.rate = rate, s.channels = channels, s.format = format, s.gain = 1.0f;
    mic_reader_reset(&s, &ring);
    return s;
}

int main(void) {
    memset(&ring, 0, sizeof ring);
    ring.rate = 48000;
    {  // 48 kHz mono 16-bit (Ocarina of Time's): the mean of the two channels, frame by frame
        mic_reader s = reader(48000, 1, MIC_FORMAT_INT16);
        CHECK(mic_reader_filled(&s, &ring, 4800) == 0, "empty");
        put_ramp(1000, 2, 100);
        CHECK(mic_reader_filled(&s, &ring, 4800) == 1000, "filled %d", mic_reader_filled(&s, &ring, 4800));
        int16_t out[1000];
        CHECK(mic_reader_read(&s, &ring, out, 256, 4800) == 256, "read 256");
        int bad = 0;
        for (int i = 0; i < 256; i++) bad += out[i] != 100 + i + 1;
        CHECK(!bad, "mono values: %d wrong, first %d", bad, out[0]);
        CHECK(mic_reader_filled(&s, &ring, 4800) == 744, "left %d", mic_reader_filled(&s, &ring, 4800));
        CHECK(mic_reader_read(&s, &ring, out, 1000, 4800) == 744, "read the rest");
        CHECK(out[743] == 100 + 999 + 1, "last %d", out[743]);
        CHECK(mic_reader_read(&s, &ring, out, 10, 4800) == 0, "nothing more");
        put_ramp(10, 2, 0);
        CHECK(mic_reader_filled(&s, &ring, 5) == 5, "capacity caps the count");
    }
    {  // stereo 16-bit: as it came
        mic_reader s = reader(48000, 2, MIC_FORMAT_INT16);
        put_ramp(50, 2, -20);
        int16_t out[100];
        CHECK(mic_reader_read(&s, &ring, out, 50, 0) == 50, "stereo read");
        CHECK(out[0] == -20 && out[1] == -18 && out[98] == 29 && out[99] == 31, "stereo values %d %d %d %d", out[0], out[1], out[98], out[99]);
    }
    {  // a mono source (one channel put): both channels the same
        mic_reader s = reader(48000, 2, MIC_FORMAT_INT16);
        put_ramp(4, 1, 7);
        int16_t out[8];
        CHECK(mic_reader_read(&s, &ring, out, 4, 0) == 4 && out[0] == 7 && out[1] == 7 && out[6] == 10 && out[7] == 10, "mono source");
    }
    {  // 8 kHz: the mean of each six source frames; a frame only once all six are in
        mic_reader s = reader(8000, 1, MIC_FORMAT_INT16);
        put_ramp(5, 2, 0);
        CHECK(mic_reader_filled(&s, &ring, 0) == 0, "five of six: none yet");
        put_ramp(13, 2, 5);
        CHECK(mic_reader_filled(&s, &ring, 0) == 3, "18 source frames: 3 (%d)", mic_reader_filled(&s, &ring, 0));
        int16_t out[3];
        CHECK(mic_reader_read(&s, &ring, out, 3, 0) == 3, "8 kHz read");
        // left 0..5 mean 2 (2.5 truncated), right +2: mono (2 + 4) / 2 = 3; then 6..11: (8 + 10) / 2 = 9
        CHECK(out[0] == 3 && out[1] == 9 && out[2] == 15, "8 kHz values %d %d %d", out[0], out[1], out[2]);
    }
    {  // 44.1 kHz: a step that isn't whole; the count matches the source's time
        mic_reader s = reader(44100, 1, MIC_FORMAT_INT16);
        put_ramp(4800, 2, 0);
        const int n = mic_reader_filled(&s, &ring, 0);
        CHECK(n == 4410 || n == 4409, "44.1 kHz from 4800 source frames: %d", n);
        int16_t *out = malloc(sizeof(int16_t) * 4410);
        CHECK(mic_reader_read(&s, &ring, out, 4410, 0) == n, "44.1 kHz read");
        CHECK(mic_reader_filled(&s, &ring, 0) == 0, "all read");
        free(out);
    }
    {  // 96 kHz: each source frame twice
        mic_reader s = reader(96000, 1, MIC_FORMAT_INT16);
        put_ramp(3, 2, 10);
        int16_t out[6];
        CHECK(mic_reader_filled(&s, &ring, 0) == 6, "96 kHz filled %d", mic_reader_filled(&s, &ring, 0));
        CHECK(mic_reader_read(&s, &ring, out, 6, 0) == 6, "96 kHz read");
        CHECK(out[0] == 11 && out[1] == 11 && out[2] == 12 && out[5] == 13, "96 kHz values %d %d %d %d", out[0], out[1], out[2], out[5]);
    }
    {  // float, and gain with clamping
        mic_reader s = reader(48000, 1, MIC_FORMAT_FLOAT);
        int16_t pcm[4] = {16384, 16384, -32768, -32768};
        mic_ring_put(&ring, pcm, 2, 2);
        float out[2];
        CHECK(mic_reader_read(&s, &ring, out, 2, 0) == 2 && fabsf(out[0] - 0.5f) < 1e-6f && fabsf(out[1] + 1.0f) < 1e-6f, "float %f %f", out[0], out[1]);
        mic_reader g = reader(48000, 1, MIC_FORMAT_INT16);
        g.gain = 4.0f;
        mic_ring_put(&ring, pcm, 2, 2);
        int16_t o[2];
        CHECK(mic_reader_read(&g, &ring, o, 2, 0) == 2 && o[0] == 32767 && o[1] == -32768, "gain clamps %d %d", o[0], o[1]);
    }
    {  // a stream far behind: its oldest frames are gone, it goes on from the newest half
        mic_reader s = reader(48000, 1, MIC_FORMAT_INT16);
        put_ramp(MIC_RING_FRAMES, 2, 0);
        const int n = mic_reader_filled(&s, &ring, 0);
        CHECK(s.overruns == 1 && n == (int)MIC_RING_FRAMES / 2, "overrun: %u, %d", s.overruns, n);
        int16_t *out = malloc(sizeof(int16_t) * MIC_RING_FRAMES);
        CHECK(mic_reader_read(&s, &ring, out, (int32_t)MIC_RING_FRAMES, 0) == n, "read after the overrun");
        CHECK(out[0] == (int16_t)(MIC_RING_FRAMES / 2 + 1), "the newest half: first %d", out[0]);
        free(out);
    }
    {  // purge = reset: only what comes in after
        mic_reader s = reader(48000, 1, MIC_FORMAT_INT16);
        put_ramp(100, 2, 0);
        mic_reader_reset(&s, &ring);
        CHECK(mic_reader_filled(&s, &ring, 0) == 0, "purged");
        int16_t out[1];
        CHECK(mic_reader_read(&s, NULL == out ? NULL : &ring, NULL, 1, 0) == 0, "no buffer, nothing");
    }
    printf(failed ? "%d FAILED\n" : "all mic_ring checks passed\n", failed);
    return failed != 0;
}
