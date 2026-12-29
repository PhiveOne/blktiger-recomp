/* rh_runner.c - rh_runner.h: the recomp family's window and frame loop on SDL3. Part of the recomp host; GPL-3.0-or-later.
 * Written for nesrecomp (nes_runner.c) and made machine-neutral for the board and console ports. */
#ifndef SDL_MAIN_HANDLED
#define SDL_MAIN_HANDLED
#endif
#include <SDL3/SDL.h>
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#ifdef _WIN32
#include <direct.h>
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <mmsystem.h> /* timeBeginPeriod (winmm) */
#define make_dir(p) _mkdir(p)
#else
#include <sys/stat.h>
#define make_dir(p) mkdir(p, 0755)
#endif

#include "audio_out.h"
#include "perf_overlay.h"
#include "rh_input.h"
#include "rh_runner.h"
#include "rh_states.h"
#include "rh_ui.h"
#include "rh_vulkan.h"
#include "rh_display_shader.h"

static const RhMachine *M;

static char s_base[1024]; /* the executable's folder, with a trailing separator */
static char s_path_buf[4][1200];
static int s_path_next;
static const char *exe_relative(const char *name) {
    char *out = s_path_buf[s_path_next++ & 3];
    snprintf(out, sizeof s_path_buf[0], "%s%s", s_base, name);
    return out;
}
const char *rh_runner_path(const char *name) { return exe_relative(name); }
static double frame_seconds(void) { return M->frame_seconds > 0 ? M->frame_seconds : 1.0 / 60.0; }

/* ------------------------------------------------------------ the loop's state */

static SDL_Window *s_win;
static SDL_Renderer *s_ren;
/* Graphics > Shader: the display shader (shaders/display.hlsl, pcenginerecomp's) needs SDL's GPU renderer, so with a
 * shader chosen the renderer is SDL_CreateGPURenderer over an SDL_GPU device (Vulkan, then Direct3D 12) */
#if SDL_VERSION_ATLEAST(3, 4, 0)
#define RH_GPU_SHADER 1
static SDL_GPUDevice *s_gpu;
static SDL_GPUShader *s_shader;
static SDL_GPURenderState *s_shader_state;
#endif
static int s_shader_on; /* the renderer in use draws the game through the display shader */
static int s_running = 1, s_fast_forward;
static void settings_save(void);
static int s_hold_slot, s_hold_key; /* a load key or button held: the slot, and the scancode (-1: player 1's button) */
static uint64_t s_hold_since;
static uint32_t s_hold_pixels[RH_HOLD_MAX_PX];
static char s_toast[96]; /* the message in the bottom left corner, and in the window title */
static uint64_t s_toast_until;
static uint32_t *s_toast_px;
static int s_toast_w, s_toast_h;
static int s_toast_vh; /* the view height the toast's picture was drawn for (its letters: the performance overlay's size) */
static int s_toast_opacity = -1; /* the menu opacity the toast's picture was drawn at */

/* ------------------------------------------------------------ pictures on the renderer */

typedef struct { SDL_Texture *tex; int w, h; } Tex;

/* pixels: SDL_PIXELFORMAT_ARGB8888 (0xAARRGGBB, the machine's) or ABGR8888 (0xAABBGGRR, the runner's pictures) */
static void tex_upload(Tex *t, const uint32_t *px, int w, int h, Uint32 format, int blend) {
    if (!t->tex || t->w != w || t->h != h) {
        if (t->tex) SDL_DestroyTexture(t->tex);
        t->tex = SDL_CreateTexture(s_ren, format, SDL_TEXTUREACCESS_STREAMING, w, h);
        t->w = t->tex ? w : 0, t->h = t->tex ? h : 0;
        if (!t->tex) return;
        SDL_SetTextureBlendMode(t->tex, blend ? SDL_BLENDMODE_BLEND : SDL_BLENDMODE_NONE);
    }
    SDL_UpdateTexture(t->tex, NULL, px, w * 4);
}
static void tex_free(Tex *t) {
    if (t->tex) SDL_DestroyTexture(t->tex);
    t->tex = NULL, t->w = t->h = 0;
}

/* The runner's fixed-size pictures follow the window: uploaded k times as large (each pixel a k x k block, so the 8x8
 * font stays sharp), k as many times as the box they are shown in holds them; the renderer scales the rest of the way
 * (smoothly: from 1.0 to 2.0 times, and under 1.0 in a small window). */
static void tex_upload_scaled(Tex *t, const uint32_t *px, int w, int h, int box_h) {
    static uint32_t *big;
    static size_t big_n;
    int k = h > 0 ? box_h / h : 1;
    k = k < 1 ? 1 : k > 8 ? 8 : k;
    const uint32_t *src = px;
    if (k > 1) {
        const size_t n = (size_t)w * k * h * k;
        if (n > big_n) {
            uint32_t *nb = realloc(big, n * 4);
            if (nb) big = nb, big_n = n;
        }
        if (n <= big_n) {
            for (int y = 0; y < h; y++) {
                uint32_t *row = big + (size_t)y * k * w * k;
                for (int x = 0; x < w; x++)
                    for (int i = 0; i < k; i++) row[x * k + i] = px[(size_t)y * w + x];
                for (int r = 1; r < k; r++) memcpy(row + (size_t)r * w * k, row, (size_t)w * k * 4);
            }
            src = big;
        } else {
            k = 1;
        }
    }
    tex_upload(t, src, w * k, h * k, SDL_PIXELFORMAT_ABGR8888, 1);
    if (t->tex) SDL_SetTextureScaleMode(t->tex, SDL_SCALEMODE_LINEAR);
}

static void out_size(int *w, int *h) {
    if (!s_ren || !SDL_GetCurrentRenderOutputSize(s_ren, w, h)) *w = 640, *h = 480;
    if (*w < 1) *w = 1;
    if (*h < 1) *h = 1;
}

/* Display > Rotate: everything is laid out in the player's view (the window turned back by `turn` quarter turns
 * clockwise) and turned onto the screen when drawn */
static int user_turn(void) { return (M->display_features & RH_MENU_ROTATE) ? rh_cfg.rotate & 3 : 0; }
static void view_size(int *w, int *h) {
    int ow, oh;
    out_size(&ow, &oh);
    if (user_turn() & 1) *w = oh, *h = ow;
    else *w = ow, *h = oh;
}

/* A texture into box (x, y, w, h) of the view */
static void draw_tex(const Tex *t, int x, int y, int w, int h) {
    if (!t->tex || w <= 0 || h <= 0) return;
    int ow, oh;
    out_size(&ow, &oh);
    const int turn = user_turn(), cx = x + w / 2, cy = y + h / 2;
    int sx = cx, sy = cy;
    if (turn == 1) sx = ow - cy, sy = cx;
    else if (turn == 2) sx = ow - cx, sy = oh - cy;
    else if (turn == 3) sx = cy, sy = oh - cx;
    SDL_FRect d = {sx - w / 2, sy - h / 2, w, h};
    if (turn) SDL_RenderTextureRotated(s_ren, t->tex, NULL, &d, 90.0 * turn, NULL, SDL_FLIP_NONE);
    else SDL_RenderTexture(s_ren, t->tex, NULL, &d);
}

/* ------------------------------------------------------------ the game's picture on screen */

static Tex s_game;

/* The picture's shape at 1x (Display > Shape: the monitor's, or square pixels), as the game shows it */
static void display_size(int *w, int *h) {
    M->shape(rh_cfg.aspect, w, h);
    if (*w < 1) *w = 1;
    if (*h < 1) *h = 1;
}

/* The picture's box in the view */
static SDL_Rect game_rect(void) {
    int ow, oh, dw, dh;
    view_size(&ow, &oh);
    display_size(&dw, &dh);
    SDL_Rect r;
    if (rh_cfg.integer_scale) {
        int n = oh / dh;
        while (n > 1 && dw * n > ow) n--;
        if (n < 1) n = 1;
        r.w = dw * n, r.h = dh * n;
        if (r.w > ow) r.w = ow, r.h = ow * dh / dw;
    } else if ((int64_t)ow * dh > (int64_t)oh * dw) {
        r.h = oh, r.w = (int)((int64_t)oh * dw / dh);
    } else {
        r.w = ow, r.h = (int)((int64_t)ow * dh / dw);
    }
    r.x = (ow - r.w) / 2, r.y = (oh - r.h) / 2;
    return r;
}

/* Shader settings > Softness and Persistence: pcenginerecomp's host-only picture effects (presentation_effects.hpp),
 * on the game's frame before it is uploaded — an edge-clamped [1,2,1]/4 blur across each line mixed in by Softness,
 * and the last shown frame kept at Persistence of its brightness wherever it is brighter. The trail starts again
 * after a load, rewind or reset, a change of the picture's size or of these settings, and over fast forward. No
 * machine state is read or changed: save states, rewind pictures and the menu's copy of the game are the machine's. */
static uint32_t *s_fx;      /* the last frame shown, with the effects */
static int s_fx_w, s_fx_h, s_fx_have;
static void effects_forget(void) { s_fx_have = 0; }
static int pct(int v, int hi) { return v < 0 ? 0 : v > hi ? hi : v; }
static const uint32_t *effects_apply(const uint32_t *px, int w, int h) {
    const int soft = pct(rh_cfg.softness, 100), keep = pct(rh_cfg.persistence, 100);
    if (!soft && !keep) {
        s_fx_have = 0;
        return px;
    }
    if (!s_fx || w != s_fx_w || h != s_fx_h) {
        uint32_t *grown = realloc(s_fx, (size_t)w * h * 4);
        if (!grown) return px;
        s_fx = grown, s_fx_w = w, s_fx_h = h, s_fx_have = 0;
    }
    for (int y = 0; y < h; y++) {
        const uint32_t *row = px + (size_t)y * w;
        uint32_t *out = s_fx + (size_t)y * w;
        for (int x = 0; x < w; x++) {
            const uint32_t c = row[x], l = row[x ? x - 1 : x], r = row[x + 1 < w ? x + 1 : x];
            uint32_t res = 0xFF000000u;
            for (int sh = 0; sh < 24; sh += 8) {
                const unsigned v = (c >> sh) & 255, blur = (((l >> sh) & 255) + 2 * v + ((r >> sh) & 255) + 2) / 4;
                unsigned o = (v * (unsigned)(100 - soft) + blur * (unsigned)soft + 50) / 100;
                if (keep && s_fx_have) {
                    const unsigned t = ((out[x] >> sh) & 255) * (unsigned)keep / 100;
                    if (t > o) o = t;
                }
                res |= (uint32_t)o << sh;
            }
            out[x] = res;
        }
    }
    s_fx_have = 1;
    return s_fx;
}

static void game_upload(void) {
    int w = 0, h = 0;
    const uint32_t *px = M->picture(&w, &h);
    if (px && w > 0 && h > 0) tex_upload(&s_game, effects_apply(px, w, h), w, h, SDL_PIXELFORMAT_ARGB8888, 0);
}
/* The frame on screen again, on a new renderer: the effects not run twice over it */
static void game_reshow(void) {
    if (s_fx_have && (rh_cfg.softness > 0 || rh_cfg.persistence > 0))
        tex_upload(&s_game, s_fx, s_fx_w, s_fx_h, SDL_PIXELFORMAT_ARGB8888, 0);
    else game_upload();
}

/* The game (dim: Display > Game dimming, for the menu) in its box over black */
static void draw_game(int dim) {
    SDL_SetRenderDrawColor(s_ren, 0, 0, 0, 255);
    SDL_RenderClear(s_ren);
    if (!s_game.tex) return;
    /* (the shader reconstructs sharp or smooth pixels itself from bilinear samples, as in pcenginerecomp) */
    SDL_SetTextureScaleMode(s_game.tex, s_shader_on ? SDL_SCALEMODE_LINEAR : SDL_SCALEMODE_NEAREST);
    const Uint8 keep = (Uint8)(dim ? 255 - (rh_cfg.dim < 0 ? 0 : rh_cfg.dim > 100 ? 100 : rh_cfg.dim) * 255 / 100 : 255);
    SDL_SetTextureColorMod(s_game.tex, keep, keep, keep); /* (the shader multiplies by it too: dimming still works) */
    const SDL_Rect r = game_rect();
#ifdef RH_GPU_SHADER
    if (s_shader_state) SDL_SetGPURenderState(s_ren, s_shader_state);
#endif
    draw_tex(&s_game, r.x, r.y, r.w, r.h);
#ifdef RH_GPU_SHADER
    if (s_shader_state) SDL_SetGPURenderState(s_ren, NULL);
#endif
    SDL_SetTextureColorMod(s_game.tex, 255, 255, 255);
}

/* The box of the runner's panels (the menu, the browser, rewind): the largest of RH_PANEL_W x RH_PANEL_H's shape the
 * view holds, centred */
static SDL_Rect panel_box(void) {
    int ow, oh;
    view_size(&ow, &oh);
    int w = oh * RH_PANEL_W / RH_PANEL_H, h = oh;
    if (w > ow) w = ow, h = ow * RH_PANEL_H / RH_PANEL_W;
    SDL_Rect r = {(ow - w) / 2, (oh - h) / 2, w, h};
    return r;
}

/* ------------------------------------------------------------ corner messages */

static Tex s_toast_tex, s_hold_tex, s_perf_tex;

static void toast_draw_picture(void) {
    free(s_toast_px);
    s_toast_px = NULL;
    if (!s_toast[0] || !s_ren) return;
    /* The toast (RUNNER_MENUS.md section 1; 2026-12-26, the owner: the performance overlay's font size and rounded
     * corners): drawn at the size it is shown, on the menu's navy at Display > Menu opacity */
    int vw;
    view_size(&vw, &s_toast_vh);
    s_toast_opacity = rh_cfg.opacity;
    rh_ui_toast_opacity(s_toast_opacity);
    rh_ui_notice_size(s_toast, s_toast_vh, &s_toast_w, &s_toast_h);
    s_toast_px = malloc((size_t)s_toast_w * s_toast_h * 4);
    if (!s_toast_px) return;
    rh_ui_notice(s_toast_px, s_toast_w, s_toast_h, s_toast, s_toast_vh);
    tex_upload(&s_toast_tex, s_toast_px, s_toast_w, s_toast_h, SDL_PIXELFORMAT_ABGR8888, 1);
}
static void toast(const char *text) {
    snprintf(s_toast, sizeof s_toast, "%s", text);
    s_toast_until = (SDL_GetTicksNS()/1000000) + 2000;
    toast_draw_picture();
    fprintf(stderr, "[runner] %s\n", text);
    if (s_win) {
        char title[256];
        snprintf(title, sizeof title, "%s - %s", M->title, text);
        SDL_SetWindowTitle(s_win, title);
    }
}
static void toast_update(void) {
    if (s_toast[0] && (SDL_GetTicksNS()/1000000) >= s_toast_until) {
        s_toast[0] = 0;
        free(s_toast_px);
        s_toast_px = NULL;
        if (s_win) SDL_SetWindowTitle(s_win, M->title);
    }
}

/* ------------------------------------------------------------ title screen (F12) */

static uint32_t crc_table[256];
static uint32_t crc32_of(uint32_t crc, const uint8_t *p, size_t n) {
    if (!crc_table[1])
        for (uint32_t i = 0; i < 256; i++) {
            uint32_t c = i;
            for (int k = 0; k < 8; k++) c = c & 1 ? 0xEDB88320u ^ (c >> 1) : c >> 1;
            crc_table[i] = c;
        }
    crc = ~crc;
    while (n--) crc = crc_table[(crc ^ *p++) & 255] ^ (crc >> 8);
    return ~crc;
}
static void put_be32(uint8_t *p, uint32_t v) { p[0] = (uint8_t)(v >> 24), p[1] = (uint8_t)(v >> 16), p[2] = (uint8_t)(v >> 8), p[3] = (uint8_t)v; }
static int png_chunk(FILE *f, const char *type, const uint8_t *data, uint32_t n) {
    uint8_t b[8];
    put_be32(b, n);
    memcpy(b + 4, type, 4);
    uint32_t crc = crc32_of(0, (const uint8_t *)type, 4);
    crc = crc32_of(crc, data, n);
    uint8_t c[4];
    put_be32(c, crc);
    return fwrite(b, 1, 8, f) == 8 && (!n || fwrite(data, 1, n, f) == n) && fwrite(c, 1, 4, f) == 4;
}

/* An RGB PNG of 0xAARRGGBB pixels, its image data in stored (uncompressed) deflate blocks: valid, if larger */
static int write_png(const char *path, const uint32_t *px, int w, int h, int stride) {
    const size_t row = (size_t)w * 3 + 1, raw_n = row * (size_t)h;
    const size_t blocks = (raw_n + 65534) / 65535, z_n = 2 + raw_n + blocks * 5 + 4;
    uint8_t *raw = malloc(raw_n), *z = malloc(z_n);
    int ok = raw && z;
    if (ok) {
        for (int y = 0; y < h; y++) {
            uint8_t *r = raw + (size_t)y * row;
            r[0] = 0;
            for (int x = 0; x < w; x++) {
                const uint32_t p = px[(size_t)y * stride + x];
                r[1 + x * 3] = (uint8_t)(p >> 16), r[2 + x * 3] = (uint8_t)(p >> 8), r[3 + x * 3] = (uint8_t)p;
            }
        }
        size_t at = 0;
        z[at++] = 0x78, z[at++] = 0x01;
        uint32_t a = 1, b = 0;
        for (size_t done = 0; done < raw_n;) {
            const size_t n = raw_n - done > 65535 ? 65535 : raw_n - done;
            z[at++] = done + n == raw_n;
            z[at++] = (uint8_t)n, z[at++] = (uint8_t)(n >> 8), z[at++] = (uint8_t)~n, z[at++] = (uint8_t)(~n >> 8);
            memcpy(z + at, raw + done, n);
            for (size_t i = 0; i < n; i++) a = (a + raw[done + i]) % 65521u, b = (b + a) % 65521u;
            at += n, done += n;
        }
        put_be32(z + at, b << 16 | a);
        at += 4;
        uint8_t ihdr[13] = {0};
        put_be32(ihdr, (uint32_t)w);
        put_be32(ihdr + 4, (uint32_t)h);
        ihdr[8] = 8, ihdr[9] = 2; /* 8-bit RGB */
        FILE *f = fopen(path, "wb");
        ok = f && fwrite("\x89PNG\r\n\x1a\n", 1, 8, f) == 8 && png_chunk(f, "IHDR", ihdr, 13) &&
             png_chunk(f, "IDAT", z, (uint32_t)at) && png_chunk(f, "IEND", NULL, 0);
        if (f) ok = fclose(f) == 0 && ok;
    }
    free(raw);
    free(z);
    return ok;
}

/* The port's own folder: the exe's, or the one above it when the exe is in b\ (or b\Release\) as the drag-and-drop
 * pipeline lays a port out. */
static void port_folder(char *out, size_t cap) {
    snprintf(out, cap, "%s", s_base);
    for (int up = 0; up < 2; up++) {
        size_t n = strlen(out);
        while (n && (out[n - 1] == '/' || out[n - 1] == '\\')) out[--n] = 0;
        char *leaf = out + n;
        while (leaf > out && leaf[-1] != '/' && leaf[-1] != '\\') leaf--;
        if (leaf == out) return;
        const int release = SDL_strcasecmp(leaf, "Release") == 0, b = SDL_strcasecmp(leaf, "b") == 0;
        if (!(release && up == 0) && !b) return;
        leaf[-1] = 0; /* (up a folder) */
        if (b) return;
    }
}

/* F12: the picture as the port's title screen, <port>/.titlescreen/<port's folder name>.png; each press replaces it */
static void save_title_screen(void) {
    char port[1024], dir[1100], path[2200];
    port_folder(port, sizeof port);
    const char *name = port + strlen(port);
    while (name > port && name[-1] != '/' && name[-1] != '\\') name--;
    int ok = 0;
    if (*name) {
        snprintf(dir, sizeof dir, "%s/.titlescreen", port);
        snprintf(path, sizeof path, "%s/%s.png", dir, name);
        make_dir(dir);
        int w = 0, h = 0;
        const uint32_t *px = M->picture(&w, &h);
        ok = px && write_png(path, px, w, h, w);
    }
    toast(ok ? "Title screen saved" : "Title screen: cannot save");
}

/* ------------------------------------------------------------ window */

static void apply_window_size(void) {
    if (!s_win || (SDL_GetWindowFlags(s_win) & SDL_WINDOW_FULLSCREEN)) return;
    int dw, dh;
    display_size(&dw, &dh);
    if (user_turn() & 1) {
        const int t = dw;
        dw = dh, dh = t;
    }
    int w = dw * rh_cfg.window_scale, h = dh * rh_cfg.window_scale;
    SDL_Rect usable;
    const int display = SDL_GetDisplayForWindow(s_win);
    if (display >= 0 && SDL_GetDisplayUsableBounds(display, &usable) && usable.w > 0 && usable.h > 0) {
        const int mw = usable.w * 95 / 100, mh = usable.h * 92 / 100; /* (fitted to the desktop) */
        if (w > mw) h = (int)((int64_t)h * mw / w), w = mw;
        if (h > mh) w = (int)((int64_t)w * mh / h), h = mh;
    }
    SDL_SetWindowSize(s_win, w, h);
    SDL_SetWindowPosition(s_win, SDL_WINDOWPOS_CENTERED_DISPLAY(display < 0 ? 0 : display),
                          SDL_WINDOWPOS_CENTERED_DISPLAY(display < 0 ? 0 : display));
}

static void apply_fullscreen(void) {
    if (!s_win) return;
    if (rh_cfg.fullscreen == 2) { /* exclusive: the desktop's own mode */
        const int display = SDL_GetDisplayForWindow(s_win);
        const SDL_DisplayMode *mode = display > 0 ? SDL_GetDesktopDisplayMode(display) : NULL;
        if (mode) SDL_SetWindowFullscreenMode(s_win, mode);
        SDL_SetWindowFullscreen(s_win, true);
    } else if (rh_cfg.fullscreen == 1) {
        SDL_SetWindowFullscreen(s_win, true);
    } else {
        SDL_SetWindowFullscreen(s_win, false);
        apply_window_size();
    }
}

static void toggle_fullscreen(void) {
    rh_cfg.fullscreen = rh_cfg.fullscreen ? 0 : 1;
    apply_fullscreen();
    settings_save();
}

/* Fullscreen hides the pointer once the mouse has been still for Display > Hide mouse in fullscreen after; any mouse event
 * shows it again. Called with each event, and with NULL once a frame. */
static void cursor_autohide_update(const SDL_Event *ev) {
    static uint64_t moved;
    static int hidden;
    const uint64_t now = (SDL_GetTicksNS()/1000000);
    const int mouse = ev && (ev->type == SDL_EVENT_MOUSE_MOTION || ev->type == SDL_EVENT_MOUSE_BUTTON_DOWN ||
                             ev->type == SDL_EVENT_MOUSE_BUTTON_UP || ev->type == SDL_EVENT_MOUSE_WHEEL);
    const int fullscreen = s_win && (SDL_GetWindowFlags(s_win) & SDL_WINDOW_FULLSCREEN);
    if (mouse || !fullscreen || !moved) moved = now;
    if (ev && !mouse) return;
    const int hide = fullscreen && now - moved >= (uint64_t)(rh_cfg.mouse_hide < 1 ? 1 : rh_cfg.mouse_hide) * 1000;
    if (hide != hidden) {
        if (hide) SDL_HideCursor(); else SDL_ShowCursor();
        hidden = hide;
    }
}

/* ------------------------------------------------------------ sound */

static int s_audio_open;
static double s_speed = 1.0; /* the machine's speed against real time (locked to the display: its rate / the display's) */

static void audio_open(void) {
    s_audio_open = audio_out_open(48000, rh_cfg.latency_ms);
    if (!s_audio_open) fprintf(stderr, "[audio] no sound device: %s\n", SDL_GetError());
}
/* The last frame's sound to the device, at Audio > Volume (none while fast forwarding or with the sound off) */
static void audio_frame(void) {
    static int16_t pcm[8192];
    const size_t n = M->audio ? M->audio(pcm, sizeof pcm / sizeof *pcm) : 0;
    if (!s_audio_open || s_fast_forward) return;
    const int vol = rh_cfg.audio_on ? rh_cfg.volume : 0;
    if (vol < 100)
        for (size_t i = 0; i < n; i++) pcm[i] = (int16_t)(pcm[i] * vol / 100);
    audio_out_push(pcm, n / 2, s_speed);
}
static void audio_apply(void) {} /* (volume and sound on are read each frame) */

/* ------------------------------------------------------------ pacing */

/* VRR: the machine's own rate on a timer with vsync on (the display follows). VSYNC: on a display within 2 % of 1, 2, 3 or
 * 4 times the machine's rate, the display paces it (a frame every n refreshes; the sound's rate follows). Timer: the
  * machine's timer, vsync off. */
static int s_vsync;      /* the renderer waits for the display */
static double s_hz;      /* the display's refresh rate, 0: not known */
static int s_lock;       /* refreshes per machine frame when the display paces it; 0: the timer does */
static int s_lock_count; /* refreshes since the last frame */
static int s_lock_frames;
static double s_lock_sum;
static int s_vsync_failed; /* vsync was seen not to wait: the timer paces for this session */

static double display_refresh(void) {
    if (s_win && (SDL_GetWindowFlags(s_win) & SDL_WINDOW_FULLSCREEN)) {
        const SDL_DisplayMode *mode = SDL_GetWindowFullscreenMode(s_win);
        if (mode && mode->refresh_rate > 0) return mode->refresh_rate;
    }
    const int display = s_win ? SDL_GetDisplayForWindow(s_win) : 0;
    const SDL_DisplayMode *mode = display > 0 ? SDL_GetCurrentDisplayMode(display) : NULL;
    return mode && mode->refresh_rate > 0 ? mode->refresh_rate : 0;
}

static void pacing_update(void) {
    const int want = rh_cfg.pacing != RH_PACE_TIMER && !s_vsync_failed;
    if (want != s_vsync && s_ren) {
        if (!SDL_SetRenderVSync(s_ren, want)) fprintf(stderr, "[pacing] vsync %s: %s\n", want ? "on" : "off", SDL_GetError());
        s_vsync = want;
    }
    const double rate = 1.0 / frame_seconds(), hz = display_refresh();
    s_hz = hz;
    int lock = 0;
    if (rh_cfg.pacing == RH_PACE_VSYNC && s_vsync && hz > 0 && !s_fast_forward) {
        const int n = (int)(hz / rate + 0.5);
        if (n >= 1 && n <= 4 && fabs(hz / n - rate) / rate <= 0.02) lock = n;
    }
    if (lock != s_lock) {
        s_lock_count = s_lock_frames = 0;
        s_lock_sum = 0;
        fprintf(stderr, "[pacing] display %.0f Hz: %s\n", hz, lock ? "the display paces the machine" : "the machine's timer");
    }
    s_lock = lock;
    s_speed = lock ? frame_seconds() * hz / lock : 1.0;
    char text[32];
    if (lock) snprintf(text, sizeof text, "VSYNC %.0f HZ", hz);
    else if (rh_cfg.pacing == RH_PACE_VRR && s_vsync) snprintf(text, sizeof text, "VRR %.2f HZ", rate);
    else snprintf(text, sizeof text, s_vsync ? "TIMER+VSYNC" : "TIMER");
    perf_overlay_set_pacing(text);
}

/* After each present: a locked vsync must wait (else the machine would run as fast as the presents go) */
static void pacing_presented(double interval_ms) {
    if (!s_lock || s_lock_frames >= 120 || interval_ms <= 0) return;
    s_lock_sum += interval_ms;
    if (++s_lock_frames == 120 && s_lock_sum / 120.0 < 1000.0 * frame_seconds() / s_lock * 0.8) {
        fprintf(stderr, "[pacing] vsync does not wait (%.1f ms a refresh): pacing with the timer\n", s_lock_sum / 120.0);
        s_vsync_failed = 1;
        pacing_update();
    }
}

#ifdef _WIN32
static HANDLE s_timer;
static int s_timer_fine;
#endif
/* Windows wakes sleeping threads on its timer tick (15.6 ms unless asked for less): a high-resolution waitable timer
 * where Windows has one (10, 1803 and later), the 1 ms tick asked for besides. */
static void timer_open(int on) {
#ifdef _WIN32
    if (on) {
        timeBeginPeriod(1);
        typedef HANDLE(WINAPI * CreateEx)(LPSECURITY_ATTRIBUTES, LPCWSTR, DWORD, DWORD);
        CreateEx create = (CreateEx)(void *)GetProcAddress(GetModuleHandleW(L"kernel32.dll"), "CreateWaitableTimerExW");
        if (create) s_timer = create(NULL, NULL, 0x00000002 /* HIGH_RESOLUTION */, TIMER_ALL_ACCESS);
        s_timer_fine = s_timer != NULL;
        if (!s_timer) s_timer = CreateWaitableTimerW(NULL, FALSE, NULL);
        fprintf(stderr, "[pacing] %s timer\n", s_timer_fine ? "high-resolution" : "1 ms");
    } else {
        if (s_timer) CloseHandle(s_timer);
        s_timer = NULL;
        timeEndPeriod(1);
    }
#else
    (void)on;
#endif
}

/* Returns at performance counter `target`: sleeps while more than a margin is left, then spins */
static void wait_until(uint64_t target) {
    const double per_ms = (double)SDL_GetPerformanceFrequency() / 1000.0;
    for (;;) {
        const uint64_t now = SDL_GetPerformanceCounter();
        if (now >= target) return;
        const double left = (double)(target - now) / per_ms;
#ifdef _WIN32
        const double margin = s_timer_fine ? 1.0 : 2.0;
        if (left > margin + 0.25) {
            LARGE_INTEGER due;
            due.QuadPart = -(LONGLONG)((left - margin) * 10000.0);
            if (s_timer && SetWaitableTimer(s_timer, &due, 0, NULL, NULL, FALSE)) WaitForSingleObject(s_timer, 50);
            else SDL_Delay((Uint32)(left - margin));
        } else {
            YieldProcessor();
        }
#else
        if (left > 2.25) SDL_Delay((Uint32)(left - 2.0));
#endif
    }
}

/* Kept between a frame's work and its time to be shown, for a frame slower than the last ones */
#define WORK_MARGIN_MS 1.5

static int presenting(void) {
    return s_win && !(SDL_GetWindowFlags(s_win) & (SDL_WINDOW_HIDDEN | SDL_WINDOW_MINIMIZED));
}

/* ------------------------------------------------------------ save states */

static const char *slot_path(int slot) {
    make_dir(exe_relative("states"));
    char name[160];
    snprintf(name, sizeof name, "states/%s_%d.state", M->id, slot);
    return exe_relative(name);
}

static void picture_for_slot(void) {
    int w = 0, h = 0;
    const uint32_t *px = M->picture(&w, &h);
    if (px) rh_states_picture(px, w, w, h);
}

static int save_state_slot(int slot) {
    s_hold_slot = 0;
    picture_for_slot();
    const int ok = M->state_save(slot_path(slot));
    if (ok) rh_states_saved(slot); /* (its picture, for the F7 browser) */
    char text[96];
    snprintf(text, sizeof text, ok ? "Saved slot %d" : "Could not save slot %d", slot);
    toast(text);
    return ok;
}

static int load_state_slot(int slot) {
    s_hold_slot = 0;
    const char *path = slot_path(slot);
    char text[96];
    FILE *f = fopen(path, "rb");
    if (!f) {
        snprintf(text, sizeof text, "Nothing saved in slot %d", slot);
        toast(text);
        return 0;
    }
    fclose(f);
    const int ok = M->state_load(path);
    if (ok) {
        rh_states_forget(); /* (the rewind history is no longer this game's past) */
        audio_out_clear();
        effects_forget();
        game_upload();
    }
    snprintf(text, sizeof text, ok ? "Loaded slot %d" : "Could not load slot %d: another build's state", slot);
    toast(text);
    return ok;
}

static int states_get_slot(void) { return rh_cfg.slot; }
static void states_set_slot(int slot) {
    if (slot >= 1 && slot <= 9) rh_cfg.slot = slot;
}
static void *states_capture(size_t *size) { return M->state_image ? M->state_image(size) : NULL; }
static void states_release(void *image) {
    if (M->state_free) M->state_free(image);
    else free(image);
}
static int states_restore(const void *data, size_t size) {
    const int ok = M->state_apply && M->state_apply(data, size);
    if (ok) {
        audio_out_clear();
        effects_forget();
        game_upload();
    } else {
        toast("Could not rewind");
    }
    return ok;
}

static void states_setup(void) {
    make_dir(exe_relative("states"));
    static const RhStatesHost host = {save_state_slot, load_state_slot, states_capture, states_restore,
                                      states_get_slot, states_set_slot, slot_path, states_release};
    rh_states_init(&host);
    rh_states_rewind(rh_cfg.rewind_on, rh_cfg.rewind_depth, rh_cfg.rewind_interval);
}

/* ------------------------------------------------------------ settings and what the menu asks of the runner */

static void renderer_rebuild(void);
static void shader_uniforms(void);
static void settings_save(void) {
    if (!rh_config_save(exe_relative("settings.ini"))) fprintf(stderr, "[runner] could not save settings.ini\n");
    if (!rh_cheats_save()) fprintf(stderr, "[cheats] could not write the switches to %s\n", rh_cheats_custom_path());
}

void rh_menu_host_apply(int what) {
    switch (what) {
    case RH_APPLY_WINDOW:
        apply_window_size();
        toast_draw_picture();
        break;
    case RH_APPLY_FULLSCREEN: apply_fullscreen(); break;
    case RH_APPLY_PACING:
        s_vsync_failed = 0; /* (another try) */
        pacing_update();
        break;
    case RH_APPLY_AUDIO: audio_apply(); break;
    case RH_APPLY_REWIND: rh_states_rewind(rh_cfg.rewind_on, rh_cfg.rewind_depth, rh_cfg.rewind_interval); break;
    case RH_APPLY_SHADER: renderer_rebuild(); break;
    case RH_APPLY_SHADER_PARAMS: shader_uniforms(); break;
    case RH_APPLY_EFFECTS: /* (the frame on screen again from the machine's, with the new effects) */
        effects_forget();
        game_upload();
        break;
    default: break;
    }
    if (M->settings_changed) M->settings_changed();
}
int rh_menu_host_save(int slot) { return save_state_slot(slot); }
int rh_menu_host_load(int slot) { return load_state_slot(slot); }
void rh_menu_host_reset(void) { /* the machine switched off and on */
    if (M->reset) M->reset();
    rh_states_forget();
    audio_out_clear();
    effects_forget();
    game_upload();
    rh_menu_close();
    toast("Reset");
}
const char *rh_menu_host_key_name(int sc) { return sc > 0 ? SDL_GetScancodeName((SDL_Scancode)sc) : ""; }

/* ------------------------------------------------------------ the mouse, controller navigation, waiting for keys */

/* A mouse event's place in the view (Display > Rotate turned back) and what it did (RH_MOUSE_*); 0 for other events */
static int mouse_at(const SDL_Event *ev, int *what, float *x, float *y) {
    float mx, my;
    if (ev->type == SDL_EVENT_MOUSE_MOTION) mx = ev->motion.x, my = ev->motion.y, *what = RH_MOUSE_MOVE;
    else if (ev->type == SDL_EVENT_MOUSE_BUTTON_DOWN) {
        mx = ev->button.x, my = ev->button.y;
        if (ev->button.button == SDL_BUTTON_LEFT) *what = RH_MOUSE_CLICK;
        else if (ev->button.button == SDL_BUTTON_RIGHT) *what = RH_MOUSE_BACK;
        else return 0;
    } else if (ev->type == SDL_EVENT_MOUSE_WHEEL && ev->wheel.y != 0) {
        SDL_GetMouseState(&mx, &my);
        *what = ev->wheel.y > 0 ? RH_MOUSE_WHEEL_UP : RH_MOUSE_WHEEL_DOWN;
    } else {
        return 0;
    }
    int ww, wh, vw, vh;
    SDL_GetWindowSize(s_win, &ww, &wh);
    view_size(&vw, &vh);
    if (ww < 1 || wh < 1) return 0;
    const float a = (float)mx / (float)ww, b = (float)my / (float)wh; /* (a fraction across the window) */
    float u = a, v = b;
    switch (user_turn()) { /* the view is the screen turned clockwise by `turn` quarter turns */
    case 1: u = b, v = 1.0f - a; break;
    case 2: u = 1.0f - a, v = 1.0f - b; break;
    case 3: u = 1.0f - b, v = a; break;
    default: break;
    }
    *x = u * (float)vw, *y = v * (float)vh;
    return 1;
}
/* ... in the panel's pixels */
static void mouse_in_panel(float x, float y, float *px, float *py) {
    const SDL_Rect b = panel_box();
    *px = b.w > 0 ? (x - (float)b.x) * RH_PANEL_W / (float)b.w : 0;
    *py = b.h > 0 ? (y - (float)b.y) * RH_PANEL_H / (float)b.h : 0;
}

/* Presses from the controllers' held buttons (rh_input_nav): new ones, and the arrows again while held (after 350 ms,
 * every 90 ms). Buttons held when it starts count only once released. */
typedef struct { uint32_t held, dir; uint64_t next; } NavRepeat;
static NavRepeat nav_start(void) {
    NavRepeat n = {rh_input_nav(), 0, 0};
    return n;
}
static uint32_t nav_step(NavRepeat *n) {
    const uint32_t now = rh_input_nav(), arrows = RH_NAV_UP | RH_NAV_DOWN | RH_NAV_LEFT | RH_NAV_RIGHT;
    uint32_t pressed = now & ~n->held;
    n->held = now;
    const uint32_t dir = now & arrows;
    const uint64_t t = (SDL_GetTicksNS()/1000000);
    if (dir != n->dir) n->dir = dir, n->next = t + 350;
    else if (dir && t >= n->next) pressed |= dir, n->next = t + 90;
    return pressed;
}

/* Waits until no key or button that chose something in the menu or a panel is held, so none reaches the game */
static void wait_release(void) {
    static const SDL_Scancode keys[] = {SDL_SCANCODE_RETURN, SDL_SCANCODE_SPACE, SDL_SCANCODE_ESCAPE,
                                        SDL_SCANCODE_BACKSPACE, SDL_SCANCODE_KP_ENTER, SDL_SCANCODE_S,
                                        SDL_SCANCODE_F7, SDL_SCANCODE_F8};
    const uint64_t give_up = (SDL_GetTicksNS()/1000000) + 3000; /* (a key stuck down does not keep the game waiting) */
    while (s_running && (SDL_GetTicksNS()/1000000) < give_up) {
        SDL_PumpEvents();
        const bool *k = SDL_GetKeyboardState(NULL);
        int held = (rh_input_nav() & (RH_NAV_OK | RH_NAV_BACK | RH_NAV_X)) != 0;
        for (size_t i = 0; i < sizeof keys / sizeof *keys; i++) held |= k[keys[i]];
        if (!held) break;
        SDL_Event ev;
        if (SDL_WaitEventTimeout(&ev, 16)) {
            rh_input_event(&ev);
            if (ev.type == SDL_EVENT_QUIT) s_running = 0;
        }
    }
}

/* The machine stopped while the menu or a panel is up (it is not stepped), its sound too */
static void game_pause(int on) {
    if (on) {
        s_hold_slot = 0;
        if (s_audio_open) audio_out_pause(1);
    } else {
        if (s_audio_open) {
            audio_out_clear();
            audio_out_pause(0);
        }
        perf_overlay_reset(); /* (the time away is not a frame) */
    }
}

/* ------------------------------------------------------------ the menu (Esc) */

/* The menu is drawn at the save state browser's size, on a picture of RH_PANEL_W x RH_PANEL_H over the dimmed game
 * shown in the panel's box, so its letters are the browser's; the dimmed game around the box */
static uint32_t s_menu_panel[RH_PANEL_W * RH_PANEL_H], s_menu_under[RH_PANEL_W * RH_PANEL_H];
static Tex s_menu_tex;

static void menu_present(void) {
    const SDL_Rect box = panel_box(), g = game_rect();
    int gw = 0, gh = 0;
    const uint32_t *px = M->picture(&gw, &gh);
    const int dim = rh_cfg.dim < 0 ? 0 : rh_cfg.dim > 100 ? 100 : rh_cfg.dim;
    const unsigned keep = (unsigned)(256 - dim * 256 / 100);
    for (int y = 0; y < RH_PANEL_H; y++) { /* the dimmed game under the box, at the panel's size */
        const int oy = box.y + (int)((int64_t)y * box.h / RH_PANEL_H);
        const int in_y = g.h > 0 && oy >= g.y && oy < g.y + g.h, sy = in_y ? (int)((int64_t)(oy - g.y) * gh / g.h) : 0;
        for (int x = 0; x < RH_PANEL_W; x++) {
            const int ox = box.x + (int)((int64_t)x * box.w / RH_PANEL_W);
            uint32_t out = 0xFF000000u;
            if (px && in_y && g.w > 0 && ox >= g.x && ox < g.x + g.w) {
                const uint32_t p = px[(size_t)sy * gw + (int)((int64_t)(ox - g.x) * gw / g.w)]; /* 0xAARRGGBB */
                out |= (((p & 255) * keep >> 8) << 16) | ((((p >> 8) & 255) * keep >> 8) << 8) |
                       (((p >> 16) & 255) * keep >> 8);
            }
            s_menu_under[(size_t)y * RH_PANEL_W + x] = out;
        }
    }
    const size_t n = (size_t)RH_PANEL_W * RH_PANEL_H;
    memcpy(s_menu_panel, s_menu_under, n * 4);
    rh_menu_draw(s_menu_panel, RH_PANEL_W, RH_PANEL_H);
    const int opacity = rh_cfg.opacity < 0 ? 0 : rh_cfg.opacity > 100 ? 100 : rh_cfg.opacity;
    if (opacity < 100) { /* Display > Menu opacity: the dimmed game shows through */
        const unsigned a = (unsigned)(opacity * 256 / 100), b = 256 - a;
        for (size_t i = 0; i < n; i++) {
            const uint32_t m = s_menu_panel[i], u = s_menu_under[i];
            const uint32_t rb = (((m & 0xFF00FFu) * a + (u & 0xFF00FFu) * b) >> 8) & 0xFF00FFu;
            const uint32_t gr = (((m & 0x00FF00u) * a + (u & 0x00FF00u) * b) >> 8) & 0x00FF00u;
            s_menu_panel[i] = 0xFF000000u | rb | gr;
        }
    }
    tex_upload_scaled(&s_menu_tex, s_menu_panel, RH_PANEL_W, RH_PANEL_H, box.h);
    draw_game(1);
    draw_tex(&s_menu_tex, box.x, box.y, box.w, box.h);
    SDL_RenderPresent(s_ren);
}

/* A key the menu takes as one of its buttons (menu.h kMenu...), or 0 */
static unsigned menu_button_of_key(const SDL_KeyboardEvent *k) {
    switch (k->scancode) {
    case SDL_SCANCODE_UP: return 1;
    case SDL_SCANCODE_DOWN: return 2;
    case SDL_SCANCODE_LEFT: return 4;
    case SDL_SCANCODE_RIGHT: return 8;
    case SDL_SCANCODE_RETURN:
    case SDL_SCANCODE_KP_ENTER:
    case SDL_SCANCODE_SPACE: return k->repeat || (k->mod & SDL_KMOD_ALT) ? 0 : 16;
    case SDL_SCANCODE_ESCAPE:
    case SDL_SCANCODE_BACKSPACE: return k->repeat ? 0 : 32;
    default: return 0;
    }
}
static unsigned menu_buttons_of_nav(uint32_t nav) {
    return (nav & RH_NAV_UP ? 1u : 0) | (nav & RH_NAV_DOWN ? 2u : 0) | (nav & RH_NAV_LEFT ? 4u : 0) |
           (nav & RH_NAV_RIGHT ? 8u : 0) | (nav & RH_NAV_OK ? 16u : 0) | (nav & RH_NAV_BACK ? 32u : 0);
}

/* The menu over the frozen game, until it closes. Returns how (RH_MENU_*). */
static int menu_modal(void) {
    game_pause(1);
    rh_menu_open(M->title);
    NavRepeat nav = nav_start();
    uint64_t quiet_until = 0; /* (just after a binding: the button that made it does not also press a row) */
    int result = RH_MENU_OPEN;
    while (s_running && rh_menu_is_open() && result == RH_MENU_OPEN) {
        SDL_Event ev;
        int got = SDL_WaitEventTimeout(&ev, 16);
        while (got && result == RH_MENU_OPEN) {
            rh_input_event(&ev);
            cursor_autohide_update(&ev);
            int what;
            float x, y;
            if (ev.type == SDL_EVENT_QUIT) {
                s_running = 0;
                break;
            } else if (ev.type == SDL_EVENT_WINDOW_PIXEL_SIZE_CHANGED) {
                toast_draw_picture();
            } else if (rh_menu_binding(NULL, NULL)) {
                if (ev.type == SDL_EVENT_KEY_DOWN && !ev.key.repeat) rh_menu_bind_key((int)ev.key.scancode);
                else if (ev.type == SDL_EVENT_GAMEPAD_BUTTON_DOWN) rh_menu_bind_button(ev.gbutton.button);
                else if (ev.type == SDL_EVENT_GAMEPAD_AXIS_MOTION && (ev.gaxis.value > 20000 || ev.gaxis.value < -20000))
                    rh_menu_bind_axis(ev.gaxis.axis,
                                      ev.gaxis.axis >= SDL_GAMEPAD_AXIS_LEFT_TRIGGER || ev.gaxis.value > 0 ? 1 : -1);
                if (!rh_menu_binding(NULL, NULL)) {
                    nav = nav_start();
                    quiet_until = (SDL_GetTicksNS()/1000000) + 250;
                }
            } else if (ev.type == SDL_EVENT_GAMEPAD_BUTTON_DOWN && rh_cfg.hotkey[RH_HK_MENU].button >= 0 &&
                       ev.gbutton.button == rh_cfg.hotkey[RH_HK_MENU].button) {
                rh_menu_close();
                result = RH_MENU_RESUME;
            } else if (mouse_at(&ev, &what, &x, &y)) {
                float px, py;
                mouse_in_panel(x, y, &px, &py);
                result = rh_menu_mouse(what, px, py);
            } else if (ev.type == SDL_EVENT_KEY_DOWN) {
                const unsigned b = menu_button_of_key(&ev.key);
                if (b) result = rh_menu_buttons(b);
            }
            got = SDL_PollEvent(&ev);
        }
        if (!s_running || result != RH_MENU_OPEN || !rh_menu_is_open()) break;
        const uint32_t pressed = nav_step(&nav);
        if (!rh_menu_binding(NULL, NULL) && (SDL_GetTicksNS()/1000000) >= quiet_until && pressed) {
            const unsigned b = menu_buttons_of_nav(pressed); /* one at a time: Back, Confirm, then the arrows */
            result = rh_menu_buttons(b & 32 ? 32 : b & 16 ? 16 : b & 1 ? 1 : b & 2 ? 2 : b & 4 ? 4 : b & 8);
        }
        if (result != RH_MENU_OPEN || !rh_menu_is_open()) break;
        cursor_autohide_update(NULL);
        menu_present();
    }
    if (rh_menu_is_open()) rh_menu_close();
    if (result == RH_MENU_OPEN) result = RH_MENU_RESUME;
    tex_free(&s_menu_tex);
    settings_save();
    if (result == RH_MENU_QUIT) s_running = 0;
    wait_release();
    game_pause(0);
    return result;
}

/* ------------------------------------------------------------ the save state browser (F7) and rewind (F8) */

static void states_modal(void) {
    game_pause(1);
    const int slot_before = rh_cfg.slot, rewinding = rh_states_view() == RH_VIEW_REWIND;
    int done = 0; /* a slot loaded or the game rewound */
    Tex tex = {0};
    NavRepeat nav = nav_start();
    while (s_running && rh_states_view() != RH_VIEW_NONE) {
        SDL_Event ev;
        int got = SDL_WaitEventTimeout(&ev, 16);
        while (got && rh_states_view() != RH_VIEW_NONE) {
            rh_input_event(&ev);
            cursor_autohide_update(&ev);
            int what;
            float x, y;
            if (ev.type == SDL_EVENT_QUIT) {
                s_running = 0;
                break;
            } else if (mouse_at(&ev, &what, &x, &y)) {
                float px, py;
                mouse_in_panel(x, y, &px, &py);
                done |= rh_states_mouse(what, (int)px, (int)py);
            } else if (ev.type == SDL_EVENT_KEY_DOWN) {
                const int sc = (int)ev.key.scancode, rep = ev.key.repeat;
                if (!rep && (sc == SDL_SCANCODE_ESCAPE || sc == SDL_SCANCODE_BACKSPACE ||
                             (sc > 0 && (sc == rh_cfg.hotkey[RH_HK_STATES].key || sc == rh_cfg.hotkey[RH_HK_REWIND].key))))
                    rh_states_input(RH_IN_BACK);
                else if (sc == SDL_SCANCODE_LEFT) rh_states_input(RH_IN_LEFT);
                else if (sc == SDL_SCANCODE_RIGHT) rh_states_input(RH_IN_RIGHT);
                else if (sc == SDL_SCANCODE_UP) rh_states_input(RH_IN_UP);
                else if (sc == SDL_SCANCODE_DOWN) rh_states_input(RH_IN_DOWN);
                else if (!rep && (sc == SDL_SCANCODE_RETURN || sc == SDL_SCANCODE_SPACE || sc == SDL_SCANCODE_KP_ENTER))
                    done |= rh_states_input(RH_IN_OK);
                else if (!rep && sc == SDL_SCANCODE_S) rh_states_input(RH_IN_SAVE);
            }
            got = SDL_PollEvent(&ev);
        }
        if (!s_running || rh_states_view() == RH_VIEW_NONE) break;
        const uint32_t p = nav_step(&nav);
        if (p & RH_NAV_BACK) rh_states_input(RH_IN_BACK);
        else if (p & RH_NAV_OK) done |= rh_states_input(RH_IN_OK);
        else if (p & RH_NAV_X) rh_states_input(RH_IN_SAVE);
        else if (p & RH_NAV_LEFT) rh_states_input(RH_IN_LEFT);
        else if (p & RH_NAV_RIGHT) rh_states_input(RH_IN_RIGHT);
        else if (p & RH_NAV_UP) rh_states_input(RH_IN_UP);
        else if (p & RH_NAV_DOWN) rh_states_input(RH_IN_DOWN);
        if (rh_states_view() == RH_VIEW_NONE) break;
        cursor_autohide_update(NULL);
        const SDL_Rect b = panel_box();
        tex_upload_scaled(&tex, rh_states_draw(), RH_PANEL_W, RH_PANEL_H, b.h);
        draw_game(0);
        draw_tex(&tex, b.x, b.y, b.w, b.h);
        SDL_RenderPresent(s_ren);
    }
    tex_free(&tex);
    if (done && rewinding) toast("Rewound");
    if (rh_cfg.slot != slot_before) settings_save();
    wait_release();
    game_pause(0);
}

/* ------------------------------------------------------------ holding a key or button to load */

static void hold_begin(int slot, int key) {
    if (s_hold_slot) return;
    if (rh_cfg.load_hold <= 0.01f) {
        load_state_slot(slot);
        return;
    }
    s_hold_slot = slot, s_hold_key = key, s_hold_since = (SDL_GetTicksNS()/1000000);
}

static void hold_update(void) {
    if (!s_hold_slot) return;
    const bool *k = SDL_GetKeyboardState(NULL);
    const int held = s_hold_key >= 0 ? k[s_hold_key] && !(SDL_GetModState() & SDL_KMOD_SHIFT) : rh_input_hotkey_held(RH_HK_LOAD);
    if (!held) {
        s_hold_slot = 0;
        return;
    }
    if ((SDL_GetTicksNS()/1000000) - s_hold_since >= (uint64_t)(rh_cfg.load_hold * 1000.0f)) load_state_slot(s_hold_slot);
}

/* ------------------------------------------------------------ the overlays over the game */

static void draw_overlays(void) {
    int ow, oh;
    view_size(&ow, &oh); /* (the player's view, as draw_tex takes it) */
    int hold_top = oh; /* the hold bar's top while it shows: the toast goes above it */
    if (s_hold_slot) {
        const float done = (float)((SDL_GetTicksNS()/1000000) - s_hold_since) / (rh_cfg.load_hold * 1000.0f);
        rh_ui_toast_opacity(rh_cfg.opacity); /* (a toast: the menu's navy at the menu's opacity) */
        int w, h;
        rh_ui_hold_size(oh, &w, &h);
        rh_ui_hold(s_hold_pixels, oh, s_hold_slot, done);
        tex_upload(&s_hold_tex, s_hold_pixels, w, h, SDL_PIXELFORMAT_ABGR8888, 1);
        /* At its own size, above the bottom of the game picture; a picture narrower than the bar gets a smaller bar */
        const SDL_Rect g = game_rect();
        const float k = w > g.w && g.w > 0 ? (float)g.w / (float)w : 1.0f;
        const int hw = (int)(w * k + 0.5f), hh = (int)(h * k + 0.5f), m = (int)(16 * rh_ui_card_scale(oh) + 0.5f);
        draw_tex(&s_hold_tex, g.x + (g.w - hw) / 2, g.y + g.h - hh - m, hw, hh);
        hold_top = g.y + g.h - hh - m;
    }
    if (rh_cfg.perf_overlay) { /* the card, in Graphics > Overlay corner */
        int w = 0, h = 0;
        perf_overlay_set_opacity(rh_cfg.opacity); /* (Display > Menu opacity, as the menu and the toasts) */
        const uint32_t *px = perf_overlay_draw(oh, &w, &h);
        if (px && w > 0 && h > 0) {
            tex_upload(&s_perf_tex, px, w, h, SDL_PIXELFORMAT_ABGR8888, 1);
            float k = (float)oh / 1080.0f;
            k = k < 0.5f ? 0.5f : k > 3.0f ? 3.0f : k;
            const int m = (int)(16 * k + 0.5f), corner = rh_cfg.perf_corner & 3;
            draw_tex(&s_perf_tex, corner & 1 ? ow - m - w : m, corner & 2 ? oh - m - h : m, w, h);
        }
    }
    if (s_toast_px && (s_toast_opacity != rh_cfg.opacity || s_toast_vh != oh)) toast_draw_picture(); /* (redraw) */
    if (s_toast_px) {
        const int m = oh / 60;
        float k = 1.0f; /* (a long message narrower than the window: smaller) */
        if (s_toast_w * k > ow - 2 * m && s_toast_w > 0) k = (float)(ow - 2 * m) / (float)s_toast_w;
        const int tw = (int)(s_toast_w * k + 0.5f), th = (int)(s_toast_h * k + 0.5f);
        int ty = oh - th - m;
        if (ty + th + m > hold_top) ty = hold_top - th - m; /* (above the hold bar, not over it) */
        if (ty < 0) ty = 0;
        draw_tex(&s_toast_tex, m, ty, tw, th);
    }
}

/* ------------------------------------------------------------ play */

static void toggle_perf_overlay(void) {
    rh_cfg.perf_overlay = !rh_cfg.perf_overlay;
    toast(rh_cfg.perf_overlay ? "Performance overlay on" : "Performance overlay off");
    settings_save();
}

static int is_hotkey(int sc, int hk) { return sc > 0 && sc == rh_cfg.hotkey[hk].key; }

/* Ctrl + an arrow key moves the performance overlay toward that side, keeping its other edge (RUNNER_MENUS.md section
 * 10; owner 2026-12-24). The corners are in the player's view, as the card is placed, so Ctrl+Up is the top the player
 * sees. Off when a player has Ctrl on a game control (that control wins); while Ctrl is down the arrows that move
 * the card are kept from the game, so moving it does not also steer a player. */
static int ctrl_on_a_control(void) {
    for (int n = 0; n < RH_MAX_PLAYERS; n++) {
        const RhPlayer *p = &rh_cfg.player[n];
        if (!(p->device & RH_DEV_KEYBOARD)) continue;
        for (int c = 0; c < RH_NCTRL; c++)
            if (p->key[c] == SDL_SCANCODE_LCTRL || p->key[c] == SDL_SCANCODE_RCTRL) return 1;
    }
    return 0;
}
static int is_arrow_key(int sc) {
    return sc == SDL_SCANCODE_UP || sc == SDL_SCANCODE_DOWN || sc == SDL_SCANCODE_LEFT || sc == SDL_SCANCODE_RIGHT;
}
static int perf_move_keys_on(void) { return (SDL_GetModState() & SDL_KMOD_CTRL) && !ctrl_on_a_control(); }
static void perf_overlay_move(int sc) {
    static const char *const names[4] = {"top left", "top right", "bottom left", "bottom right"};
    int c = rh_cfg.perf_corner & 3; /* (bit 0 right, bit 1 bottom) */
    if (sc == SDL_SCANCODE_LEFT) c &= ~1;
    else if (sc == SDL_SCANCODE_RIGHT) c |= 1;
    else if (sc == SDL_SCANCODE_UP) c &= ~2;
    else if (sc == SDL_SCANCODE_DOWN) c |= 2;
    rh_cfg.perf_corner = c;
    char text[64];
    snprintf(text, sizeof text, "Performance overlay: %s", names[c]);
    toast(text);
    settings_save();
}
/* A player's controls without the arrow keys while they move the card */
static uint32_t without_moving_arrows(int player, uint32_t m) {
    if (!perf_move_keys_on()) return m;
    const RhPlayer *p = &rh_cfg.player[player];
    const bool *keys = SDL_GetKeyboardState(NULL);
    for (int c = 0; c < RH_NCTRL; c++)
        if ((p->device & RH_DEV_KEYBOARD) && is_arrow_key(p->key[c]) && keys[p->key[c]]) m &= ~(1u << c);
    return m;
}


/* While frames are paced, this thread runs above ordinary programs (controller drivers preempt a normal one), where
 * there are cores to spare */
static void frame_priority(int on) {
    if (SDL_GetNumLogicalCPUCores() >= 4) SDL_SetCurrentThreadPriority(on ? SDL_THREAD_PRIORITY_TIME_CRITICAL : SDL_THREAD_PRIORITY_NORMAL);
}

/* Black frames at the machine's rate before its first one: a new swap chain stalls once for 25-50 ms, at about its sixth
 * present, which would hold up the game and run its sound dry. Nothing is sent to the sound device meanwhile. */
#define WARM_UP_FRAMES 20
static void warm_up(void) {
    if (!presenting()) return;
    const uint64_t ticks = (uint64_t)(frame_seconds() * (double)SDL_GetPerformanceFrequency());
    uint64_t next = SDL_GetPerformanceCounter();
    for (int i = 0; i < WARM_UP_FRAMES; i++) {
        SDL_PumpEvents(); /* (kept for the loop; the window answers meanwhile) */
        SDL_SetRenderDrawColor(s_ren, 0, 0, 0, 255);
        SDL_RenderClear(s_ren);
        SDL_RenderPresent(s_ren);
        next += ticks;
        const uint64_t now = SDL_GetPerformanceCounter();
        if (next > now) wait_until(next);
        else next = now;
    }
}

/* The players' controls to the machine and one frame of it */
static void run_frame(void) {
    uint32_t masks[RH_MAX_PLAYERS];
    for (int n = 0; n < RH_MAX_PLAYERS; n++) masks[n] = n < M->players ? without_moving_arrows(n, rh_input_mask(n)) : 0;
    M->frame(masks);
}

int rh_runner_settings(const char *base) {
    snprintf(s_base, sizeof s_base, "%s", base ? base : "");
    rh_config_defaults();
    const int read = rh_config_load(exe_relative("settings.ini"));
    if (!read) fprintf(stderr, "[runner] no settings.ini yet: defaults\n");
    return read;
}
void rh_runner_toast(const char *text) { toast(text); }

/* ------------------------------------------------------------ the renderer and the display shader */

/* The shader's Presentation constants (display.hlsl): what it does, the strengths, then brightness and saturation,
 * as pcenginerecomp's desktop.cpp sets them. Shader: 0 off, 1 sharp, 2 CRT, 3 smooth, 4 LCD, 5 mono, 6 CRT mask */
static void shader_uniforms(void) {
#ifdef RH_GPU_SHADER
    if (!s_shader_state) return;
    const int e = rh_cfg.shader;
    const float u[12] = {(e == 2 || e == 6) ? 1.0f : 0.0f,
                         e == 3 ? 1.0f : 0.0f,
                         e == 4 ? 1.0f : 0.0f,
                         e == 5 ? 1.0f : e == 6 ? 2.0f : 0.0f,
                         pct(rh_cfg.shader_scanline, 100) / 100.0f,
                         pct(rh_cfg.shader_mask, 100) / 100.0f,
                         pct(rh_cfg.shader_grid, 100) / 100.0f,
                         pct(rh_cfg.shader_vignette, 100) / 100.0f,
                         pct(rh_cfg.shader_brightness, 200) / 100.0f,
                         pct(rh_cfg.shader_saturation, 200) / 100.0f,
                         0.0f,
                         0.0f};
    if (!SDL_SetGPURenderStateFragmentUniforms(s_shader_state, 0, u, sizeof u))
        fprintf(stderr, "[runner] display shader: uniforms not set (%s)\n", SDL_GetError());
#endif
}

static void destroy_renderer(void) {
#ifdef RH_GPU_SHADER
    if (s_gpu && s_ren) {
        SDL_FlushRenderer(s_ren);
        SDL_WaitForGPUIdle(s_gpu);
    }
#endif
    tex_free(&s_game), tex_free(&s_toast_tex), tex_free(&s_hold_tex), tex_free(&s_perf_tex), tex_free(&s_menu_tex);
#ifdef RH_GPU_SHADER
    if (s_shader_state) SDL_DestroyGPURenderState(s_shader_state);
    if (s_shader) SDL_ReleaseGPUShader(s_gpu, s_shader);
    s_shader_state = NULL, s_shader = NULL;
#endif
    if (s_ren) SDL_DestroyRenderer(s_ren);
    s_ren = NULL;
#ifdef RH_GPU_SHADER
    if (s_gpu) SDL_DestroyGPUDevice(s_gpu);
    s_gpu = NULL;
#endif
    s_shader_on = 0;
}

/* Family rendering standard: Vulkan first, D3D12 next, SDL's default pick last — never failing to start over a
 * missing GPU API. With a shader chosen, the same order for the SDL_GPU device the shader runs on (SPIR-V for Vulkan,
 * DXIL for Direct3D 12: the same picture); without either, the plain chain and no shader, with a notice. */
static int create_renderer(void) {
    /* Vulkan, then Direct3D 12; before them a renderer asked for by name (--vulkan, --d3d, --opengl: rh_main, or
     * SDL_RENDER_DRIVER). The display shader runs on Vulkan and Direct3D 12 only. */
    const char *kDrivers[4] = {NULL}, *asked = SDL_GetHint(SDL_HINT_RENDER_DRIVER);
    int count = 0;
    if (asked && *asked) kDrivers[count++] = asked;
    else asked = NULL;
    if (!asked || strcmp(asked, "vulkan")) kDrivers[count++] = "vulkan";
    if (!asked || strcmp(asked, "direct3d12")) kDrivers[count++] = "direct3d12";
    const int gpu_wanted = !asked || !strcmp(asked, "vulkan") || !strcmp(asked, "direct3d12");
    s_shader_on = 0;
#ifdef RH_GPU_SHADER
    if (rh_cfg.shader > 0 && gpu_wanted) {
        for (int i = 0; kDrivers[i] && !s_gpu; i++) {
            s_gpu = SDL_CreateGPUDevice(SDL_GPU_SHADERFORMAT_SPIRV | SDL_GPU_SHADERFORMAT_DXIL, false, kDrivers[i]);
            if (!s_gpu) fprintf(stderr, "[runner] display shader: no %s device (%s)\n", kDrivers[i], SDL_GetError());
        }
        if (s_gpu) s_ren = SDL_CreateGPURenderer(s_gpu, s_win);
        if (s_ren) {
            const int spirv = (SDL_GetGPUShaderFormats(s_gpu) & SDL_GPU_SHADERFORMAT_SPIRV) != 0;
            SDL_GPUShaderCreateInfo d;
            SDL_zero(d);
            d.code = (const Uint8 *)(spirv ? (const void *)rh_display_shader_spirv : (const void *)rh_display_shader_dxil);
            d.code_size = spirv ? sizeof rh_display_shader_spirv : sizeof rh_display_shader_dxil;
            d.entrypoint = "main";
            d.format = spirv ? SDL_GPU_SHADERFORMAT_SPIRV : SDL_GPU_SHADERFORMAT_DXIL;
            d.stage = SDL_GPU_SHADERSTAGE_FRAGMENT;
            d.num_samplers = 1;
            d.num_uniform_buffers = 1;
            s_shader = SDL_CreateGPUShader(s_gpu, &d);
            if (s_shader) {
                SDL_GPURenderStateCreateInfo st;
                SDL_zero(st);
                st.fragment_shader = s_shader;
                s_shader_state = SDL_CreateGPURenderState(s_ren, &st);
            }
            if (s_shader_state) s_shader_on = 1, shader_uniforms();
        }
        if (!s_shader_on) {
            if (s_gpu) fprintf(stderr, "[runner] display shader: not made (%s)\n", SDL_GetError());
            fprintf(stderr, "[runner] display shader: neither Vulkan nor Direct3D 12 available; running without the shader\n");
            destroy_renderer();
        }
    }
#endif
    for (int i = 0; !s_ren && kDrivers[i]; i++) {
        s_ren = SDL_CreateRenderer(s_win, kDrivers[i]);
        if (!s_ren) fprintf(stderr, "[runner] desktop renderer: no %s renderer (%s)\n", kDrivers[i], SDL_GetError());
    }
    if (!s_ren) s_ren = SDL_CreateRenderer(s_win, NULL); /* SDL's default pick */
    if (!s_ren) return 0;
    s_vsync = 0;
    if (rh_cfg.pacing != RH_PACE_TIMER && !s_vsync_failed) s_vsync = SDL_SetRenderVSync(s_ren, 1);
    const char *name = SDL_GetRendererName(s_ren);
#ifdef RH_GPU_SHADER
    if (s_shader_on) name = SDL_GetGPUDeviceDriver(s_gpu); /* (the GPU renderer calls itself "gpu") */
#endif
    if (name) perf_overlay_set_backend(name); /* (the perf card's GPU row: the driver actually in use) */
    fprintf(stderr, "[pacing] renderer %s%s, vsync %s\n", name ? name : "?", s_shader_on ? " (display shader)" : "",
            s_vsync ? "on" : "off");
    return 1;
}

/* Graphics > Shader changed: the renderer made again (a shader needs the GPU renderer, the plain picture does not)
 * and the pictures on it uploaded again */
static void renderer_rebuild(void) {
    destroy_renderer();
    if (!create_renderer()) {
        fprintf(stderr, "SDL: no renderer available: %s\n", SDL_GetError());
        s_running = 0;
        return;
    }
    pacing_update();
    game_reshow();
    if (s_toast[0]) toast_draw_picture();
    if (rh_cfg.shader > 0 && !s_shader_on) toast("The shader needs Vulkan or Direct3D 12");
}

int rh_runner_play(const RhMachine *machine, int start_fullscreen) {
    M = machine;
    rh_vulkan_install(); /* (Vulkan with vsync: no frames waiting in line; before SDL loads Vulkan) */
    /* SDL3 reports gamepad buttons by place (as on an Xbox pad), which the settings and PortBox expect —
     * SDL2 needed SDL_HINT_GAMECONTROLLER_USE_BUTTON_LABELS = "0" for this; SDL3 has no such hint */
    if (!SDL_Init(SDL_INIT_VIDEO) || !SDL_Init(SDL_INIT_AUDIO) || !SDL_Init(SDL_INIT_GAMEPAD)) {
        fprintf(stderr, "SDL: init failed: %s\n", SDL_GetError());
        return 3;
    }
    if (start_fullscreen && !rh_cfg.fullscreen) rh_cfg.fullscreen = 1;
    int dw, dh;
    display_size(&dw, &dh);
    s_win = SDL_CreateWindow(M->title, dw * rh_cfg.window_scale, dh * rh_cfg.window_scale,
                             SDL_WINDOW_RESIZABLE | SDL_WINDOW_HIGH_PIXEL_DENSITY | SDL_WINDOW_HIDDEN);
    if (!s_win) {
        fprintf(stderr, "SDL: window failed: %s (wanted %dx%d)\n", SDL_GetError(),
                dw * rh_cfg.window_scale, dh * rh_cfg.window_scale);
        return 3;
    }
    /* SDL3 creates renderers by driver name (no flags); vsync is set separately (create_renderer) */
    if (!create_renderer()) {
        fprintf(stderr, "SDL: no renderer available: %s\n", SDL_GetError());
        return 3;
    }
    apply_window_size();
    if (rh_cfg.fullscreen) apply_fullscreen();
    if (!getenv("RH_NOPRESENT")) SDL_ShowWindow(s_win);
#ifdef _WIN32
    /* SDL_ShowWindow only unhides; it leaves the window behind the one that was up, so a double-click
     * looks like nothing started. Bring it to the front and give it the keyboard. */
    {
        HWND hwnd = (HWND)SDL_GetPointerProperty(SDL_GetWindowProperties(s_win),
                                                  SDL_PROP_WINDOW_WIN32_HWND_POINTER, NULL);
        if (hwnd) {
            HWND fg = GetForegroundWindow();
            DWORD fg_thread = fg ? GetWindowThreadProcessId(fg, NULL) : 0;
            DWORD my_thread = GetCurrentThreadId();
            ShowWindow(hwnd, SW_SHOW);
            SetWindowPos(hwnd, HWND_TOP, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_SHOWWINDOW);
            /* Windows refuses SetForegroundWindow from a thread that never held the foreground, so join
             * the foreground window's input queue first; without this the window shows but keys go elsewhere */
            if (fg_thread && fg_thread != my_thread) AttachThreadInput(my_thread, fg_thread, TRUE);
            SetForegroundWindow(hwnd);
            SetActiveWindow(hwnd);
            SetFocus(hwnd);
            if (fg_thread && fg_thread != my_thread) AttachThreadInput(my_thread, fg_thread, FALSE);
        }
    }
#endif
    game_upload();

    rh_input_open();
    rh_input_game_controls(M->controls);
    rh_menu_controls(M->controls, M->players);
    for (int c = 0; c < RH_NCTRL; c++) rh_menu_control_name(c, M->control_names[c]);
    rh_menu_display(M->display_features, M->shape_name, M->shape_about);
    rh_menu_extras(M->extras, M->nextras);
    audio_open();
    states_setup();
    if (M->cheats) rh_cheats_load(s_base, M->id, M->title, M->cheats);
    timer_open(1);
    frame_priority(1);
    pacing_update();
    warm_up();

    const uint64_t freq = SDL_GetPerformanceFrequency();
    uint64_t frame_ticks = (uint64_t)(frame_seconds() * (double)freq);
    double paced_seconds = frame_seconds(); /* (a machine whose rate moves, as an ST-V changing video mode: paced again) */
    const double tick_ms = 1000.0 / (double)freq;
    uint64_t next = SDL_GetPerformanceCounter(), last_present = 0;
    double work_ms = 0; /* a frame's work, input to picture: its slowest lately */
    int was[RH_NHK] = {0}; /* player 1's controller hotkeys held last frame */
    fprintf(stderr, "[runner] %s (settings: %s)\n", M->title, exe_relative("settings.ini"));
    while (s_running) {
        SDL_Event ev;
        int open_menu = 0, open_view = RH_VIEW_NONE;
        if (frame_seconds() != paced_seconds) {
            paced_seconds = frame_seconds();
            frame_ticks = (uint64_t)(paced_seconds * (double)freq);
            pacing_update();
        }
        /* On the timer, the wait for the frame's time comes before its input is read, all but the time its work takes: the
         * picture then holds the buttons as they were just before it is shown, not a frame earlier */
        const uint64_t t_wait = SDL_GetPerformanceCounter();
        if (!s_lock) {
            next += frame_ticks;
            const uint64_t lead = (uint64_t)((work_ms + WORK_MARGIN_MS) / tick_ms);
            if (t_wait > next + frame_ticks * 4) next = t_wait; /* (behind: no catching up) */
            else if (next > t_wait + lead) wait_until(next - lead);
        }
        const uint64_t t_start = SDL_GetPerformanceCounter();
        while (SDL_PollEvent(&ev)) {
            rh_input_event(&ev);
            cursor_autohide_update(&ev);
            if (ev.type == SDL_EVENT_QUIT) s_running = 0;
            else if (ev.type == SDL_EVENT_WINDOW_PIXEL_SIZE_CHANGED || ev.type == SDL_EVENT_WINDOW_DISPLAY_CHANGED ||
                     ev.type == SDL_EVENT_WINDOW_SHOWN || ev.type == SDL_EVENT_WINDOW_RESTORED) {
                pacing_update();
                if (ev.type == SDL_EVENT_WINDOW_PIXEL_SIZE_CHANGED) toast_draw_picture();
            } else if (ev.type == SDL_EVENT_WINDOW_FOCUS_LOST) {
                s_hold_slot = 0;
            } else if (ev.type == SDL_EVENT_KEY_DOWN && !ev.key.repeat) {
                const int sc = (int)ev.key.scancode;
                const SDL_Keymod mod = SDL_GetModState();
                const int plain = !(mod & (SDL_KMOD_SHIFT | SDL_KMOD_CTRL));
                /* F7 and F8 (unshifted) open the browser and rewind before they are slot keys: Shift+F7 / Shift+F8
                 * still save slots 7 and 8, and holding Ctrl+F7 / Ctrl+F8 loads them */
                if (is_arrow_key(sc) && perf_move_keys_on()) perf_overlay_move(sc); /* Ctrl+arrow: the card's corner */
                else if (plain && is_hotkey(sc, RH_HK_STATES)) open_view = RH_VIEW_SLOTS;
                else if (plain && is_hotkey(sc, RH_HK_REWIND)) open_view = RH_VIEW_REWIND;
                else if (sc >= SDL_SCANCODE_F1 && sc <= SDL_SCANCODE_F9) {
                    const int slot = sc - SDL_SCANCODE_F1 + 1;
                    if (mod & SDL_KMOD_SHIFT) save_state_slot(slot);
                    else hold_begin(slot, sc);
                } else if (sc == SDL_SCANCODE_F10) toggle_perf_overlay();
                else if (sc == SDL_SCANCODE_F12) save_title_screen();
                else if ((sc == SDL_SCANCODE_RETURN && (mod & SDL_KMOD_ALT)) || is_hotkey(sc, RH_HK_FULLSCREEN))
                    toggle_fullscreen();
                else if (is_hotkey(sc, RH_HK_MENU)) open_menu = 1;
                else if (is_hotkey(sc, RH_HK_SAVE)) save_state_slot(rh_cfg.slot);
                else if (is_hotkey(sc, RH_HK_LOAD)) hold_begin(rh_cfg.slot, sc);
            }
        }
        if (!s_running) break;

        /* player 1's controller: the runner's buttons, on their presses */
        int held[RH_NHK], pressed[RH_NHK];
        for (int hk = 0; hk < RH_NHK; hk++) {
            held[hk] = rh_input_hotkey_held(hk);
            pressed[hk] = held[hk] && !was[hk];
            was[hk] = held[hk];
        }
        if (pressed[RH_HK_MENU]) open_menu = 1;
        if (pressed[RH_HK_FULLSCREEN]) toggle_fullscreen();
        if (pressed[RH_HK_STATES]) open_view = RH_VIEW_SLOTS;
        if (pressed[RH_HK_REWIND]) open_view = RH_VIEW_REWIND;
        if (pressed[RH_HK_SAVE]) {
            if (rh_cfg.selector) open_view = RH_VIEW_SLOTS;
            else save_state_slot(rh_cfg.slot);
        }
        if (pressed[RH_HK_LOAD]) {
            if (rh_cfg.selector) open_view = RH_VIEW_SLOTS;
            else hold_begin(rh_cfg.slot, -1);
        }
        hold_update();

        if (open_menu) {
            const int r = menu_modal();
            last_present = 0;
            next = SDL_GetPerformanceCounter();
            pacing_update(); /* (the menu may have changed the window or the pacing) */
            for (int hk = 0; hk < RH_NHK; hk++) was[hk] = 1; /* (a button still down does nothing more) */
            if (r == RH_MENU_STATES) open_view = RH_VIEW_SLOTS;
            else if (r == RH_MENU_REWIND) open_view = RH_VIEW_REWIND;
            else continue;
        }
        if (open_view != RH_VIEW_NONE && s_running) {
            if (rh_states_open(open_view)) {
                states_modal();
                last_present = 0;
                next = SDL_GetPerformanceCounter();
                for (int hk = 0; hk < RH_NHK; hk++) was[hk] = 1;
                continue;
            }
            toast(rh_cfg.rewind_on ? "Nothing to rewind to yet" : "Rewind is off (Esc menu: States)");
        }

        /* fast forward: four machine frames a frame, without sound */
        {
            const bool *keys = SDL_GetKeyboardState(NULL);
            const int k = rh_cfg.hotkey[RH_HK_FF].key;
            const int ff = (k > 0 && k < SDL_SCANCODE_COUNT && keys[k]) || held[RH_HK_FF];
            if (ff != s_fast_forward) {
                s_fast_forward = ff;
                if (!ff && s_audio_open) audio_out_clear();
                pacing_update(); /* (the display does not pace a fast-forwarded machine) */
            }
        }

        /* the machine: a frame (four in fast forward), or none between the refreshes the display paces it by */
        int runs = 0;
        const uint64_t t_events = SDL_GetPerformanceCounter();
        uint64_t audio_ticks = 0;
        if (!s_lock || ++s_lock_count >= s_lock) {
            s_lock_count = 0;
            runs = s_fast_forward ? 4 : 1;
            for (int n = 0; n < runs; n++) {
                rh_input_tick();
                rh_cheats_frame(rh_cfg.cheats_on);
                run_frame();
                const uint64_t a0 = SDL_GetPerformanceCounter();
                audio_frame();
                audio_ticks += SDL_GetPerformanceCounter() - a0;
                /* rewind: a snapshot (and its picture) every `interval` frames */
                int pw = 0, ph = 0;
                const uint32_t *px = rh_states_due() ? M->picture(&pw, &ph) : NULL;
                if (px) rh_states_frame(px, pw, pw, ph);
                else rh_states_frame(NULL, 0, 0, 0);
            }
            if (runs > 1) effects_forget(); /* (fast forward: frames not shown, so no trail across them) */
            game_upload();
        }
        const uint64_t t_emulate = SDL_GetPerformanceCounter();
        cursor_autohide_update(NULL);
        toast_update();
        const uint64_t t_host = SDL_GetPerformanceCounter();

        if (runs) {
            double ms = (double)(t_host - t_start) * tick_ms;
            if (ms > paced_seconds * 1000.0) ms = paced_seconds * 1000.0; /* (a state saved, say: soon forgotten) */
            work_ms = ms > work_ms ? ms : work_ms - (work_ms - ms) * 0.01;
            rh_vulkan_pace(work_ms, paced_seconds * 1000.0, s_hz > 0 ? 1000.0 / s_hz : 0, s_lock);
        }

        /* Locked to vsync, presenting waits for the display. Otherwise wait out what is left of the frame's time */
        if (!s_lock) wait_until(next);
        const uint64_t t_present = SDL_GetPerformanceCounter();
        if (presenting()) {
            draw_game(0);
            draw_overlays();
            SDL_RenderPresent(s_ren);
        } else if (s_lock) {
            SDL_Delay(4); /* (no refreshes to wait for) */
            s_lock_count = s_lock;
        }
        const uint64_t t_end = SDL_GetPerformanceCounter();
        if (runs) {
            const double stages[PERF_STAGE_COUNT] = {
                (double)(t_events - t_start) * tick_ms,      (double)(t_emulate - t_events - audio_ticks) * tick_ms,
                (double)audio_ticks * tick_ms,               (double)(t_host - t_emulate) * tick_ms,
                (double)(t_present - t_host + t_start - t_wait) * tick_ms,      (double)(t_end - t_present) * tick_ms};
            perf_overlay_stages(stages, s_audio_open ? audio_out_buffered_ms() : 0, s_audio_open ? audio_out_underruns() : 0);
            if (M->execution) {
                uint64_t native = 0, interpreted = 0;
                M->execution(&native, &interpreted);
                perf_overlay_execution(native, interpreted);
            }
            perf_overlay_presented((uint64_t)((double)t_end * 1e9 / (double)freq), runs, 1.0 / frame_seconds());
        }
        pacing_presented(last_present ? (double)(t_end - last_present) * tick_ms : 0);
        last_present = t_end;
    }
    perf_overlay_summary();
    frame_priority(0);
    timer_open(0);
    settings_save();
    rh_states_shutdown();
    if (s_audio_open) audio_out_close();
    rh_input_close();
    destroy_renderer();
    free(s_fx);
    s_fx = NULL;
    SDL_DestroyWindow(s_win);
    return 0;
}
