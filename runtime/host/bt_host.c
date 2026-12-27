/* Black Tiger board glue for the SDL runner. Adapted from toaplanrecomp's tp011_host.c (from capcomcps1recomp's cps1_host.c and
 * RetroRecomp's native/cps1_host.c and cps1_persistence.c, MIT): the input table, DIP switches, rotation, resampling
 * and quick-state format are theirs, on the Black Tiger board's active-low ports, three DIP banks and 256x224 picture. */
#include <SDL3/SDL.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "bt_machine.h"
#include "bt_game.h"
#include "bt_host.h"

static SDL_AudioStream *resampler;
static uint32_t pixels[BT_SCREEN_W * BT_SCREEN_H];
static const BtInput inputs[] = {BT_INPUT_TABLE};
static const BtDip dips[] = {BT_DIP_TABLE};   /* {0} when the board has none (BT_DIP_COUNT 0) */
static const uint16_t dip_factory[3] = {BT_DSW1_DEFAULT, BT_DSW2_DEFAULT, BT_DSW3_DEFAULT};
static uint16_t dip_values[3];

static int user_turn;   /* the menu's Rotate, quarter turns clockwise on top of the game's own (bt_host_set_rotate) */

int bt_host_rotated(void) { return BT_ROTATION == 90 || BT_ROTATION == 270; }
/* Quarter turns clockwise from the board's raster to the screen: the game's own, plus the menu's. */
static int turns(void) { return ((BT_ROTATION / 90) + user_turn) & 3; }
int bt_host_visible_width(void) { return turns() & 1 ? BT_SCREEN_H : BT_SCREEN_W; }
int bt_host_visible_height(void) { return turns() & 1 ? BT_SCREEN_W : BT_SCREEN_H; }
/* The board's 256x224 raster fills a 4:3 monitor (3:4 turned). */
int bt_host_display_width(void) { return turns() & 1 ? BT_SCREEN_W * 3 / 4 : (BT_SCREEN_H * 4 + 1) / 3; }
void bt_host_set_rotate(int quarter_turns) { user_turn = quarter_turns & 3; }
int bt_host_rotate(void) { return user_turn; }

/* ------------------------------------------------------------ DIP switches */

/* The board reads its three DIP banks as raw values (bt_machine.c): the host always sets them, from settings.ini or
 * the catalogue's factory settings. */
int bt_host_dip_count(void) { return BT_DIP_COUNT; }
const BtDip *bt_host_dip(int index) { return index >= 0 && index < BT_DIP_COUNT ? &dips[index] : NULL; }
void bt_host_dip_defaults(uint16_t values[3]) { values[0] = dip_factory[0]; values[1] = dip_factory[1]; values[2] = dip_factory[2]; }
static bool dip_override;
void bt_host_dip_values(uint16_t values[3])
{
    if (dip_override) memcpy(values, dip_values, sizeof dip_values);
    else bt_host_dip_defaults(values);
}
bool bt_host_dip_overridden(void) { return dip_override; }
static void apply_dips(void)
{
    uint16_t values[3];
    bt_host_dip_values(values);
    bt_set_port(BT_DSW1, (uint8_t)values[0]);
    bt_set_port(BT_DSW2, (uint8_t)values[1]);
    bt_set_port(BT_DSW3, (uint8_t)values[2]);
}
void bt_host_set_dip_values(const uint16_t values[3])
{
    memcpy(dip_values, values, sizeof dip_values);
    dip_override = true;
    apply_dips();
}
bool bt_host_dip_visible(int index)
{
    const BtDip *dip = bt_host_dip(index);
    if (!dip) return false;
    if (dip->condition_port < 0) return true;
    uint16_t values[3];
    bt_host_dip_values(values);
    return ((values[dip->condition_port] & dip->condition_mask) == dip->condition_value) == (dip->condition_equals != 0);
}
int bt_host_dip_setting(int index)
{
    const BtDip *dip = bt_host_dip(index);
    uint16_t values[3];
    bt_host_dip_values(values);
    for (int k = 0; dip && k < dip->count; k++)
        if ((values[dip->port] & dip->mask) == dip->values[k]) return k;
    return -1;
}
void bt_host_dip_select(int index, int setting)
{
    const BtDip *dip = bt_host_dip(index);
    if (!dip || setting < 0 || setting >= dip->count) return;
    uint16_t values[3];
    bt_host_dip_values(values);
    values[dip->port] = (uint16_t)((values[dip->port] & ~dip->mask) | dip->values[setting]);
    bt_host_set_dip_values(values);
}

/* ------------------------------------------------------------ pads */

void bt_host_apply_pads(const uint16_t pads[4])
{
    uint16_t ports[3] = {bt_port_default(BT_P1), bt_port_default(BT_P2), bt_port_default(BT_IN0)};
    static const int port_ids[3] = {BT_P1, BT_P2, BT_IN0};
    for (size_t i = 0; i < sizeof inputs / sizeof *inputs; i++) {
        if (!inputs[i].mask) continue;   /* the {0} of an empty table */
        uint16_t pad = inputs[i].player >= 1 && inputs[i].player <= 4 ? pads[inputs[i].player - 1] : 0;
        for (int k = 0; k < 3; k++)
            if (inputs[i].port == port_ids[k] && (pad & (1u << inputs[i].action))) ports[k] &= (uint16_t)~inputs[i].mask;
    }
    for (int k = 0; k < 3; k++) bt_set_port(port_ids[k], (uint8_t)ports[k]);
    apply_dips();
}

void bt_host_reset_machine(void)
{
    bt_reset();
    apply_dips();
    bt_host_restore_frame(0);
    bt_host_audio_clear();
}

/* ------------------------------------------------------------ picture */

/* The board's framebuffer holds 0x00RRGGBB; the window's texture is ARGB8888. ROT270 boards drive a monitor turned a
 * quarter counter-clockwise, ROT90 ones a quarter clockwise; the menu's Rotate turns the picture further, as MAME's does. */
static uint32_t argb(uint32_t p) { return 0xff000000u | p; }
const uint32_t *bt_host_pixels(void)
{
    const uint32_t *src = bt_framebuffer();
    const int w = BT_SCREEN_W, h = BT_SCREEN_H;
    const int t = turns();
    if (t == 3) {
        for (int y = 0; y < h; y++)
            for (int x = 0; x < w; x++) pixels[(w - 1 - x) * h + y] = argb(src[y * w + x]);
    } else if (t == 1) {
        for (int y = 0; y < h; y++)
            for (int x = 0; x < w; x++) pixels[x * h + (h - 1 - y)] = argb(src[y * w + x]);
    } else if (t == 2) {
        for (int y = 0; y < h; y++)
            for (int x = 0; x < w; x++) pixels[(h - 1 - y) * w + (w - 1 - x)] = argb(src[y * w + x]);
    } else {
        for (int n = 0; n < w * h; n++) pixels[n] = argb(src[n]);
    }
    return pixels;
}

/* ------------------------------------------------------------ sound */

/* The board's output: 3.579545 MHz / 72 (49,715 Hz; both YM2203s mixed in bt_machine.c, mono on both sides),
 * resampled to 48 kHz by SDL. */
size_t bt_host_audio(int16_t *out, size_t capacity)
{
    size_t count = 0;
    const int16_t *board = bt_audio(&count);
    if (!resampler) {
        const SDL_AudioSpec src = {SDL_AUDIO_S16, 2, (int)bt_audio_rate()}, dst = {SDL_AUDIO_S16, 2, 48000};
        resampler = SDL_CreateAudioStream(&src, &dst);
    }
    if (!resampler) return 0;
    if (count && !SDL_PutAudioStreamData(resampler, board, (int)(count * 4))) return 0;
    int bytes = SDL_GetAudioStreamData(resampler, out, (int)(capacity * 2));
    return bytes > 0 ? (size_t)bytes / 2 : 0;
}
void bt_host_audio_clear(void)
{
    if (resampler) SDL_ClearAudioStream(resampler);
}
void bt_host_audio_shutdown(void) { if (resampler) SDL_DestroyAudioStream(resampler); resampler = NULL; }

/* ------------------------------------------------------------ quick states */

enum { STATE_HEADER = 48 };
static void put32(uint8_t *p, uint32_t v) { for (unsigned n = 0; n < 4; n++) p[n] = (uint8_t)(v >> (8 * n)); }
static uint32_t get32(const uint8_t *p) { uint32_t v = 0; for (unsigned n = 0; n < 4; n++) v |= (uint32_t)p[n] << (8 * n); return v; }

/* A state loads only into a build of the same romset, board model and YM2203 engine (BT_STATE_KEY; the native code is
 * left out: it does not change what a state holds). */
bool bt_host_state_save_file(const char *path)
{
    size_t machine = bt_state_save(NULL, 0);
    if (!machine || machine > (16u << 20)) return false;
    uint8_t *data = malloc(STATE_HEADER + machine);
    if (!data) return false;
    memset(data, 0, STATE_HEADER);
    memcpy(data, "BTIGST01", 8);
    memcpy(data + 8, BT_STATE_KEY, 32);
    put32(data + 40, bt_host_frame_index());
    put32(data + 44, (uint32_t)machine);
    bool ok = bt_state_save(data + STATE_HEADER, machine) == machine;
    char temp[1024];
    snprintf(temp, sizeof temp, "%s.tmp", path);
    FILE *f = ok ? fopen(temp, "wb") : NULL;
    ok = f && fwrite(data, 1, STATE_HEADER + machine, f) == STATE_HEADER + machine;
    if (f && fclose(f)) ok = false;
    free(data);
    if (ok) { remove(path); ok = rename(temp, path) == 0; }
    if (!ok) remove(temp);
    return ok;
}

bool bt_host_state_load_file(const char *path)
{
    FILE *f = fopen(path, "rb");
    if (!f) return false;
    uint8_t *data = NULL;
    long size = 0;
    if (!fseek(f, 0, SEEK_END)) size = ftell(f);
    if (size > STATE_HEADER && size < (long)(17u << 20) && !fseek(f, 0, SEEK_SET) && (data = malloc((size_t)size)) &&
        fread(data, 1, (size_t)size, f) != (size_t)size) { free(data); data = NULL; }
    fclose(f);
    bool ok = data && !memcmp(data, "BTIGST01", 8) && !memcmp(data + 8, BT_STATE_KEY, 32) &&
              get32(data + 44) == (uint32_t)size - STATE_HEADER &&
              bt_state_load(data + STATE_HEADER, (size_t)size - STATE_HEADER);
    if (ok) {
        apply_dips();
        bt_host_restore_frame(get32(data + 40));
        bt_host_audio_clear();
    }
    free(data);
    return ok;
}

void *bt_host_state_capture(size_t *size)
{
    size_t machine = bt_state_save(NULL, 0);
    if (!machine || machine > (16u << 20)) return NULL;
    uint8_t *data = malloc(4 + machine);
    if (!data) return NULL;
    put32(data, bt_host_frame_index());
    if (bt_state_save(data + 4, machine) != machine) { free(data); return NULL; }
    *size = 4 + machine;
    return data;
}

bool bt_host_state_restore(const void *blob, size_t size)
{
    const uint8_t *data = blob;
    if (!data || size <= 4 || !bt_state_load(data + 4, size - 4)) return false;
    apply_dips();
    bt_host_restore_frame(get32(data));
    bt_host_audio_clear();
    return true;
}
