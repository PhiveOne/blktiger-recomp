/* rh_runner.h - the recomp family's window and frame loop on SDL3, for a machine the port steps a frame at a time.
 *
 * Part of the recomp host ("rh_*"), GPL-3.0-or-later. taitox2-recomp-fork's own runner (runner.inc.c) is SDL3 + GL
 * around a game that runs itself; the board and console ports (CPS-1/2/3, Neo Geo, NMK, Toaplan, Konami, ST-V, NES,
 * SNES ...) step their machine from the loop instead, and share this file: the Esc menu (rh_menu), settings.ini
 * (rh_config), the keyboard and controllers (rh_input_sdl2.c), Shift+F1..F9 save / holding F1..F9 loads, the F7 save
 * state browser and F8 rewind (rh_states), cheats (rh_cheats), fast forward, the F10 performance overlay
 * (perf_overlay.cpp, MIT), F11 / Alt+Enter fullscreen, F12 title screens, the corner messages (rh_ui), frame pacing
 * (VRR, VSYNC, Timer), Display > Rotate and the fullscreen mouse auto-hide.
 *
 * A port fills an RhMachine with its machine's functions, sets its defaults (rh_config_set_player_defaults,
 * rh_config_alias, rh_config_set_extra), calls rh_runner_settings, puts its machine in the state the settings ask for,
 * and calls rh_runner_play. Its headless runs (scripts, reports) stay its own. */
#ifndef RH_RUNNER_H
#define RH_RUNNER_H

#include <stddef.h>
#include <stdint.h>

#include "rh_cheats.h"
#include "rh_config.h"
#include "rh_menu.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    const char *title; /* the window's and the menu's */
    const char *id;    /* the files' name: states/<id>_<n>.state, cheats/<id>.cht, .titlescreen */
    double frame_seconds;             /* (a port may change it while playing: the loop paces by the new rate) */
    int players;                      /* on the Controls page */
    uint32_t controls;                /* the rh_config controls the game uses (bit n: control n) */
    const char *control_names[RH_NCTRL]; /* names on the Controls page (NULL: "Button 1" ...) */
    unsigned display_features;        /* rh_menu_display: RH_MENU_ROTATE ... */
    const char *shape_name, *shape_about;

    /* The picture as the game shows it (upright; Display > Rotate is the runner's): 0xAARRGGBB, stride w */
    const uint32_t *(*picture)(int *w, int *h);
    /* Its size on the screen at window size 1x: aspect 0 the monitor's shape, 1 square pixels */
    void (*shape)(int aspect, int *w, int *h);
    /* One frame: the players' controls (rh_config masks) to the machine, the frame run, its upkeep (saves, scores) */
    void (*frame)(const uint32_t masks[RH_MAX_PLAYERS]);
    /* The last frame's sound, 48 kHz stereo: samples (not frames) */
    size_t (*audio)(int16_t *out, size_t capacity);
    /* States: in memory for rewind (malloc'd, or freed by state_free when it is not NULL), and files for the slots.
     * 1 when done. */
    void *(*state_image)(size_t *size);
    void (*state_free)(void *image);
    int (*state_apply)(const void *data, size_t size);
    int (*state_save)(const char *path);
    int (*state_load)(const char *path);
    void (*reset)(void);           /* Reset game: the machine's power switch */
    /* The guest's work so far: run by translated code, run by the interpreter, in one unit (the performance overlay's
     * Native row). Called every frame, so no hashing here. NULL: no row */
    void (*execution)(uint64_t *native, uint64_t *interpreted);
    void (*settings_changed)(void); /* a menu row changed (the port re-reads what it keeps in rh_cfg); may be NULL */

    const RhCheatBus *cheats; /* NULL: no cheats */
    const RhMenuExtra *extras; /* the port's own rows (DIP switches, board options) */
    int nextras;
} RhMachine;

/* settings.ini beside the program: the family's defaults (after the port's hooks), then the file. 1 when read. */
int rh_runner_settings(const char *base);
/* The window until the player quits. 0, or 3 when no window could be made. start_fullscreen: -f. */
int rh_runner_play(const RhMachine *machine, int start_fullscreen);
/* The files' folder (the executable's, with a trailing separator), as rh_runner_settings was given it */
const char *rh_runner_path(const char *name);
/* A message in the bottom left corner (and the window title) for two seconds */
void rh_runner_toast(const char *text);

#ifdef __cplusplus
}
#endif
#endif
