/* rh_config.h - a port's settings: what settings.ini beside the program holds.
 *
 * Part of the recomp host ("rh_*"), written for taitox2-recomp-fork as the runner modules of the C:\agent
 * recomp ports. License: GPL-3.0-or-later (this fork's).
 *
 * settings.ini keeps the sections and keys the family's ports have always written ([video], [audio], [menu],
 * [controller.states], [rewind], [rapid_fire], [input.p1] ...), so an existing file is read as it is. A section this
 * module does not know (a board's [dips], say) is handed to the port through rh_config_set_extra and written back by
 * it. Key codes are SDL scancodes and controller buttons and axes are SDL gamepad numbers (the same in SDL2 and SDL3). */
#ifndef RH_CONFIG_H
#define RH_CONFIG_H

#include <stdio.h>

#ifdef __cplusplus
extern "C" {
#endif

/* The controls of a cabinet's player, in this order everywhere (masks: bit n = control n). X1-X4 are the port's
 * combination buttons (one input pressing several of the game's buttons, as a fighting game's A+C), named and given
 * their buttons by the port; settings.ini calls them X1-X4. */
enum {
    RH_B1, RH_B2, RH_B3, RH_B4, RH_B5, RH_B6, RH_START, RH_COIN,
    RH_UP, RH_DOWN, RH_LEFT, RH_RIGHT, RH_TEST, RH_SERVICE,
    RH_X1, RH_X2, RH_X3, RH_X4,
    RH_NCTRL
};
enum { RH_MAX_PLAYERS = 4 };

/* A controller input bound to a control: a button, or one way of an axis. */
enum { RH_PAD_NONE, RH_PAD_BUTTON, RH_PAD_AXIS };
typedef struct { int kind, code, dir; } RhPad;

/* What a player plays with */
enum { RH_DEV_KEYBOARD = 1, RH_DEV_PAD = 2 };

typedef struct {
    int device;          /* RH_DEV_* bits: 0 none, 1 keyboard, 2 controller, 3 both */
    int deadzone;        /* percent */
    int key[RH_NCTRL];   /* scancode, 0 = none */
    RhPad pad[RH_NCTRL];
    unsigned char rapid[RH_NCTRL]; /* buttons 1-6: repeat while held */
} RhPlayer;

/* The runner's own keys and player 1's controller buttons for them. A button is a gamepad button number, RH_BTN_NONE,
 * or RH_BTN_CLASSIC: the family's classic shortcut (save LB, load hold RB, browser Back+RB, rewind Back+R3, fast
 * forward Back), honoured only where the game's controls leave those buttons free. */
enum { RH_HK_MENU, RH_HK_SAVE, RH_HK_LOAD, RH_HK_FF, RH_HK_FULLSCREEN, RH_HK_STATES, RH_HK_REWIND, RH_NHK };
enum { RH_BTN_NONE = -1, RH_BTN_CLASSIC = -2 };
typedef struct { int key, button; } RhHotkey;

enum { RH_PACE_VRR, RH_PACE_VSYNC, RH_PACE_TIMER };

typedef struct {
    /* [video] */
    int window_scale, fullscreen /* 0 window, 1 borderless, 2 exclusive */, linear_filter, integer_scale;
    int rotate /* quarter turns clockwise */, aspect /* 0 the monitor's shape, 1 square pixels */;
    int perf_overlay, perf_corner, pacing;
    /* Graphics > Shader (0 off, 1 sharp, 2 CRT, 3 smooth, 4 LCD, 5 mono, 6 CRT mask) and its Shader settings page,
     * as pcenginerecomp's: percentages (brightness and saturation 0-200, the rest 0-100) */
    int shader, shader_scanline, shader_mask, shader_grid, shader_vignette, shader_brightness, shader_saturation;
    int softness, persistence;
    /* [audio] */
    int audio_on, volume, latency_ms;
    /* [menu] */
    int dim, opacity, cheats_on, mouse_hide;
    /* [controller.states] */
    int slot, pad_shortcuts, selector;
    float load_hold; /* seconds a load key or button is held */
    RhHotkey hotkey[RH_NHK];
    /* [rewind] */
    int rewind_on, rewind_depth, rewind_interval;
    /* [rapid_fire]: presses per second of buttons 1-6 */
    int rapid_rate[6];
    RhPlayer player[RH_MAX_PLAYERS];
} RhConfig;

extern RhConfig rh_cfg;

/* The family's defaults: arrows / S D F E R T / Enter / 5 for player 1, the keypad for player 2; controllers A B X Y LB
 * RB, Start, Back for coin; Esc and Guide for the menu, Tab fast forward, F11 fullscreen, F7 browser, F8 rewind. */
void rh_config_defaults(void);
RhPlayer rh_config_default_player(int player);
/* The port's own defaults for a player (a game's layout), applied over the family's: set before rh_config_defaults */
void rh_config_set_player_defaults(void (*fn)(int player, RhPlayer *p));
const char *rh_control_name(int control); /* "B1" ... "Service", as settings.ini spells them */
/* Another name settings.ini may give a control (a port's older files: an NES port's key.A, key.Select), read as well */
void rh_config_alias(int control, const char *name);

/* A section rh_config does not know: each key = value of it as read, and the port's lines written at the end. */
typedef void (*RhExtraRead)(const char *section, const char *key, const char *value);
typedef void (*RhExtraWrite)(FILE *f);
void rh_config_set_extra(RhExtraRead read, RhExtraWrite write);
/* Keys of the port's own in the [video] section (a CPS-1 set's widescreen): written at its end by `write`; read back
 * through the RhExtraRead above, which is also given every key rh_config does not know in its own sections */
void rh_config_set_extra_video(RhExtraWrite write);

int rh_config_load(const char *path);  /* 1 when a file was read */
int rh_config_save(const char *path);  /* 1 when written */

#ifdef __cplusplus
}
#endif
#endif
