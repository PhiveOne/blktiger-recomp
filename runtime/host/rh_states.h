/* rh_states.h - save-state slots with pictures, the slot browser, and rewind.
 *
 * Part of the recomp host (the runner modules of the C:\agent recomp ports), GPL-3.0-or-later.
 *
 * The port saves and loads its slots itself (RhStatesHost); this module keeps a small picture of each slot beside its
 * file (<slot file>.thumb), shows the nine slots in a browser, and keeps a ring of snapshots of the game for rewind.
 * Its panel is a picture of RH_PANEL_W x RH_PANEL_H (0xAABBGGRR, transparent where rewind leaves the game
 * showing) that the port scales onto the screen, in the family's look (ajax-recomp's browser). Pictures given
 * to it are 0xAARRGGBB, the game's picture as the player sees it. */
#ifndef RH_STATES_H
#define RH_STATES_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    int (*save_slot)(int slot);                   /* 1 when saved (the port shows its own message) */
    int (*load_slot)(int slot);                   /* 1 when loaded */
    void *(*capture)(size_t *size);               /* a snapshot of the game (malloc'd), NULL when there is none */
    int (*restore)(const void *data, size_t size); /* 1 when the game is back at it */
    int (*get_slot)(void);
    void (*set_slot)(int slot);
    const char *(*slot_path)(int slot); /* the slot's file */
    void (*release)(void *data);        /* frees a snapshot capture made; NULL: free() */
} RhStatesHost;

enum { RH_PANEL_W = 640, RH_PANEL_H = 448 };

void rh_states_init(const RhStatesHost *host);
void rh_states_rewind(int on, int depth, int interval); /* frames between snapshots */
void rh_states_forget(void); /* the rewind history dropped (a slot was loaded: it is no longer this game's past) */
void rh_states_shutdown(void);
size_t rh_states_rewind_bytes(void);

/* Once for each frame shown: when rh_states_due(), with the picture of it (a snapshot is taken); else NULL. */
int rh_states_due(void);
void rh_states_frame(const uint32_t *argb, int stride, int w, int h);
/* The picture to keep with the next slot saved, then rh_states_saved(slot) once it is */
void rh_states_picture(const uint32_t *argb, int stride, int w, int h);
void rh_states_saved(int slot);

enum { RH_VIEW_NONE, RH_VIEW_REWIND, RH_VIEW_SLOTS };
int rh_states_open(int view); /* 0 for rewind when there is nothing to go back to */
int rh_states_view(void);
void rh_states_close(void);

/* Input to the open panel. Returns 1 when a slot was loaded or the game rewound (the panel then closes). */
enum { RH_IN_LEFT, RH_IN_RIGHT, RH_IN_UP, RH_IN_DOWN, RH_IN_OK, RH_IN_BACK, RH_IN_SAVE };
int rh_states_input(int what);
/* The mouse, in the panel's pixels */
enum { RH_MOUSE_MOVE, RH_MOUSE_CLICK, RH_MOUSE_BACK, RH_MOUSE_WHEEL_UP, RH_MOUSE_WHEEL_DOWN };
int rh_states_mouse(int what, int x, int y);
const uint32_t *rh_states_draw(void); /* RH_PANEL_W x RH_PANEL_H */

#ifdef __cplusplus
}
#endif
#endif
