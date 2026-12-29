#ifndef BT_PERF_OVERLAY_H
#define BT_PERF_OVERLAY_H

#include <stdint.h>

/* The performance overlay: a small card in a corner of the window with the frame rate, the frame time, the 1% low,
 * the game's speed and a graph of the last 300 frame times; under it, a histogram of the last 3600 frame times (about a
 * minute), from which the 1% and 0.1% lows and the hitch count are taken. Ported from Super3D's metrics panel
 * (runtime/src/overlay/overlay.cpp, draw_metrics; MIT, Copyright (c) 2026 vfjoo888), drawn in software here since the
 * Black Tiger runner has no ImGui. F10 or GRAPHICS > Performance overlay switches it on and off (settings.ini [video]
 * perf_overlay, perf_overlay_position). */

#ifdef __cplusplus
extern "C" {
#endif

/* Each presented frame: the time now (ns, any monotonic clock) and how many board frames ran for it (4 in fast
 * forward). target_hz: the board's own frame rate. */
void perf_overlay_presented(uint64_t now_ns, int board_frames, double target_hz);
/* The stages of the loop iteration that ends with the next perf_overlay_presented call (ms each), the sound buffered
 * and the audio underruns so far. A present that comes more than 1.5 frames after the previous one is a hitch: it is
 * logged to stderr with these stages, whether or not the overlay is shown. */
enum { PERF_STAGE_EVENTS, PERF_STAGE_EMULATE, PERF_STAGE_AUDIO, PERF_STAGE_HOST, PERF_STAGE_WAIT, PERF_STAGE_PRESENT,
       PERF_STAGE_COUNT };
void perf_overlay_stages(const double ms[PERF_STAGE_COUNT], double audio_ms, unsigned underruns);
/* The guest's work so far that translated code ran, and that the interpreter ran (instructions or cycles: one unit for
 * both), for the card's Native row: the share of the last half second. Called once a presented frame; never called, no row. */
void perf_overlay_execution(uint64_t native, uint64_t interpreted);
/* How frames are paced, for the card (e.g. "VSYNC 60 HZ", "TIMER"). */
void perf_overlay_set_pacing(const char *text);
/* How opaque the card's background is, 0 to 100: Display > Menu opacity, as the menu and the toasts. */
void perf_overlay_set_opacity(int percent);
/* The rendering backend actually in use, for the card's GPU row (family standard rule 5); e.g. "vulkan". */
void perf_overlay_set_backend(const char *text);
/* A line of totals on stderr: frames, hitches, 1% and 0.1% lows. */
void perf_overlay_summary(void);
/* Forget the history (after a pause: the time in the menu is not a frame). */
void perf_overlay_reset(void);
/* The card at the size it is drawn at for a window `out_height` pixels tall: its pixels (32-bit, red in the low byte,
 * SDL_PIXELFORMAT_ABGR8888, with alpha), width and height. NULL when there is nothing to show yet. */
const uint32_t *perf_overlay_draw(int out_height, int *width, int *height);

#ifdef __cplusplus
}
#endif

#endif
