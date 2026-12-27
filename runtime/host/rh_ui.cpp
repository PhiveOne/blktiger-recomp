// rh_ui.cpp - rh_ui.h on recomp-common's text.h. Part of the recomp host; GPL-3.0-or-later.
#include "rh_ui.h"

#include <cmath>
#include <cstdio>
#include <cstring>

#include "recomp-common/text.h"
#include "rh_font8.h"

using recomp::text::Canvas;
using recomp::text::Color;

static Color color_of(uint32_t c) {
    return Color{uint8_t(c), uint8_t(c >> 8), uint8_t(c >> 16), uint8_t(c >> 24)};
}

extern "C" void rh_ui_fill(uint32_t *px, int w, int h, int x, int y, int bw, int bh, uint32_t color) {
    if (!px || bw <= 0 || bh <= 0) return;
    if ((color >> 24) == 0xFF) { // (opaque: plain writes)
        for (int yy = y < 0 ? 0 : y; yy < y + bh && yy < h; yy++)
            for (int xx = x < 0 ? 0 : x; xx < x + bw && xx < w; xx++) px[(size_t)yy * w + xx] = color;
        return;
    }
    Canvas{px, w, h}.Fill(float(x), float(y), float(bw), float(bh), color_of(color));
}

extern "C" void rh_ui_frame(uint32_t *px, int w, int h, int x, int y, int bw, int bh, int t, uint32_t color) {
    rh_ui_fill(px, w, h, x, y, bw, t, color);
    rh_ui_fill(px, w, h, x, y + bh - t, bw, t, color);
    rh_ui_fill(px, w, h, x, y + t, t, bh - 2 * t, color);
    rh_ui_fill(px, w, h, x + bw - t, y + t, t, bh - 2 * t, color);
}

extern "C" void rh_ui_text(uint32_t *px, int w, int h, int x, int y, int dot, uint32_t color, const char *s) {
    if (!px || !s) return;
    Canvas{px, w, h}.Chars(float(x), float(y), float(dot), s, strlen(s), color_of(color));
}

extern "C" int rh_ui_text_width(const char *s, int dot) {
    return s ? int(recomp::text::TextWidth(s, float(dot))) - dot : 0; // (without the last character's gap)
}

extern "C" void rh_ui_picture(uint32_t *px, int w, int h, int x, int y, int bw, int bh, const uint32_t *src, int sw,
                              int sh) {
    if (!px || !src || sw <= 0 || sh <= 0 || bw <= 0 || bh <= 0) return;
    int dw = bw, dh = int((long long)bw * sh / sw);
    if (dh > bh) dh = bh, dw = int((long long)bh * sw / sh);
    const int ox = x + (bw - dw) / 2, oy = y + (bh - dh) / 2;
    for (int yy = 0; yy < dh; yy++) {
        const int ty = oy + yy;
        if (ty < 0 || ty >= h) continue;
        const uint32_t *row = src + (size_t)(yy * sh / dh) * sw;
        for (int xx = 0; xx < dw; xx++) {
            const int tx = ox + xx;
            if (tx >= 0 && tx < w) px[(size_t)ty * w + tx] = row[xx * sw / dw] | 0xFF000000u;
        }
    }
}

// The performance overlay's card and the toasts: the same letters' size, corners and opacity (RUNNER_MENUS.md sections 1
// and 10; 2026-12-26, the owner: "Runner's toast messages get rounded corners that match performance overlay", "font size
// should match the performance overlay's font size", "Performance Overlay also gets menu family opacity"). The sizes are
// Super3D's card's, in pixels at 1080 lines, scaled with the window.
extern "C" float rh_ui_card_scale(int out_height) {
    const float k = float(out_height) / 1080.0f;
    return k < 0.5f ? 0.5f : k > 3.0f ? 3.0f : k;
}
extern "C" int rh_ui_card_dot(int out_height) { // (14 pixel capitals at 1080 lines)
    const int dot = int(std::lround(2.0f * rh_ui_card_scale(out_height)));
    return dot < 1 ? 1 : dot;
}
extern "C" float rh_ui_card_radius(int out_height) { return 12.0f * rh_ui_card_scale(out_height); }
extern "C" void rh_ui_card_back(uint32_t *px, int w, int h, float radius, uint32_t color) {
    if (!px || w <= 0 || h <= 0) return;
    const float most = float(w < h ? w : h) / 2.0f;
    if (radius > most) radius = most;
    for (int y = 0; y < h; y++) {
        const float cy = float(y) + 0.5f, ey = cy < radius ? cy - radius : cy > h - radius ? cy - (h - radius) : 0.0f;
        for (int x = 0; x < w; x++) {
            const float cx = float(x) + 0.5f, ex = cx < radius ? cx - radius : cx > w - radius ? cx - (w - radius) : 0.0f;
            px[(size_t)y * w + x] = ex * ex + ey * ey <= radius * radius ? color : 0u;
        }
    }
}

// Toasts: the card's own font (recomp-common's 5x7, upper and lower case) at the card's size, in the menu's white on the
// pause menu's navy at the pause menu's opacity, with the card's corners. (Not the menu's 8x8 capitals: at the same
// height they are wider and heavier, and read as a larger size. Owner, 2026-12-26: "font size for the toast messages
// should be the same size as the performance overlay fonts size".)
static int s_toast_opacity = 75;
extern "C" void rh_ui_toast_opacity(int percent) { s_toast_opacity = percent < 0 ? 0 : percent > 100 ? 100 : percent; }
static void toast_back(uint32_t *px, int w, int h, int out_height) {
    rh_ui_card_back(px, w, h, rh_ui_card_radius(out_height),
                    (uint32_t)(s_toast_opacity * 255 / 100) << 24 | RH_UI_TOAST_BACK);
}

// A corner message: the text on that box.
extern "C" void rh_ui_notice_size(const char *text, int out_height, int *w, int *h) {
    const int dot = rh_ui_card_dot(out_height);
    *w = rh_ui_text_width(text, dot) + 16 * dot; // (8 dots each side, clear of the corners)
    *h = 16 * dot;
}
extern "C" void rh_ui_notice(uint32_t *px, int w, int h, const char *text, int out_height) {
    const int dot = rh_ui_card_dot(out_height);
    toast_back(px, w, h, out_height);
    rh_ui_text(px, w, h, 8 * dot, (h - 7 * dot) / 2, dot, RH_UI_TOAST_TEXT, text); // (capitals: 7 rows)
}

extern "C" void rh_ui_hold_size(int out_height, int *w, int *h) {
    const int dot = rh_ui_card_dot(out_height);
    *w = 130 * dot, *h = 22 * dot;
}
extern "C" void rh_ui_hold(uint32_t *px, int out_height, int slot, float done) {
    const int dot = rh_ui_card_dot(out_height);
    int w, h;
    rh_ui_hold_size(out_height, &w, &h);
    toast_back(px, w, h, out_height);
    char text[40];
    snprintf(text, sizeof text, "Hold to load slot %d", slot);
    rh_ui_text(px, w, h, (w - rh_ui_text_width(text, dot)) / 2, 4 * dot, dot, RH_UI_TOAST_TEXT, text);
    if (done < 0) done = 0;
    if (done > 1) done = 1;
    const int x = 8 * dot, bar = w - 2 * x;
    rh_ui_fill(px, w, h, x, 15 * dot, bar, 3 * dot, RH_UI_EMPTY);
    rh_ui_fill(px, w, h, x, 15 * dot, int(bar * done), 3 * dot, RH_UI_ACCENT);
}

// ---- the 8x8 font ----------------------------------------------------------------------------------------------

extern "C" uint32_t rh_ui_next_char(const char **s) {
    const unsigned char *p = reinterpret_cast<const unsigned char *>(*s);
    if (!*p) return 0;
    uint32_t c = *p++;
    int more = c >= 0xF0 ? 3 : c >= 0xE0 ? 2 : c >= 0xC0 ? 1 : 0;
    if (more) c &= 0x3Fu >> more;
    while (more-- > 0 && (*p & 0xC0) == 0x80) c = c << 6 | (*p++ & 0x3Fu);
    *s = reinterpret_cast<const char *>(p);
    return c;
}

extern "C" const uint8_t *rh_ui_glyph8(uint32_t c) {
    if (c >= 'a' && c <= 'z') c -= 32;                                 // (capitals)
    else if (c >= 0xE0 && c <= 0xFE && c != 0xF7) c -= 0x20;           // (accented capitals)
    else if (c == 0xFF) c = 'Y';
    if (c >= 32 && c <= 126) return rh_font8_ascii[c - 32];
    if (c >= 0xC0 && c <= 0xFF) return rh_font8_latin[c - 0xC0];
    return rh_font8_ascii['?' - 32];
}

extern "C" int rh_ui_text8_width(const char *s, int scale) {
    int n = 0;
    while (s && rh_ui_next_char(&s)) n++;
    return n * 8 * (scale < 1 ? 1 : scale);
}

extern "C" void rh_ui_text8(uint32_t *px, int w, int h, int x, int y, int scale, uint32_t color, const char *s) {
    if (!px || !s) return;
    if (scale < 1) scale = 1;
    for (uint32_t c; (c = rh_ui_next_char(&s)) != 0; x += 8 * scale) {
        const uint8_t *g = rh_ui_glyph8(c);
        for (int row = 0; row < 8; row++)
            for (int col = 0; col < 8; col++)
                if (g[row] >> col & 1) rh_ui_fill(px, w, h, x + col * scale, y + row * scale, scale, scale, color);
    }
}
