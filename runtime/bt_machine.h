/* Capcom Black Tiger board (1987): a 6 MHz Z80 main CPU with 16 ROM banks, a 3.58 MHz Z80 sound CPU with two YM2203s and
 * an 8 MHz i8751 protection MCU; video from a scrolling 16x16 tilemap (2048x1024 or 1024x2048 pixels, split into a back
 * and a front half by colour), 128 16x16 sprites and an 8x8 text layer, 256x224.
 *
 * Adapted from MAME's Black Tiger driver (src/mame/capcom/blktiger.cpp; BSD-3-Clause, copyright-holders: Paul Leaman)
 * at the mame-master tree; see licenses/mame-blktiger.md. Like MAME, the frame is drawn whole when VBLANK starts.
 */
#ifndef BT_MACHINE_H
#define BT_MACHINE_H

#include <stddef.h>
#include <stdint.h>
#include <stdio.h>

#ifdef __cplusplus
extern "C" {
#endif

/* The visible area: screen x 0..255, y 16..239 (MAME's set_raw(6 MHz, 384, 0, 256, 262, 16, 240)). */
#define BT_SCREEN_W 256
#define BT_SCREEN_H 224
#define BT_FRAME_SECONDS (384.0 * 262.0 / 6000000.0)          /* 59.637 Hz */
#define BT_SOUND_CLOCK 3579545u
#define BT_AUDIO_RATE (BT_SOUND_CLOCK / 72u)                  /* one mixed sample per 6 chip samples of 12 clocks */

/* Raw port values as the main CPU reads them on I/O ports 0-5 (active low, but IN0 bit 3: VBLANK). */
enum { BT_IN0, BT_P1, BT_P2, BT_DSW1, BT_DSW2, BT_DSW3, BT_PORTS };

typedef struct bt_board {
    char set[32];
    int rotation;
} bt_board;

typedef struct bt_regions {
    const uint8_t *maincpu;  size_t maincpu_size;   /* 0x50000: fixed code at 0, banks 0-15 from 0x10000 */
    const uint8_t *audiocpu; size_t audiocpu_size;  /* 0x8000 */
    const uint8_t *mcu;      size_t mcu_size;       /* 0x1000 */
    const uint8_t *chars;    size_t chars_size;     /* 0x8000 */
    const uint8_t *tiles;    size_t tiles_size;     /* 0x40000 */
    const uint8_t *sprites;  size_t sprites_size;   /* 0x40000 */
} bt_regions;

/* Parse the board.txt description written by blktigerrecomp/romset.py. */
int bt_board_parse(bt_board *board, const char *text, char *error, size_t error_size);

int bt_init(const bt_board *board, const bt_regions *regions);
void bt_reset(void);
void bt_shutdown(void);

void bt_set_port(int port, uint8_t value);
uint8_t bt_port_default(int port);

/* Run to the end of the next VBLANK start: the frame is drawn when VBLANK starts; its audio is queued. */
void bt_run_frame(void);
const uint32_t *bt_framebuffer(void);             /* 256x224 0x00RRGGBB */
/* The frame's sound: `samples` counts stereo frames (the board is mono: left and right are equal). */
const int16_t *bt_audio(size_t *samples);
unsigned bt_audio_rate(void);
uint64_t bt_frame_number(void);

typedef struct bt_cpu_state {
    uint16_t main_pc, main_sp, main_af, main_bc, main_de, main_hl;
    uint16_t sound_pc, sound_sp, mcu_pc;
    uint8_t main_bank;
} bt_cpu_state;
void bt_cpu_state_get(bt_cpu_state *state);
uint64_t bt_ram_hash(void);                       /* every RAM of the board and its latches */
uint64_t bt_cpu_hash(void);                       /* the three CPU contexts */
uint64_t bt_pcm_hash(void);                       /* every mixed sample rendered since reset */
uint32_t bt_mcu_illegal(void);                    /* MCU instructions the model does not describe (must stay 0) */

/* Quick states between frames: same build only. NULL buffer returns the size needed. */
size_t bt_state_save(uint8_t *buffer, size_t capacity);
int bt_state_load(const uint8_t *buffer, size_t size);

/* Side-effect-free peek/poke of the main CPU's RAM $C000-$FFFF (cheats, high scores); ROM and banks read only. */
uint8_t bt_main_peek(uint16_t address);
void bt_main_poke(uint16_t address, uint8_t value);

/* Native AOT counters, switches and the observation of interpreted code, as JSON for the refine passes. */
extern uint64_t rr_bt_native_z80[2], rr_bt_interpreted_z80[2];
extern uint64_t rr_bt_native_mcu, rr_bt_interpreted_mcu;
extern int rr_bt_force_reference;
void bt_fallback_report(FILE *file);

#ifdef __cplusplus
}
#endif
#endif
