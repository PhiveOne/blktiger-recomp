/* rh_menu.h - the runner's menu (Esc): its pages, built on recomp-common's menu (menu.h).
 *
 * Part of the recomp host (the runner modules of the C:\agent recomp ports), GPL-3.0-or-later.
 *
 * The first page: Resume; Save state, Load state, Slot; the pages (Display, Graphics, Audio, States, Cheats, Controls
 * with Hotkeys under it, and any the port adds); Reset game, Quit. The settings are rh_cfg's (rh_config.h): the menu
 * changes them and tells the port through rh_menu_host_apply what to do about it. Binding a control or a hotkey: the
 * menu says which (rh_menu_binding) and the port gives it the next key or button (rh_menu_bind_*). */
#ifndef RH_MENU_H
#define RH_MENU_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* What the port does for the menu */
enum { RH_APPLY_WINDOW, RH_APPLY_FULLSCREEN, RH_APPLY_PACING, RH_APPLY_AUDIO, RH_APPLY_REWIND, RH_APPLY_LOAD_HOLD,
       RH_APPLY_SHADER, RH_APPLY_SHADER_PARAMS, RH_APPLY_EFFECTS };
void rh_menu_host_apply(int what);
int rh_menu_host_save(int slot); /* 1 when saved */
int rh_menu_host_load(int slot);
void rh_menu_host_reset(void);
const char *rh_menu_host_key_name(int scancode); /* "" for none */

/* Rows the port adds (a board's DIP switches, say): on the page `category`, read and set through get and set */
typedef struct {
    const char *category, *title, *description;
    const char *const *choices; /* NULL: off / on */
    int nchoices;
    int (*get)(int id);
    void (*set)(int id, int value);
    int id;
} RhMenuExtra;
void rh_menu_extras(const RhMenuExtra *rows, int count); /* (kept by pointer: the array must last) */

/* The game's controls shown on the Controls page (bit n: rh_config control n) and how many players it has */
void rh_menu_controls(uint32_t mask, int players);
/* What the Display page offers (RH_MENU_ROTATE: the Rotate row, for an arcade monitor on its side; on by default),
 * and the Shape row's first choice and description (NULL: "Monitor", the cabinet monitor's 4:3 or 16:9) */
enum { RH_MENU_ROTATE = 1 };
void rh_menu_display(unsigned features, const char *shape_name, const char *shape_description);
/* Names for the controls on the Controls page ("Shot", "Bomb"); NULL keeps "Button 1" ... */
void rh_menu_control_name(int control, const char *name);

enum { RH_MENU_OPEN, RH_MENU_RESUME, RH_MENU_QUIT, RH_MENU_STATES, RH_MENU_REWIND };
void rh_menu_open(const char *title);
int rh_menu_is_open(void);
void rh_menu_close(void);
/* The menu's buttons (menu.h kMenu... bits: 1 up, 2 down, 4 left, 8 right, 16 confirm, 32 back) and the mouse
 * (rh_states.h RH_MOUSE_*, in the drawn picture's pixels). Return RH_MENU_OPEN while it stays open. */
int rh_menu_buttons(unsigned pressed);
int rh_menu_mouse(int what, float x, float y);
void rh_menu_draw(uint32_t *pixels, int width, int height); /* 0xAABBGGRR */
void rh_menu_refresh(void); /* the rows again (a setting changed outside the menu) */

/* Binding: what is waiting for a key or button. */
enum { RH_BIND_NONE, RH_BIND_CONTROL, RH_BIND_HOTKEY };
int rh_menu_binding(int *player, int *which); /* RH_BIND_*; which: the control or RH_HK_* */
void rh_menu_bind_key(int scancode);          /* Escape cancels, Delete clears */
void rh_menu_bind_button(int button);
void rh_menu_bind_axis(int axis, int dir);    /* controls only */

#ifdef __cplusplus
}
#endif
#endif
