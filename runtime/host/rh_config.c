/* rh_config.c - settings.ini (rh_config.h). Part of the recomp host; GPL-3.0-or-later. */
#include "rh_config.h"

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

RhConfig rh_cfg;
static RhExtraRead extra_read;
static RhExtraWrite extra_write, extra_video;
void rh_config_set_extra(RhExtraRead read, RhExtraWrite write) { extra_read = read, extra_write = write; }
void rh_config_set_extra_video(RhExtraWrite write) { extra_video = write; }

static const char *const control_names[RH_NCTRL] = {"B1", "B2", "B3",   "B4",    "B5",   "B6",
                                                     "Start", "Coin", "Up", "Down", "Left", "Right",
                                                     "Test", "Service", "X1", "X2", "X3", "X4"};
static void (*port_defaults)(int player, RhPlayer *p);
void rh_config_set_player_defaults(void (*fn)(int player, RhPlayer *p)) { port_defaults = fn; }
const char *rh_control_name(int c) { return c >= 0 && c < RH_NCTRL ? control_names[c] : "?"; }
static char aliases[RH_NCTRL][16];
void rh_config_alias(int c, const char *name) {
    if (c >= 0 && c < RH_NCTRL) snprintf(aliases[c], sizeof aliases[c], "%s", name ? name : "");
}
static int same_name(const char *a, const char *b) { /* (any case) */
    while (*a && tolower((unsigned char)*a) == tolower((unsigned char)*b)) a++, b++;
    return !*a && !*b;
}
static int control_of(const char *name) {
    for (int c = 0; c < RH_NCTRL; c++)
        if (!strcmp(name, control_names[c])) return c;
    for (int c = 0; c < RH_NCTRL; c++)
        if (same_name(name, control_names[c])) return c;
    for (int c = 0; c < RH_NCTRL; c++)
        if (aliases[c][0] && same_name(name, aliases[c])) return c;
    return -1;
}

/* SDL scancodes and gamepad numbers, as plain numbers (the same in SDL2 and SDL3) */
enum {
    SC_A = 4, SC_D = 7, SC_E = 8, SC_F = 9, SC_R = 21, SC_S = 22, SC_T = 23, SC_5 = 34, SC_6 = 35, SC_ENTER = 40,
    SC_ESC = 41, SC_TAB = 43, SC_F7 = 64, SC_F8 = 65, SC_F11 = 68, SC_INSERT = 73, SC_HOME = 74, SC_RIGHT = 79,
    SC_LEFT = 80, SC_DOWN = 81, SC_UP = 82, SC_KP_ENTER = 88, SC_KP_1 = 89, SC_KP_2 = 90, SC_KP_3 = 91, SC_KP_4 = 92,
    SC_KP_6 = 94, SC_KP_7 = 95, SC_KP_8 = 96, SC_KP_9 = 97, SC_KP_0 = 98, SC_KP_DOT = 99,
    SC_3 = 32, SC_4 = 33, SC_7 = 36, SC_8 = 37, SC_U = 24, SC_O = 18, SC_N = 17, SC_I = 12, SC_K = 14, SC_J = 13,
    SC_L = 15, SC_C = 6, SC_X = 27, SC_9 = 38, SC_G = 10, SC_B = 5, SC_V = 25, SC_H = 11,
};
enum { GP_A, GP_B, GP_X, GP_Y, GP_BACK, GP_GUIDE, GP_START, GP_LS, GP_RS, GP_LB, GP_RB, GP_UP, GP_DOWN, GP_LEFT, GP_RIGHT };

RhPlayer rh_config_default_player(int n) {
    static const int keys[RH_MAX_PLAYERS][RH_NCTRL] = {
        /* B1..B6, Start, Coin, Up, Down, Left, Right, Test, Service (X1-X4: none; a port's own defaults give them) */
        {SC_S, SC_D, SC_F, SC_E, SC_R, SC_T, SC_ENTER, SC_5, SC_UP, SC_DOWN, SC_LEFT, SC_RIGHT, SC_INSERT, SC_HOME},
        {SC_KP_7, SC_KP_9, SC_KP_1, SC_KP_3, SC_KP_0, SC_KP_DOT, SC_KP_ENTER, SC_6, SC_KP_8, SC_KP_2, SC_KP_4, SC_KP_6, 0, 0},
        {SC_U, SC_O, SC_N, 0, 0, 0, SC_3, SC_7, SC_I, SC_K, SC_J, SC_L, 0, 0},
        {SC_C, SC_X, SC_9, 0, 0, 0, SC_4, SC_8, SC_G, SC_B, SC_V, SC_H, 0, 0},
    };
    static const int pad[RH_NCTRL] = {GP_A,  GP_B,    GP_X,    GP_Y,     GP_LB, GP_RB, GP_START,
                                      GP_BACK, GP_UP, GP_DOWN, GP_LEFT, GP_RIGHT, -1,  -1, -1, -1, -1, -1};
    RhPlayer p;
    memset(&p, 0, sizeof p);
    if (n < 0 || n >= RH_MAX_PLAYERS) n = 0;
    p.device = RH_DEV_KEYBOARD | RH_DEV_PAD;
    p.deadzone = 25;
    for (int c = 0; c < RH_NCTRL; c++) {
        p.key[c] = keys[n][c];
        if (pad[c] >= 0) p.pad[c] = (RhPad){RH_PAD_BUTTON, pad[c], 0};
    }
    if (port_defaults) port_defaults(n, &p);
    return p;
}

void rh_config_defaults(void) {
    RhConfig *c = &rh_cfg;
    memset(c, 0, sizeof *c);
    c->window_scale = 2;
    c->audio_on = 1;
    c->volume = 100;
    c->latency_ms = 48;
    c->pacing = RH_PACE_VRR;
    c->shader = 0; /* (pcenginerecomp's defaults: the presets as first made; a strength of 0 turns its effect off) */
    c->shader_scanline = 24, c->shader_mask = 22, c->shader_grid = 26, c->shader_vignette = 8;
    c->shader_brightness = 100, c->shader_saturation = 100, c->softness = 0, c->persistence = 0;
    c->dim = 60;
    c->opacity = 75; /* owner 2026-12-23: 75 in all menus (100 was RUNNER_MENUS.md's; 90 before) */
    c->mouse_hide = 8;
    c->slot = 1;
    c->pad_shortcuts = 1;
    c->load_hold = 1.5f;
    c->rewind_depth = 10;
    c->rewind_interval = 60;
    for (int i = 0; i < 6; i++) c->rapid_rate[i] = 10;
    for (int h = 0; h < RH_NHK; h++) c->hotkey[h] = (RhHotkey){0, RH_BTN_NONE};
    c->hotkey[RH_HK_MENU] = (RhHotkey){SC_ESC, GP_GUIDE};
    c->hotkey[RH_HK_FF] = (RhHotkey){SC_TAB, RH_BTN_CLASSIC};
    c->hotkey[RH_HK_FULLSCREEN] = (RhHotkey){SC_F11, RH_BTN_NONE};
    c->hotkey[RH_HK_STATES] = (RhHotkey){SC_F7, RH_BTN_CLASSIC};
    c->hotkey[RH_HK_REWIND] = (RhHotkey){SC_F8, RH_BTN_CLASSIC};
    c->hotkey[RH_HK_SAVE].button = c->hotkey[RH_HK_LOAD].button = RH_BTN_CLASSIC;
    for (int n = 0; n < RH_MAX_PLAYERS; n++) c->player[n] = rh_config_default_player(n);
}

/* ---- reading -------------------------------------------------------------------------------------------- */

static int clampi(int v, int lo, int hi) { return v < lo ? lo : v > hi ? hi : v; }

static char *strip(char *s) {
    while (*s && isspace((unsigned char)*s)) s++;
    size_t n = strlen(s);
    while (n && isspace((unsigned char)s[n - 1])) s[--n] = 0;
    return s;
}

static int button_value(const char *v) {
    if (!strcmp(v, "original") || !strcmp(v, "classic")) return RH_BTN_CLASSIC;
    if (!strcmp(v, "none") || !*v) return RH_BTN_NONE;
    int b = atoi(v);
    return b >= 0 ? b : RH_BTN_NONE;
}

static RhPad pad_value(const char *v) {
    RhPad p = {RH_PAD_NONE, 0, 0};
    if (!strncmp(v, "button:", 7)) p = (RhPad){RH_PAD_BUTTON, atoi(v + 7), 0};
    else if (!strncmp(v, "axis:", 5)) {
        const char *last = strrchr(v, ':');
        p = (RhPad){RH_PAD_AXIS, atoi(v + 5), last && last[1] == '-' ? -1 : 1};
    }
    return p;
}

/* [controller.states] keys of the hotkeys: the key's scancode and the button */
static const struct { const char *key, *button; int hk; } hotkey_keys[] = {
    {"menu_key", "menu", RH_HK_MENU},       {"save_key", "save", RH_HK_SAVE},       {"load_key", "load", RH_HK_LOAD},
    {"ff_key", "ff", RH_HK_FF},             {"fullscreen_key", "fullscreen", RH_HK_FULLSCREEN},
    {"states_key", "states", RH_HK_STATES}, {"rewind_key", "rewind", RH_HK_REWIND},
};

static void read_value(const char *sec, const char *k, const char *v) {
    RhConfig *c = &rh_cfg;
    const int n = atoi(v);
    if (!strcmp(sec, "video")) {
        if (!strcmp(k, "window_scale")) c->window_scale = clampi(n, 1, 8);
        else if (!strcmp(k, "fullscreen")) c->fullscreen = clampi(n, 0, 2);
        else if (!strcmp(k, "linear_filter")) c->linear_filter = n != 0;
        else if (!strcmp(k, "integer_scale")) c->integer_scale = n != 0;
        else if (!strcmp(k, "rotate")) c->rotate = clampi(n, 0, 3);
        else if (!strcmp(k, "aspect")) c->aspect = clampi(n, 0, 1);
        else if (!strcmp(k, "perf_overlay")) c->perf_overlay = n != 0;
        else if (!strcmp(k, "perf_overlay_position")) c->perf_corner = clampi(n, 0, 3);
        else if (!strcmp(k, "shader")) c->shader = clampi(n, 0, 6);
        else if (!strcmp(k, "shader_scanline")) c->shader_scanline = clampi(n, 0, 100);
        else if (!strcmp(k, "shader_mask")) c->shader_mask = clampi(n, 0, 100);
        else if (!strcmp(k, "shader_grid")) c->shader_grid = clampi(n, 0, 100);
        else if (!strcmp(k, "shader_vignette")) c->shader_vignette = clampi(n, 0, 100);
        else if (!strcmp(k, "shader_brightness")) c->shader_brightness = clampi(n, 0, 200);
        else if (!strcmp(k, "shader_saturation")) c->shader_saturation = clampi(n, 0, 200);
        else if (!strcmp(k, "softness")) c->softness = clampi(n, 0, 100);
        else if (!strcmp(k, "persistence")) c->persistence = clampi(n, 0, 100);
        else if (!strcmp(k, "pacing_mode"))
            c->pacing = !strcmp(v, "vsync") ? RH_PACE_VSYNC : !strcmp(v, "timer") ? RH_PACE_TIMER : RH_PACE_VRR;
        else if (!strcmp(k, "vsync") && !n) c->pacing = RH_PACE_TIMER; /* (older files) */
        else if (extra_read) extra_read(sec, k, v); /* (a key of the port's own) */
    } else if (!strcmp(sec, "audio")) {
        if (!strcmp(k, "enabled")) c->audio_on = n != 0;
        else if (!strcmp(k, "volume")) c->volume = clampi(n, 0, 100);
        else if (!strcmp(k, "latency_ms")) c->latency_ms = clampi(n, 20, 250);
    } else if (!strcmp(sec, "menu")) {
        if (!strcmp(k, "dim")) c->dim = clampi(n, 0, 100);
        else if (!strcmp(k, "opacity")) c->opacity = clampi(n, 30, 100);
        else if (!strcmp(k, "cheats")) c->cheats_on = n != 0;
        else if (!strcmp(k, "mouse_hide")) c->mouse_hide = clampi(n, 1, 10);
    } else if (!strcmp(sec, "controller.states")) {
        if (!strcmp(k, "enabled")) c->pad_shortcuts = n != 0;
        else if (!strcmp(k, "activation")) c->selector = !strcmp(v, "selector");
        else if (!strcmp(k, "slot")) c->slot = clampi(n, 1, 9);
        else if (!strcmp(k, "load_hold")) {
            double s = atof(v);
            c->load_hold = (float)(s < 0 ? 0 : s > 10 ? 10 : s);
        } else
            for (size_t i = 0; i < sizeof hotkey_keys / sizeof *hotkey_keys; i++) {
                if (!strcmp(k, hotkey_keys[i].key)) c->hotkey[hotkey_keys[i].hk].key = n > 0 ? n : 0;
                if (!strcmp(k, hotkey_keys[i].button)) c->hotkey[hotkey_keys[i].hk].button = button_value(v);
            }
        if (c->hotkey[RH_HK_MENU].key <= 0) c->hotkey[RH_HK_MENU].key = SC_ESC; /* (the menu stays reachable) */
    } else if (!strcmp(sec, "rewind")) {
        if (!strcmp(k, "enabled")) c->rewind_on = n != 0;
        else if (!strcmp(k, "depth")) c->rewind_depth = clampi(n, 4, 240);
        else if (!strcmp(k, "interval")) c->rewind_interval = clampi(n, 1, 300); /* (the menu offers up to 5 s) */
    } else if (!strcmp(sec, "rapid_fire")) {
        int b = control_of(k);
        if (b >= RH_B1 && b <= RH_B6) c->rapid_rate[b] = clampi(n, 1, 30);
    } else if (!strncmp(sec, "input.p", 7) && sec[7] >= '1' && sec[7] < '1' + RH_MAX_PLAYERS && !sec[8]) {
        RhPlayer *p = &c->player[sec[7] - '1'];
        if (!strcmp(k, "device")) p->device = clampi(n, 0, 3);
        else if (!strcmp(k, "deadzone")) p->deadzone = clampi(n, 0, 90);
        else {
            const char *dot = strchr(k, '.');
            int b = dot ? control_of(dot + 1) : -1;
            if (b < 0) return;
            if (!strncmp(k, "key.", 4)) p->key[b] = n > 0 ? n : 0;
            else if (!strncmp(k, "pad.", 4)) p->pad[b] = pad_value(v);
            else if (!strncmp(k, "rapid.", 6) && b <= RH_B6) p->rapid[b] = n != 0;
        }
    } else if (extra_read) {
        extra_read(sec, k, v);
    }
}

int rh_config_load(const char *path) {
    FILE *f = fopen(path, "rb");
    if (!f) return 0;
    char line[600], section[64] = "";
    while (fgets(line, sizeof line, f)) {
        char *s = strip(line);
        if (!*s || *s == '#' || *s == ';') continue;
        if (*s == '[') {
            char *e = strchr(s, ']');
            if (e) {
                *e = 0;
                snprintf(section, sizeof section, "%s", s + 1);
            }
            continue;
        }
        char *eq = strchr(s, '=');
        if (!eq) continue;
        *eq = 0;
        char *v = eq + 1, *semi = strchr(v, ';'); /* a comment after the value */
        if (semi) *semi = 0;
        read_value(section, strip(s), strip(v));
    }
    fclose(f);
    return 1;
}

/* ---- writing -------------------------------------------------------------------------------------------- */

static void put_button(FILE *f, const char *key, int b) {
    if (b == RH_BTN_CLASSIC) fprintf(f, "%s = original\n", key);
    else if (b < 0) fprintf(f, "%s = none\n", key);
    else fprintf(f, "%s = %d\n", key, b);
}

int rh_config_save(const char *path) {
    FILE *f = fopen(path, "wb");
    if (!f) return 0;
    const RhConfig *c = &rh_cfg;
    static const char *const pace[] = {"vrr", "vsync", "timer"};
    fprintf(f, "; Settings of this port, written when its menu closes and when it quits (edit them with the game closed).\n"
               "; Keys are SDL scancodes; controller buttons are SDL gamepad numbers: 0 A (bottom), 1 B (right), 2 X (left),\n"
               "; 3 Y (top), 4 Back, 5 Guide, 6 Start, 7 L3, 8 R3, 9 LB, 10 RB, 11-14 d-pad up, down, left, right.\n\n");
    fprintf(f, "[video]\nwindow_scale = %d\nfullscreen = %d ; 0 window, 1 borderless, 2 exclusive\nlinear_filter = %d\n"
               "integer_scale = %d\naspect = %d ; 0 the monitor's shape, 1 square pixels\n"
               "rotate = %d ; quarter turns clockwise, for a monitor on its side\nperf_overlay = %d\n"
               "perf_overlay_position = %d ; 0 top left, 1 top right, 2 bottom left, 3 bottom right\n"
               "pacing_mode = %s ; vrr, vsync or timer\n",
            c->window_scale, c->fullscreen, c->linear_filter, c->integer_scale, c->aspect, c->rotate, c->perf_overlay,
            c->perf_corner, pace[c->pacing < 0 || c->pacing > 2 ? 0 : c->pacing]);
    fprintf(f, "shader = %d ; 0 off, 1 sharp, 2 CRT, 3 smooth, 4 LCD, 5 mono, 6 CRT mask\n"
               "shader_scanline = %d\nshader_mask = %d\nshader_grid = %d\nshader_vignette = %d\n"
               "shader_brightness = %d\nshader_saturation = %d\nsoftness = %d\npersistence = %d\n",
            c->shader, c->shader_scanline, c->shader_mask, c->shader_grid, c->shader_vignette, c->shader_brightness,
            c->shader_saturation, c->softness, c->persistence);
    if (extra_video) extra_video(f);
    fprintf(f, "\n");
    fprintf(f, "[audio]\nenabled = %d\nvolume = %d\nlatency_ms = %d\n\n", c->audio_on, c->volume, c->latency_ms);
    fprintf(f, "[menu]\ndim = %d\nopacity = %d\ncheats = %d\nmouse_hide = %d\n\n", c->dim, c->opacity, c->cheats_on,
            c->mouse_hide);
    fprintf(f, "[controller.states]\n; buttons: a number, none, or original (LB save, hold RB load, Back+RB browser,\n"
               "; Back+R3 rewind, Back fast forward; each only where the game leaves the button free)\n"
               "enabled = %d ; player 1's controller buttons for states\nactivation = %s ; direct, or selector: they open the browser\n"
               "slot = %d\nload_hold = %.2f ; seconds\n",
            c->pad_shortcuts, c->selector ? "selector" : "direct", c->slot, c->load_hold);
    for (size_t i = 0; i < sizeof hotkey_keys / sizeof *hotkey_keys; i++) {
        fprintf(f, "%s = %d\n", hotkey_keys[i].key, c->hotkey[hotkey_keys[i].hk].key);
        put_button(f, hotkey_keys[i].button, c->hotkey[hotkey_keys[i].hk].button);
    }
    fprintf(f, "\n[rewind]\n; snapshots kept and frames between them\nenabled = %d\ndepth = %d\ninterval = %d\n\n",
            c->rewind_on, c->rewind_depth, c->rewind_interval);
    fprintf(f, "[rapid_fire]\n; presses per second\n");
    for (int b = 0; b < 6; b++) fprintf(f, "%s = %d\n", control_names[b], c->rapid_rate[b]);
    fprintf(f, "\n");
    for (int n = 0; n < RH_MAX_PLAYERS; n++) {
        const RhPlayer *p = &c->player[n];
        fprintf(f, "[input.p%d]\ndevice = %d ; 0 none, 1 keyboard, 2 controller, 3 both\ndeadzone = %d\n", n + 1,
                p->device, p->deadzone);
        for (int b = 0; b < RH_NCTRL; b++) fprintf(f, "key.%s = %d\n", control_names[b], p->key[b]);
        for (int b = 0; b < RH_NCTRL; b++) {
            if (p->pad[b].kind == RH_PAD_BUTTON) fprintf(f, "pad.%s = button:%d\n", control_names[b], p->pad[b].code);
            else if (p->pad[b].kind == RH_PAD_AXIS)
                fprintf(f, "pad.%s = axis:%d:%c\n", control_names[b], p->pad[b].code, p->pad[b].dir < 0 ? '-' : '+');
            else fprintf(f, "pad.%s = none\n", control_names[b]);
        }
        for (int b = 0; b < 6; b++)
            if (p->rapid[b]) fprintf(f, "rapid.%s = 1\n", control_names[b]);
        fprintf(f, "\n");
    }
    if (extra_write) extra_write(f);
    int ok = !ferror(f);
    return (fclose(f) == 0) && ok;
}
