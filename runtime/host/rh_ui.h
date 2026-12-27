/* rh_ui.h - the runner's small pictures: corner messages, the load bar, and drawing for the state panels.
 *
 * Part of the recomp host (the runner modules of the C:\agent recomp ports), GPL-3.0-or-later. Drawn with recomp-common's
 * dot font (text.h). Pixels are 0xAABBGGRR (red in the low byte), as the menu's; colours too. */
#ifndef RH_UI_H
#define RH_UI_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Primitives over a w x h picture: a box blended by the colour's alpha, text in the dot font (`dot` pixels a dot; a
 * line is 10 dots, a character 6), a picture scaled into a box keeping its shape (src 0xAABBGGRR, nearest). */
void rh_ui_fill(uint32_t *px, int w, int h, int x, int y, int bw, int bh, uint32_t color);
void rh_ui_frame(uint32_t *px, int w, int h, int x, int y, int bw, int bh, int thick, uint32_t color);
void rh_ui_text(uint32_t *px, int w, int h, int x, int y, int dot, uint32_t color, const char *s);
int rh_ui_text_width(const char *s, int dot);
void rh_ui_picture(uint32_t *px, int w, int h, int x, int y, int bw, int bh, const uint32_t *src, int sw, int sh);

/* The family's 8x8 font (rh_font8.h, public domain), in capitals: `scale` pixels a font pixel, 8 x scale a
 * character. rh_ui_glyph8: a character's rows (bit 0 the left pixel), '?' for one it lacks. */
void rh_ui_text8(uint32_t *px, int w, int h, int x, int y, int scale, uint32_t color, const char *s);
int rh_ui_text8_width(const char *s, int scale);
const uint8_t *rh_ui_glyph8(uint32_t codepoint);
uint32_t rh_ui_next_char(const char **s); /* the next UTF-8 character of *s (0 at its end) */

/* The performance overlay's card (perf_overlay.cpp) and the toasts share one size, one shape and one opacity
 * (RUNNER_MENUS.md sections 1 and 10; owner 2026-12-26). For a window `out_height` pixels tall: the scale k (1 at 1080
 * lines, 0.5 to 3), the font's dot in whole pixels (capitals are 7 dots) and the corners' radius. rh_ui_card_back fills
 * a w x h picture with `color` inside those corners and leaves it clear outside them (written, not blended). */
float rh_ui_card_scale(int out_height);
int rh_ui_card_dot(int out_height);
float rh_ui_card_radius(int out_height);
void rh_ui_card_back(uint32_t *px, int w, int h, float radius, uint32_t color);

/* Toasts (the corner message and the hold bar): the performance overlay's font and size on the pause menu's navy at the pause menu's opacity.
 * rh_ui_toast_opacity sets that opacity, 0 to 100 (the runner passes its [menu] opacity before drawing a toast); the
 * letters stay opaque. */
#define RH_UI_TOAST_BACK 0x00311A10u /* the pause menu's panel colour (rh_menu.cpp's family_colors), without alpha */
#define RH_UI_TOAST_TEXT 0xFFEAF1F2u /* the pause menu's text white */
void rh_ui_toast_opacity(int percent);

/* A corner message for a window `out_height` pixels tall: its size, and drawn into a picture of that size (its box
 * fills the picture). Drawn 1:1, its letters are the performance overlay's size. */
void rh_ui_notice_size(const char *text, int out_height, int *w, int *h);
void rh_ui_notice(uint32_t *px, int w, int h, const char *text, int out_height);

/* The bar shown while a load key is held: "Hold to load slot N" and how far along (0 to 1): a toast too, drawn 1:1.
 * RH_HOLD_MAX_PX: the pixels its largest size takes. */
enum { RH_HOLD_MAX_PX = 130 * 6 * 22 * 6 };
void rh_ui_hold_size(int out_height, int *w, int *h);
void rh_ui_hold(uint32_t *px, int out_height, int slot, float done);

/* The family's colours */
#define RH_UI_PANEL 0xF0241A16u
#define RH_UI_TEXT 0xFFFFFFFFu
#define RH_UI_DIM 0xFFB0A4A0u
#define RH_UI_ACCENT 0xFF3CC8FFu
#define RH_UI_EMPTY 0xFF3A302Cu

#ifdef __cplusplus
}
#endif
#endif
