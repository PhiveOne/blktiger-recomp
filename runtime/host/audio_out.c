/* audio_out.c - the runner's sound output (audio_out.h).
 *
 * One producer (the frame loop) and one consumer (SDL's audio-stream callback) share a ring of stereo frames through two
 * free-running counters. Each frame the producer resamples the board's sound by a step of
 *     speed * (1 + MAX_DEVIATION * (fill - target) / target)
 * so a buffer above its target is drained a little faster and one below it a little slower. `speed` takes out the
 * known difference between the emulation's rate and real time (a 59.637 Hz board shown at 60 Hz), the fill term the
 * rest (the sound card's own clock, timer error). When the callback does run dry it fades the last sample out instead
 * of clicking, and waits for the buffer to refill to its target before playing again. */
#include "audio_out.h"

#include <SDL3/SDL.h>
#include <stdatomic.h>
#include <stdio.h>
#include <string.h>

#define RING_FRAMES 16384u      /* stereo frames (a power of two): 341 ms at 48 kHz */
#define RING_MASK (RING_FRAMES - 1u)
#define MAX_DEVIATION 0.005     /* the most the rate control bends the pitch */
#define FADE_FRAMES 64

static int16_t s_ring[RING_FRAMES * 2];
static atomic_uint s_write, s_read;     /* frames, free-running (they wrap together) */
static atomic_int s_priming;            /* 1: the callback plays silence until the buffer reaches the target */
static atomic_uint s_underruns;
static SDL_AudioStream *s_stream;
static SDL_AudioDeviceID s_device;
static unsigned s_rate, s_target;       /* target fill, frames */

/* producer side */
static int16_t s_prev[2];
static double s_frac;
static double s_fill_avg;

/* consumer side */
static int16_t s_last[2];
static int16_t s_out[RING_FRAMES * 2];    /* the callback's output, put into the stream */

static void SDLCALL callback(void *userdata, SDL_AudioStream *stream, int additional_amount, int total_amount)
{
    (void)userdata; (void)total_amount;
    int16_t *out = s_out;
    unsigned want = (unsigned)additional_amount / 4u;
    if (want > RING_FRAMES) want = RING_FRAMES;
    const unsigned r = atomic_load_explicit(&s_read, memory_order_relaxed);
    const unsigned avail = atomic_load_explicit(&s_write, memory_order_acquire) - r;
    unsigned n = 0;
    if (atomic_load_explicit(&s_priming, memory_order_relaxed) && avail >= s_target)
        atomic_store_explicit(&s_priming, 0, memory_order_relaxed);
    if (!atomic_load_explicit(&s_priming, memory_order_relaxed)) {
        n = avail < want ? avail : want;
        for (unsigned i = 0; i < n; i++) {
            const unsigned at = ((r + i) & RING_MASK) * 2u;
            out[2 * i] = s_ring[at];
            out[2 * i + 1] = s_ring[at + 1];
        }
        atomic_store_explicit(&s_read, r + n, memory_order_release);
        if (n) { s_last[0] = out[2 * n - 2]; s_last[1] = out[2 * n - 1]; }
        if (n < want) {                    /* ran dry: wait for the buffer to refill before playing again */
            atomic_fetch_add_explicit(&s_underruns, 1u, memory_order_relaxed);
            atomic_store_explicit(&s_priming, 1, memory_order_relaxed);
        }
    }
    for (unsigned i = n; i < want; i++) {  /* the rest: the last sample faded out, then silence */
        const unsigned k = i - n;
        const int scale = k < FADE_FRAMES ? (int)(FADE_FRAMES - 1 - k) : 0;
        out[2 * i] = (int16_t)(s_last[0] * scale / FADE_FRAMES);
        out[2 * i + 1] = (int16_t)(s_last[1] * scale / FADE_FRAMES);
    }
    if (want > n) s_last[0] = s_last[1] = 0;
    SDL_PutAudioStreamData(stream, out, (int)(want * 4u));
}

int audio_out_open(unsigned rate, int latency_ms)
{
    SDL_AudioSpec want;
    memset(&want, 0, sizeof want);
    want.freq = (int)rate; want.format = SDL_AUDIO_S16; want.channels = 2;
    s_stream = SDL_OpenAudioDeviceStream(SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK, &want, callback, NULL);
    if (!s_stream) { fprintf(stderr, "[audio] %s\n", SDL_GetError()); return 0; }
    s_device = SDL_GetAudioStreamDevice(s_stream);
    s_rate = rate;
    /* at least two device buffers and a frame and a half of sound, so a pull and a frame's push can both be in flight */
    SDL_AudioSpec have; int have_samples = 0;
    SDL_GetAudioDeviceFormat(s_device, &have, &have_samples);
    unsigned target = (unsigned)((uint64_t)rate * (unsigned)(latency_ms > 0 ? latency_ms : 0) / 1000u);
    const unsigned floor = 2u * (unsigned)have_samples + rate * 3u / 120u;
    if (target < floor) target = floor;
    if (target > RING_FRAMES / 2u) target = RING_FRAMES / 2u;
    s_target = target;
    fprintf(stderr, "[audio] %u Hz, device buffer %d frames, target %.1f ms buffered (rate control +/-%.1f%%)\n", rate,
            have_samples, (double)s_target * 1000.0 / rate, MAX_DEVIATION * 100.0);
    audio_out_clear();
    SDL_ResumeAudioDevice(s_device);
    return 1;
}

void audio_out_close(void)
{
    if (s_stream) SDL_DestroyAudioStream(s_stream);
    s_stream = NULL;
    s_device = 0;
}

void audio_out_clear(void)
{
    if (s_stream) SDL_LockAudioStream(s_stream);
    atomic_store(&s_read, atomic_load(&s_write));
    atomic_store(&s_priming, 1);
    if (s_stream) SDL_UnlockAudioStream(s_stream);
    s_prev[0] = s_prev[1] = 0;
    s_frac = 0;
    s_fill_avg = -1;
}

void audio_out_pause(int paused)
{
    if (s_device) { if (paused) SDL_PauseAudioDevice(s_device); else SDL_ResumeAudioDevice(s_device); }
}

void audio_out_push(const int16_t *in, size_t frames, double speed)
{
    if (!s_device || !frames) return;
    unsigned w = atomic_load_explicit(&s_write, memory_order_relaxed);
    const unsigned fill = w - atomic_load_explicit(&s_read, memory_order_acquire);
    /* the fill swings by a device buffer and a frame within each frame: steer by its average */
    s_fill_avg = s_fill_avg < 0 ? (double)fill : s_fill_avg * 0.95 + (double)fill * 0.05;
    double error = (s_fill_avg - (double)s_target) / (double)s_target;
    if (error > 1) error = 1;
    if (error < -1) error = -1;
    if (speed < 0.5 || speed > 2.0) speed = 1.0;
    const double step = speed * (1.0 + MAX_DEVIATION * error);
    unsigned room = RING_FRAMES - fill;
    for (size_t i = 0; i < frames; i++) {
        const int16_t l = in[2 * i], r = in[2 * i + 1];
        while (s_frac < 1.0) {                 /* linear interpolation: the step stays within 1 % of 1 */
            if (room) {
                const unsigned at = (w & RING_MASK) * 2u;
                s_ring[at] = (int16_t)(s_prev[0] + (int)((double)(l - s_prev[0]) * s_frac));
                s_ring[at + 1] = (int16_t)(s_prev[1] + (int)((double)(r - s_prev[1]) * s_frac));
                w++; room--;
            }
            s_frac += step;
        }
        s_frac -= 1.0;
        s_prev[0] = l; s_prev[1] = r;
    }
    atomic_store_explicit(&s_write, w, memory_order_release);
}

double audio_out_buffered_ms(void)
{
    if (!s_device || !s_rate) return 0;
    const unsigned fill = atomic_load(&s_write) - atomic_load(&s_read);
    return (double)fill * 1000.0 / (double)s_rate;
}

unsigned audio_out_underruns(void) { return atomic_load(&s_underruns); }
