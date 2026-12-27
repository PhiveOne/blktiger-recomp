/* rh_input.h - the players' controls from the keyboard and controllers, as rh_config binds them.
 *
 * Part of the recomp host (the runner modules of the C:\agent recomp ports), GPL-3.0-or-later. The functions take
 * no SDL types, so each port supplies its own SDL input module against this header (here, rh_input_sdl2.c — the
 * name is historical; this port is built on SDL3). */
#ifndef RH_INPUT_H
#define RH_INPUT_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

void rh_input_open(void);                 /* the controllers connected now */
void rh_input_event(const void *sdl_event); /* every event: controllers that come and go */
void rh_input_close(void);
int rh_input_pad_count(void);
/* player n's controller (the n-th connected), button b held */
int rh_input_pad_button(int player, int button);

/* The controls a player holds now (bit n = rh_config control n), with rapid fire, gated by the player's device.
 * rh_input_tick once per game frame moves the rapid-fire clock. */
uint32_t rh_input_mask(int player);
void rh_input_tick(void);

/* The controls the game uses: a classic shortcut (LB, RB, Back...) works only where none of them sits on its
 * buttons on player 1's controller. */
void rh_input_game_controls(uint32_t mask);

/* Player 1's controller shortcuts for the runner (rh_config hotkey RH_HK_*): held now. Save, load, browser and rewind
 * are off with rh_cfg.pad_shortcuts = 0. */
int rh_input_hotkey_held(int hk);
const char *rh_input_classic_name(int hk); /* "LB", "BACK+RB" ... ("" when the hotkey has none) */
int rh_input_classic_free(int hk);

/* Any controller, for menus: the d-pad or left stick, A accept, B back, X, LB, RB */
enum { RH_NAV_UP = 1, RH_NAV_DOWN = 2, RH_NAV_LEFT = 4, RH_NAV_RIGHT = 8, RH_NAV_OK = 16, RH_NAV_BACK = 32,
       RH_NAV_X = 64, RH_NAV_LB = 128, RH_NAV_RB = 256 };
uint32_t rh_input_nav(void);

#ifdef __cplusplus
}
#endif
#endif
