/* rh_input_sdl2.c - rh_input.h on SDL3 (the name is historical: this was the SDL2 module until the SDL3 migration).
 * Part of the recomp host; GPL-3.0-or-later. */
#include "rh_input.h"

#include <SDL3/SDL.h>
#include <stdio.h>

#include "rh_config.h"

#define PADS 8
static SDL_Gamepad *pads[PADS];
static SDL_JoystickID pads_id[PADS];    /* (the instance id each slot was opened with) */

void rh_input_open(void) {
    int n = 0;
    SDL_JoystickID *ids = SDL_GetGamepads(&n);    /* (gamepads only, by instance id) */
    for (int i = 0; i < n; i++) {
        SDL_Event e;
        e.type = SDL_EVENT_GAMEPAD_ADDED;
        e.gdevice.which = ids[i];
        rh_input_event(&e);
    }
    SDL_free(ids);
}

void rh_input_event(const void *ev) {
    const SDL_Event *e = (const SDL_Event *)ev;
    if (e->type == SDL_EVENT_GAMEPAD_ADDED) { /* (which: the joystick instance id) */
        const SDL_JoystickID id = e->gdevice.which;
        int free_slot = -1;
        for (int i = 0; i < PADS; i++) {
            if (pads[i] && pads_id[i] == id) return; /* (already open) */
            if (!pads[i] && free_slot < 0) free_slot = i;
        }
        if (free_slot >= 0 && (pads[free_slot] = SDL_OpenGamepad(id)) != NULL) {
            pads_id[free_slot] = id;
            fprintf(stderr, "[input] controller %d: %s\n", free_slot + 1, SDL_GetGamepadName(pads[free_slot]));
        }
    } else if (e->type == SDL_EVENT_GAMEPAD_REMOVED) { /* (which: the instance id) */
        for (int i = 0; i < PADS; i++)
            if (pads[i] && pads_id[i] == e->gdevice.which) {
                SDL_CloseGamepad(pads[i]);
                pads[i] = NULL;
            }
    }
}

void rh_input_close(void) {
    for (int i = 0; i < PADS; i++)
        if (pads[i]) {
            SDL_CloseGamepad(pads[i]);
            pads[i] = NULL;
        }
}

int rh_input_pad_count(void) {
    int n = 0;
    for (int i = 0; i < PADS; i++) n += pads[i] != NULL;
    return n;
}

static SDL_Gamepad *pad_of(int player) {
    for (int i = 0; i < PADS; i++)
        if (pads[i] && player-- == 0) return pads[i];
    return NULL;
}

int rh_input_pad_button(int player, int b) {
    SDL_Gamepad *g = pad_of(player);
    return g && b >= 0 && b < SDL_GAMEPAD_BUTTON_COUNT && SDL_GetGamepadButton(g, (SDL_GamepadButton)b);
}

static int axis_past(SDL_Gamepad *g, int axis, int dir, int deadzone) {
    const int limit = 32767 * (deadzone < 5 ? 5 : deadzone) / 100,
              v = SDL_GetGamepadAxis(g, (SDL_GamepadAxis)axis);
    return dir < 0 ? v < -limit : v > limit;
}

/* ---- classic shortcuts --------------------------------------------------------------------------------- */

static uint32_t game_controls = 0xFFFFFFFFu;
void rh_input_game_controls(uint32_t mask) { game_controls = mask; }

enum { LB = SDL_GAMEPAD_BUTTON_LEFT_SHOULDER, RB = SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER,
       BACK = SDL_GAMEPAD_BUTTON_BACK, R3 = SDL_GAMEPAD_BUTTON_RIGHT_STICK };
static const struct { const char *name; int a, b; } classic[RH_NHK] = {
    [RH_HK_SAVE] = {"LB", LB, -1},           [RH_HK_LOAD] = {"RB", RB, -1}, [RH_HK_STATES] = {"BACK+RB", BACK, RB},
    [RH_HK_REWIND] = {"BACK+R3", BACK, R3}, [RH_HK_FF] = {"BACK", BACK, -1},
};

/* no control of the game sits on this button of player 1's controller */
static int button_free(int b) {
    const RhPlayer *p = &rh_cfg.player[0];
    for (int c = 0; c < RH_NCTRL; c++)
        if ((game_controls >> c & 1) && p->pad[c].kind == RH_PAD_BUTTON && p->pad[c].code == b) return 0;
    return 1;
}

const char *rh_input_classic_name(int hk) { return hk >= 0 && hk < RH_NHK && classic[hk].name ? classic[hk].name : ""; }
int rh_input_classic_free(int hk) {
    if (hk < 0 || hk >= RH_NHK || !classic[hk].name) return 0;
    return button_free(classic[hk].a) && (classic[hk].b < 0 || button_free(classic[hk].b));
}

static int state_hotkey(int hk) { return hk == RH_HK_SAVE || hk == RH_HK_LOAD || hk == RH_HK_STATES || hk == RH_HK_REWIND; }

int rh_input_hotkey_held(int hk) {
    if (hk < 0 || hk >= RH_NHK) return 0;
    if (state_hotkey(hk) && !rh_cfg.pad_shortcuts) return 0;
    if (!(rh_cfg.player[0].device & RH_DEV_PAD)) return 0;
    SDL_Gamepad *g = pad_of(0);
    if (!g) return 0;
    const int b = rh_cfg.hotkey[hk].button;
    if (b != RH_BTN_CLASSIC) return b >= 0 && rh_input_pad_button(0, b);
    if (!classic[hk].name || !rh_input_classic_free(hk)) return 0;
    int held = rh_input_pad_button(0, classic[hk].a) && (classic[hk].b < 0 || rh_input_pad_button(0, classic[hk].b));
    if (hk == RH_HK_LOAD && rh_input_pad_button(0, BACK)) held = 0; /* (Back+RB is the browser) */
    if (hk == RH_HK_FF && (rh_input_pad_button(0, RB) || rh_input_pad_button(0, R3))) held = 0;
    return held;
}

/* a button bound to a state shortcut belongs to it, on player 1's controller */
static int shortcut_button(int b) {
    if (!rh_cfg.pad_shortcuts) return 0;
    for (int hk = 0; hk < RH_NHK; hk++)
        if (state_hotkey(hk) && rh_cfg.hotkey[hk].button == b) return 1;
    return 0;
}

/* ---- the players' masks --------------------------------------------------------------------------------- */

static uint32_t rapid_clock;
static uint32_t rapid_start[RH_MAX_PLAYERS][6];
static uint8_t rapid_was[RH_MAX_PLAYERS][6];
void rh_input_tick(void) { rapid_clock++; }

uint32_t rh_input_mask(int player) {
    if (player < 0 || player >= RH_MAX_PLAYERS) return 0;
    const RhPlayer *p = &rh_cfg.player[player];
    const bool *keys = SDL_GetKeyboardState(NULL);
    SDL_Gamepad *g = (p->device & RH_DEV_PAD) ? pad_of(player) : NULL;
    uint32_t m = 0;
    for (int c = 0; c < RH_NCTRL; c++) {
        int on = (p->device & RH_DEV_KEYBOARD) && p->key[c] > 0 && p->key[c] < SDL_SCANCODE_COUNT && keys[p->key[c]];
        if (g && !on) {
            if (p->pad[c].kind == RH_PAD_BUTTON)
                on = SDL_GetGamepadButton(g, (SDL_GamepadButton)p->pad[c].code) &&
                     !(player == 0 && shortcut_button(p->pad[c].code));
            else if (p->pad[c].kind == RH_PAD_AXIS)
                on = axis_past(g, p->pad[c].code, p->pad[c].dir, p->deadzone);
        }
        if (c <= RH_B6 && p->rapid[c]) { /* rapid fire: on for half of each 1/rate s while held */
            if (on && !rapid_was[player][c]) rapid_start[player][c] = rapid_clock;
            rapid_was[player][c] = (uint8_t)on;
            const int rate = rh_cfg.rapid_rate[c] < 1 ? 1 : rh_cfg.rapid_rate[c];
            uint32_t period = (60u + (uint32_t)rate / 2) / (uint32_t)rate; /* frames, rounded */
            if (period < 2) period = 2;
            if (on) on = (rapid_clock - rapid_start[player][c]) % period < period / 2;
        }
        if (on) m |= 1u << c;
    }
    if (g) { /* the left stick moves as the d-pad does */
        if (axis_past(g, SDL_GAMEPAD_AXIS_LEFTX, -1, p->deadzone)) m |= 1u << RH_LEFT;
        if (axis_past(g, SDL_GAMEPAD_AXIS_LEFTX, 1, p->deadzone)) m |= 1u << RH_RIGHT;
        if (axis_past(g, SDL_GAMEPAD_AXIS_LEFTY, -1, p->deadzone)) m |= 1u << RH_UP;
        if (axis_past(g, SDL_GAMEPAD_AXIS_LEFTY, 1, p->deadzone)) m |= 1u << RH_DOWN;
    }
    return m;
}

uint32_t rh_input_nav(void) {
    /* (by place: SDL3 reports buttons positionally — SOUTH is the bottom face button on any controller,
     * as the settings and PortBox expect) */
    static const struct { SDL_GamepadButton b; uint32_t bit; } map[] = {
        {SDL_GAMEPAD_BUTTON_DPAD_UP, RH_NAV_UP},     {SDL_GAMEPAD_BUTTON_DPAD_DOWN, RH_NAV_DOWN},
        {SDL_GAMEPAD_BUTTON_DPAD_LEFT, RH_NAV_LEFT}, {SDL_GAMEPAD_BUTTON_DPAD_RIGHT, RH_NAV_RIGHT},
        {SDL_GAMEPAD_BUTTON_SOUTH, RH_NAV_OK},           {SDL_GAMEPAD_BUTTON_EAST, RH_NAV_BACK},
        {SDL_GAMEPAD_BUTTON_WEST, RH_NAV_X},            {SDL_GAMEPAD_BUTTON_LEFT_SHOULDER, RH_NAV_LB},
        {SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER, RH_NAV_RB},
    };
    uint32_t m = 0;
    for (int i = 0; i < PADS; i++) {
        if (!pads[i]) continue;
        for (size_t k = 0; k < sizeof map / sizeof *map; k++)
            if (SDL_GetGamepadButton(pads[i], map[k].b)) m |= map[k].bit;
        if (axis_past(pads[i], SDL_GAMEPAD_AXIS_LEFTY, -1, 60)) m |= RH_NAV_UP;
        if (axis_past(pads[i], SDL_GAMEPAD_AXIS_LEFTY, 1, 60)) m |= RH_NAV_DOWN;
        if (axis_past(pads[i], SDL_GAMEPAD_AXIS_LEFTX, -1, 60)) m |= RH_NAV_LEFT;
        if (axis_past(pads[i], SDL_GAMEPAD_AXIS_LEFTX, 1, 60)) m |= RH_NAV_RIGHT;
    }
    return m;
}
