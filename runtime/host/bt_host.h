/* Black Tiger board glue for the SDL runner: pads, DIP switches, picture rotation, audio resampling and quick states.
 * Adapted from toaplanrecomp's tp011_host.h (from capcomcps1recomp's cps1_host.h and RetroRecomp's native/cps1_host.c and
 * cps1_persistence.c, MIT). The board has no EEPROM: its settings are DIP switches, kept in settings.ini. */
#ifndef BT_HOST_H
#define BT_HOST_H
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/* Host pad bits: buttons 1-6, Start, Coin, Up, Down, Left, Right (input_map.h Black TigerButton order). bt_game.h maps
 * them to this game's ports. */
enum { BT_B1, BT_B2, BT_B3, BT_B4, BT_B5, BT_B6,
       BT_START, BT_COIN, BT_UP, BT_DOWN, BT_LEFT, BT_RIGHT };
/* `port` is a bt_machine.h port (BT_IN0, BT_P1, BT_P2). */
typedef struct { uint8_t port; uint16_t mask; uint8_t action, player; } BtInput;

/* Players 1-4 (the board has two). The board's ports are active low: a pressed control clears its bit. */
void bt_host_apply_pads(const uint16_t pads[4]);

/* DIP switches with MAME's names and settings (bt_game.h). Port 0-2 is DSW1-DSW3; a switch with a condition shows only while the other port's masked value equals
 * (or differs from) condition_value. */
#define BT_DIP_SETTINGS 24
typedef struct {
    uint8_t port; uint16_t mask, fallback; const char *name; uint8_t count;
    uint16_t values[BT_DIP_SETTINGS]; const char *labels[BT_DIP_SETTINGS];
    int8_t condition_port; uint8_t condition_equals; uint16_t condition_mask, condition_value;
} BtDip;
int bt_host_dip_count(void);
const BtDip *bt_host_dip(int index);
bool bt_host_dip_visible(int index);
int bt_host_dip_setting(int index);             /* -1 when no setting matches */
void bt_host_dip_values(uint16_t values[3]);
void bt_host_dip_defaults(uint16_t values[3]);  /* the catalogue's (factory) settings */
void bt_host_set_dip_values(const uint16_t values[3]);
void bt_host_dip_select(int index, int setting);
bool bt_host_dip_overridden(void);

/* Machine control. */
void bt_host_reset_machine(void);
int bt_host_rotated(void);
int bt_host_visible_width(void);                /* 256x224, or 224x256 turned */
int bt_host_visible_height(void);
/* The 4:3 (3:4) monitor's width for the visible height, in pixels of that height. */
int bt_host_display_width(void);
/* DISPLAY > Rotate: 0 none, 1 clockwise 90, 2 180, 3 counter-clockwise 90, on top of a vertical game's own turn. */
void bt_host_set_rotate(int quarter_turns);
int bt_host_rotate(void);
/* ARGB8888 of the visible picture, rotated when the game is vertical; stride bt_host_visible_width(). */
const uint32_t *bt_host_pixels(void);

/* The last frame's sound, resampled to 48 kHz stereo. Returns samples (not frames). */
size_t bt_host_audio(int16_t *out, size_t capacity);
void bt_host_audio_clear(void);
void bt_host_audio_shutdown(void);

/* Quick states: "BTIGST01", the build's state key, the frame index, the machine's state. */
bool bt_host_state_save_file(const char *path);
bool bt_host_state_load_file(const char *path);
/* The same machine state in memory, for rewind (local_states.c): a malloc'd blob (the frame index, then the machine's
 * state; free() it) and its size, or NULL. Restoring one does what loading a state file does. */
void *bt_host_state_capture(size_t *size);
bool bt_host_state_restore(const void *blob, size_t size);

/* The runner's frame counter (bt_main.c). */
uint32_t bt_host_frame_index(void);
void bt_host_restore_frame(uint32_t frame);
#endif
