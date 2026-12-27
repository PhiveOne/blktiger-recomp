#ifndef BT_AUDIO_OUT_H
#define BT_AUDIO_OUT_H

/* The runner's sound output: a lock-free ring buffer that the SDL audio callback drains, filled once per frame through
 * a resampler whose rate follows how full the buffer is (dynamic rate control, the technique byuu described and
 * RetroArch calls "audio sync"). The pitch bends by at most 0.5 %, which nobody hears, and in exchange the buffer
 * neither runs dry nor grows: no queue to throw away, no gaps, no drift between the picture's clock and the sound
 * card's. */

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Open the default device at `rate` Hz, 16-bit stereo, aiming to keep `latency_ms` of sound buffered. 1 on success. */
int audio_out_open(unsigned rate, int latency_ms);
void audio_out_close(void);
/* Queue `frames` stereo frames (interleaved L R) made at the device rate by one or more board frames. `speed`: the
 * emulation's speed against real time (1.0 at the board's own rate; 60 / 59.637 when locked to a 60 Hz display). */
void audio_out_push(const int16_t *stereo, size_t frames, double speed);
/* Drop what is buffered (after a pause, a state load, fast forward); playback resumes once the buffer has refilled. */
void audio_out_clear(void);
void audio_out_pause(int paused);
/* Buffered sound in milliseconds, and the number of times the callback ran dry while playing. */
double audio_out_buffered_ms(void);
unsigned audio_out_underruns(void);

#ifdef __cplusplus
}
#endif

#endif
