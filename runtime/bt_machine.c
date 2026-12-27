/* Capcom Black Tiger board model. See bt_machine.h for what it is adapted from.
 *
 * Scheduling: 262 lines of 384 pixel clocks (6 MHz) per frame. Each line runs the main CPU to 384 more cycles, then the
 * sound CPU and the MCU to the same moment. The main CPU's writes that the other two can notice (the sound latch, the
 * sound CPU's reset line, the MCU's latch) first bring them up to the main CPU's clock, so nothing arrives early.
 * Events happen at line starts: line 240 starts VBLANK (the frame is drawn), and lines 112 and 240 raise the main CPU's
 * interrupt. Sound is rendered as the sound CPU runs: before every access to a YM2203 and whenever a chip timer ends. */
#include "bt_machine.h"
#include "bt_mcu.h"
#include "bt_native.h"
#include "bt_ym.h"
#include <math.h>
#include <stdlib.h>
#include <string.h>

#define LINES 262
#define VBLANK_START 240
#define VBLANK_END 16
#define VIS_Y0 16
#define W BT_SCREEN_W
#define H BT_SCREEN_H
#define AUDIO_MAX 4096
#define MIX_SAMPLES 6            /* chip samples (298 kHz) per output sample */
#define MIX_TAPS 128             /* the low-pass filter that takes the chips' rate down (a power of two) */
#define MCU_DIVIDER 9u           /* main CPU cycles (6 MHz) per MCU machine cycle (8 MHz / 12) */

uint64_t rr_bt_native_z80[2], rr_bt_interpreted_z80[2];
uint64_t rr_bt_native_mcu, rr_bt_interpreted_mcu;
int rr_bt_force_reference;

/* Everything that changes while the board runs (plain data: quick states copy it whole). */
typedef struct State {
    Mcs51 mcu;
    uint8_t bg_ram[0x4000];      /* four 4 KB pages seen at $C000 */
    uint8_t ram[0x3000];         /* $D000 text, $D800 palette low, $DC00 palette high, $E000 work, $FE00 sprites */
    uint8_t spr_buf[0x200];
    uint8_t sound_ram[0x800];
    /* board latches */
    uint8_t rom_bank, bg_page, layout, chars_off, bg_off, sprites_off, flip, sound_held;
    uint8_t scroll_x[2], scroll_y[2];
    uint8_t soundlatch, to_mcu, from_mcu, pad;
    /* scheduling */
    int32_t line;
    uint32_t mix_count, mix_at;
    uint64_t lines_total, main_cycles, sound_cycles;
    /* sound */
    uint64_t audio_pos, pcm_hash, frame_number;
    int32_t mix_history[MIX_TAPS];
    uint32_t audio_frames, audio_frame_count;
} State;

static State S;
static z80 Z[2];                 /* BT_CPU_MAIN, BT_CPU_SOUND */
static struct {
    bt_board board;
    bt_regions rom;
    uint8_t *chars, *tiles, *sprites;    /* decoded: one pen per byte */
    int16_t audio[AUDIO_MAX * 2], audio_frame[AUDIO_MAX * 2];
    uint16_t pens[H][W], front[H][W];
    uint32_t framebuffer[W * H];
    int32_t mix_filter[MIX_TAPS];        /* 16.16, sums to MAME's 0.15 */
    uint64_t ram_interpreted[2], rom_interpreted[2];
} M;
static uint8_t g_ports[BT_PORTS];

/* ------------------------------------------------------------------------------------------------ sound */

/* MAME's mix: every output of both chips (FM and the three SSG channels) x0.15 on one speaker. The chips' samples come at
 * 298 kHz with the SSG's square waves unfiltered; a windowed sinc (flat to 18 kHz, down 70 dB from 30 kHz) takes them to
 * 49.7 kHz without folding their harmonics back into the audible range. */
static void mix_filter_init(void)
{
    const double pi = 3.14159265358979323846, cutoff = 24000.0 / (BT_SOUND_CLOCK / 12.0);
    double taps[MIX_TAPS], sum = 0;
    for (int n = 0; n < MIX_TAPS; n++) {
        const double x = n - (MIX_TAPS - 1) / 2.0, w = 2 * pi * n / (MIX_TAPS - 1);
        taps[n] = sin(2 * pi * cutoff * x) / (pi * x) * (0.42 - 0.5 * cos(w) + 0.08 * cos(2 * w));      /* Blackman */
        sum += taps[n];
    }
    for (int n = 0; n < MIX_TAPS; n++) M.mix_filter[n] = (int32_t)lrint(taps[n] / sum * 0.15 * 65536);
}

static void audio_render_to(uint64_t clock)
{
    while (S.audio_pos + BT_YM_STEP <= clock) {
        int32_t sums[256];
        uint64_t left = (clock - S.audio_pos) / BT_YM_STEP;
        const uint32_t n = left > 256 ? 256 : (uint32_t)left;
        memset(sums, 0, n * sizeof *sums);
        S.audio_pos += (uint64_t)n * BT_YM_STEP;
        bt_ym_run(0, sums, n);
        bt_ym_run(1, sums, n);
        for (uint32_t i = 0; i < n; i++) {
            S.mix_history[S.mix_at++ % MIX_TAPS] = sums[i];
            if (++S.mix_count < MIX_SAMPLES) continue;
            S.mix_count = 0;
            int64_t total = 0;
            for (uint32_t k = 0; k < MIX_TAPS; k++) total += (int64_t)S.mix_history[(S.mix_at + k) % MIX_TAPS] * M.mix_filter[k];
            int32_t v = (int32_t)(total >> 16);
            if (v > 32767) v = 32767; else if (v < -32768) v = -32768;
            S.pcm_hash = (S.pcm_hash ^ (uint16_t)v) * 1099511628211ull;
            if (S.audio_frames < AUDIO_MAX) {
                M.audio[S.audio_frames * 2] = M.audio[S.audio_frames * 2 + 1] = (int16_t)v;
                S.audio_frames++;
            }
        }
    }
}

static void ym_irq(int asserted)
{
    if (asserted) z80_assert_irq(&Z[BT_CPU_SOUND], 0xff);
    else z80_clr_irq(&Z[BT_CPU_SOUND]);
}

const int16_t *bt_audio(size_t *samples)
{
    if (samples) *samples = S.audio_frame_count;
    return M.audio_frame;
}
unsigned bt_audio_rate(void) { return BT_AUDIO_RATE; }

static uint8_t sound_read(void *ud, uint16_t a)
{
    (void)ud;
    if (a < 0x8000) return M.rom.audiocpu[a];
    if (a >= 0xc000 && a < 0xc800) return S.sound_ram[a - 0xc000];
    if (a == 0xc800) return S.soundlatch;
    if (a >= 0xe000 && a < 0xe004) { audio_render_to(S.sound_cycles); return bt_ym_read((a >> 1) & 1, a & 1); }
    return 0;
}

static void sound_write(void *ud, uint16_t a, uint8_t d)
{
    (void)ud;
    if (a >= 0xc000 && a < 0xc800) S.sound_ram[a - 0xc000] = d;
    else if (a >= 0xe000 && a < 0xe004) { audio_render_to(S.sound_cycles); bt_ym_write((a >> 1) & 1, a & 1, d); }
}

static uint8_t sound_in(z80 *z, uint16_t port) { (void)z; (void)port; return 0xff; }
static void sound_out(z80 *z, uint16_t port, uint8_t d) { (void)z; (void)port; (void)d; }

/* Run the sound CPU to the moment the main CPU's cycle count names. Held in reset, it only lets the time pass. */
static void sound_sync(uint64_t main_cycles)
{
    const uint64_t target = main_cycles * BT_SOUND_CLOCK / 6000000u;
    while (S.sound_cycles < target) {
        if (S.sound_held) S.sound_cycles = target;
        else S.sound_cycles += z80_step(&Z[BT_CPU_SOUND]);
        if (S.sound_cycles >= bt_ym_next_timer()) audio_render_to(S.sound_cycles);
    }
}

/* ------------------------------------------------------------------------------------------------ MCU */

static void mcu_sync(uint64_t main_cycles) { bt_mcu_run(&S.mcu, M.rom.mcu, main_cycles / MCU_DIVIDER); }
uint8_t bt_mcu_p0_read(void) { bt_mcu_int1(&S.mcu, 0); return S.to_mcu; }
void bt_mcu_p0_write(uint8_t data) { S.from_mcu = data; }
uint32_t bt_mcu_illegal(void) { return S.mcu.illegal; }

/* ------------------------------------------------------------------------------------------------ main CPU bus */

static uint32_t bank_offset(uint16_t a) { return 0x10000u + S.rom_bank * 0x4000u + (a - 0x8000u); }

static uint8_t main_read(void *ud, uint16_t a)
{
    (void)ud;
    if (a < 0x8000) return M.rom.maincpu[a];
    if (a < 0xc000) return M.rom.maincpu[bank_offset(a)];
    if (a < 0xd000) return S.bg_ram[S.bg_page * 0x1000u + (a - 0xc000u)];
    return S.ram[a - 0xd000];
}

static void main_write(void *ud, uint16_t a, uint8_t d)
{
    (void)ud;
    if (a < 0xc000) return;
    if (a < 0xd000) S.bg_ram[S.bg_page * 0x1000u + (a - 0xc000u)] = d;
    else S.ram[a - 0xd000] = d;
}

uint8_t bt_main_peek(uint16_t a) { return main_read(NULL, a); }
void bt_main_poke(uint16_t a, uint8_t v) { main_write(NULL, a, v); }

static uint8_t main_in(z80 *z, uint16_t port)
{
    (void)z;
    port &= 0xff;
    if (port == 0) {
        const int vblank = S.line >= VBLANK_START || S.line < VBLANK_END;
        return (uint8_t)((g_ports[BT_IN0] & ~0x08) | (vblank ? 0x08 : 0));
    }
    if (port < BT_PORTS) return g_ports[port];
    if (port == 7) { mcu_sync(S.main_cycles); return S.from_mcu; }
    return 0;
}

static void main_out(z80 *z, uint16_t port, uint8_t d)
{
    (void)z;
    switch (port & 0xff) {
    case 0x00: sound_sync(S.main_cycles); S.soundlatch = d; break;
    case 0x01: S.rom_bank = d & 0x0f; break;
    case 0x03: break;                                               /* coin lockout */
    case 0x04:
        if (((d >> 5) & 1) != S.sound_held) {
            sound_sync(S.main_cycles);
            S.sound_held = (d >> 5) & 1;
            z80_reset(&Z[BT_CPU_SOUND]);
        }
        S.flip = (d >> 6) & 1;
        S.chars_off = (d >> 7) & 1;
        break;
    case 0x06: memcpy(S.spr_buf, S.ram + 0x2e00, sizeof S.spr_buf); break;
    case 0x07: mcu_sync(S.main_cycles); S.to_mcu = d; bt_mcu_int1(&S.mcu, 1); break;
    case 0x08: case 0x09: S.scroll_x[port & 1] = d; break;
    case 0x0a: case 0x0b: S.scroll_y[port & 1] = d; break;
    case 0x0c: S.bg_off = (d >> 1) & 1; S.sprites_off = (d >> 2) & 1; break;
    case 0x0d: S.bg_page = d & 3; break;
    case 0x0e: S.layout = d & 1; break;
    default: break;
    }
}

/* ------------------------------------------------------------------------------------------------ code views */

int rr_bt_z80_code_location(int cpu, uint16_t pc, uint32_t *offset)
{
    if (pc < 0x8000) { *offset = pc; return 1; }
    if (cpu == BT_CPU_MAIN && pc < 0xc000) { *offset = bank_offset(pc); return 1; }
    return 0;
}

int rr_bt_z80_code_byte(int cpu, uint16_t pc, uint8_t *byte)
{
    if (cpu == BT_CPU_MAIN) { *byte = main_read(NULL, pc); return 1; }
    if (pc < 0x8000) { *byte = M.rom.audiocpu[pc]; return 1; }
    if (pc >= 0xc000 && pc < 0xc800) { *byte = S.sound_ram[pc - 0xc000]; return 1; }
    return 0;
}

void rr_bt_z80_note_fallback(int cpu, uint16_t pc)
{
    ++rr_bt_interpreted_z80[cpu];
    ++(pc < (cpu == BT_CPU_MAIN ? 0xc000 : 0x8000) ? M.rom_interpreted : M.ram_interpreted)[cpu];
}

void bt_fallback_report(FILE *file)
{
    fprintf(file, "\"mcu_illegal\": %u, \"fallbacks\": {", S.mcu.illegal);
    for (int cpu = 0; cpu < 2; cpu++)
        fprintf(file, "\"%s\": {\"rom_instructions\": %llu, \"ram_instructions\": %llu}, ", cpu ? "sound" : "main",
                (unsigned long long)M.rom_interpreted[cpu], (unsigned long long)M.ram_interpreted[cpu]);
    fprintf(file, "\"mcu\": ");
    bt_mcu_fallback_json(file);
    fprintf(file, "}");
}

/* ------------------------------------------------------------------------------------------------ graphics */

/* Four pixels of two planes: pen bit 0 from the byte's high nibble, bit 1 from its low nibble (MAME's {4, 0}). */
static void decode_pair(uint8_t byte, int shift, uint8_t *out)
{
    for (int x = 0; x < 4; x++)
        out[x] |= (uint8_t)((((byte >> (3 - x)) & 1) << (shift + 1)) | (((byte >> (7 - x)) & 1) << shift));
}

static uint8_t *decode_16x16(const uint8_t *rom, size_t size)
{
    const size_t half = size / 2, count = half / 64;
    uint8_t *out = (uint8_t *)calloc(count, 256);
    if (!out) return NULL;
    for (size_t n = 0; n < count; n++)
        for (int y = 0; y < 16; y++)
            for (int col = 0; col < 4; col++) {
                const size_t at = n * 64 + (size_t)(col >> 1) * 32 + (size_t)y * 2 + (size_t)(col & 1);
                decode_pair(rom[at], 0, out + n * 256 + y * 16 + col * 4);
                decode_pair(rom[at + half], 2, out + n * 256 + y * 16 + col * 4);
            }
    return out;
}

static int decode_gfx(void)
{
    M.chars = (uint8_t *)calloc(2048, 64);
    M.tiles = decode_16x16(M.rom.tiles, 0x40000);
    M.sprites = decode_16x16(M.rom.sprites, 0x40000);
    if (!M.chars || !M.tiles || !M.sprites) return 0;
    for (int n = 0; n < 2048; n++)
        for (int y = 0; y < 8; y++)
            for (int col = 0; col < 2; col++) decode_pair(M.rom.chars[n * 16 + y * 2 + col], 0, M.chars + n * 64 + y * 8 + col * 4);
    return 1;
}

/* The scrolling layer: its back half goes to the picture, its front half (drawn over the sprites) to M.front, 0xffff
 * where it shows nothing. Colours 0-1 put pens 0-11 in front, 2-3 pens 0-7, 4-5 pens 0-3, the rest none; pen 15 is
 * always transparent (MAME's transmasks). */
static void draw_background(void)
{
    static const uint8_t front_pens[16] = {12, 12, 8, 8, 4, 4, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0};
    const unsigned scroll_x = S.scroll_x[0] | S.scroll_x[1] << 8, scroll_y = S.scroll_y[0] | S.scroll_y[1] << 8;
    const unsigned cols = S.layout ? 128 : 64, rows = S.layout ? 64 : 128;
    for (int y = 0; y < H; y++) {
        const unsigned sy = (unsigned)(y + VIS_Y0) + scroll_y, row = (sy >> 4) & (rows - 1);
        for (int x = 0; x < W;) {
            const unsigned sx = (unsigned)x + scroll_x, col = (sx >> 4) & (cols - 1);
            const unsigned index = S.layout ? (col & 15) + ((row & 15) << 4) + ((col & 0x70) << 4) + ((row & 0x30) << 7)
                                            : (col & 15) + ((row & 15) << 4) + ((col & 0x30) << 4) + ((row & 0x70) << 6);
            const uint8_t attr = S.bg_ram[index * 2 + 1];
            const unsigned color = (attr >> 3) & 15, flip = attr & 0x80 ? 15 : 0;
            const uint8_t *gfx = M.tiles + (S.bg_ram[index * 2] | (attr & 7u) << 8) * 256u + (sy & 15) * 16;
            for (unsigned px = sx & 15; px < 16 && x < W; px++, x++) {
                const unsigned pen = gfx[px ^ flip];
                M.front[y][x] = 0xffff;
                if (pen < front_pens[color]) M.front[y][x] = (uint16_t)(color * 16 + pen);
                if (pen != 15) M.pens[y][x] = (uint16_t)(color * 16 + pen);
            }
        }
    }
}

/* MAME draws the back half without the front pens; the front half covers those pixels, sprite or not, so drawing them
 * in the back as well changes nothing. */
static void draw_sprites(void)
{
    for (int offs = 0x200 - 4; offs >= 0; offs -= 4) {
        const uint8_t *s = S.spr_buf + offs;
        const int attr = s[1], sx = s[3] - ((attr & 0x10) << 4), sy = s[2] - VIS_Y0, flip = attr & 8 ? 15 : 0;
        const uint8_t *gfx = M.sprites + (s[0] | (attr & 0xe0) << 3) * 256;
        const int pal = 0x200 + (attr & 7) * 16;
        for (int y = 0; y < 16; y++) {
            if (sy + y < 0 || sy + y >= H) continue;
            for (int x = 0; x < 16; x++) {
                const int pen = gfx[y * 16 + (x ^ flip)];
                if (pen != 15 && sx + x >= 0 && sx + x < W) M.pens[sy + y][sx + x] = (uint16_t)(pal + pen);
            }
        }
    }
}

static void draw_text(void)
{
    for (int row = VIS_Y0 / 8; row < (VIS_Y0 + H) / 8; row++)
        for (int col = 0; col < 32; col++) {
            const uint8_t attr = S.ram[0x400 + row * 32 + col];
            const uint8_t *gfx = M.chars + (S.ram[row * 32 + col] | (attr & 0xe0) << 3) * 64;
            const int pal = 0x300 + (attr & 0x1f) * 4;
            for (int y = 0; y < 8; y++)
                for (int x = 0; x < 8; x++)
                    if (gfx[y * 8 + x] != 3) M.pens[row * 8 - VIS_Y0 + y][col * 8 + x] = (uint16_t)(pal + gfx[y * 8 + x]);
        }
}

static void render_frame(void)
{
    for (int y = 0; y < H; y++)
        for (int x = 0; x < W; x++) M.pens[y][x] = 1023;
    if (!S.bg_off) draw_background();
    if (!S.sprites_off) draw_sprites();
    if (!S.bg_off)
        for (int n = 0; n < W * H; n++)
            if (M.front[0][n] != 0xffff) M.pens[0][n] = M.front[0][n];
    if (!S.chars_off) draw_text();
    uint32_t palette[1024];
    for (int n = 0; n < 1024; n++) {                                 /* xBRG_444 */
        const unsigned low = S.ram[0x800 + n], high = S.ram[0xc00 + n];
        palette[n] = ((low >> 4) * 0x11u) << 16 | ((low & 15) * 0x11u) << 8 | (high & 15) * 0x11u;
    }
    /* A flipped screen is the same picture turned half round: every layer flips about the visible area's centre. */
    for (int n = 0; n < W * H; n++) M.framebuffer[S.flip ? W * H - 1 - n : n] = palette[M.pens[0][n]];
}

const uint32_t *bt_framebuffer(void) { return M.framebuffer; }

/* ------------------------------------------------------------------------------------------------ frame */

static void run_line(void)
{
    const uint64_t target = ++S.lines_total * 384u;
    while (S.main_cycles < target) S.main_cycles += z80_step(&Z[BT_CPU_MAIN]);
    sound_sync(target);
    mcu_sync(target);
}

void bt_run_frame(void)
{
    int drawn = 0;
    do {
        if (S.line == VBLANK_START) { render_frame(); drawn = 1; }
        if (S.line == 112 || S.line == VBLANK_START) z80_pulse_irq(&Z[BT_CPU_MAIN], 0xff);
        run_line();
        S.line = (S.line + 1) % LINES;
    } while (!drawn || S.line != VBLANK_START);
    audio_render_to(S.sound_cycles);
    memcpy(M.audio_frame, M.audio, (size_t)S.audio_frames * 2 * sizeof(int16_t));
    S.audio_frame_count = S.audio_frames;
    S.audio_frames = 0;
    S.frame_number++;
}

uint64_t bt_frame_number(void) { return S.frame_number; }

void bt_set_port(int port, uint8_t value) { if (port >= 0 && port < BT_PORTS) g_ports[port] = value; }
uint8_t bt_port_default(int port) { return port == BT_DSW2 ? 0x6f : 0xff; }      /* DSW2: normal difficulty, upright */

/* ------------------------------------------------------------------------------------------------ hashes */

static uint64_t fnv(uint64_t hash, const void *data, size_t size)
{
    const uint8_t *bytes = (const uint8_t *)data;
    for (size_t i = 0; i < size; i++) { hash ^= bytes[i]; hash *= 0x100000001b3ull; }
    return hash;
}

void bt_cpu_state_get(bt_cpu_state *s)
{
    const z80 *m = &Z[BT_CPU_MAIN];
    memset(s, 0, sizeof *s);
    s->main_pc = m->pc; s->main_sp = m->sp; s->main_af = m->af; s->main_bc = m->bc; s->main_de = m->de; s->main_hl = m->hl;
    s->sound_pc = Z[BT_CPU_SOUND].pc; s->sound_sp = Z[BT_CPU_SOUND].sp;
    s->mcu_pc = S.mcu.pc;
    s->main_bank = S.rom_bank;
}

uint64_t bt_cpu_hash(void)
{
    uint64_t h = 0xcbf29ce484222325ull;
    for (int n = 0; n < 2; n++) {
        const z80 *z = &Z[n];
        const uint16_t w[] = {z->pc, z->sp, z->ix, z->iy, z->af, z->bc, z->de, z->hl, z->a_f_, z->b_c_, z->d_e_, z->h_l_, z->mem_ptr,
                              (uint16_t)((z->i << 8) | z->r), (uint16_t)((z->interrupt_mode << 8) | z->irq_pending),
                              (uint16_t)(z->iff1 | (z->iff2 << 1) | (z->halted << 2) | (z->iff_delay << 3))};
        h = fnv(h, w, sizeof w);
    }
    h = fnv(h, &S.main_cycles, sizeof S.main_cycles);
    h = fnv(h, &S.sound_cycles, sizeof S.sound_cycles);
    return fnv(h, &S.mcu, sizeof S.mcu);
}

uint64_t bt_ram_hash(void)
{
    return fnv(0xcbf29ce484222325ull, S.bg_ram, offsetof(State, line) - offsetof(State, bg_ram));
}
uint64_t bt_pcm_hash(void) { return S.pcm_hash; }

/* ------------------------------------------------------------------------------------------------ states */

#define STATE_MAGIC 0x3152454749544b42ull    /* "BKTIGER1" */
typedef struct StateHeader { uint64_t magic; uint32_t state_size, z80_size, ym_size, pad; } StateHeader;

static void connect(z80 *z, int cpu)
{
    z->read_byte = cpu ? sound_read : main_read;
    z->write_byte = cpu ? sound_write : main_write;
    z->port_in = cpu ? sound_in : main_in;
    z->port_out = cpu ? sound_out : main_out;
    z->userdata = (void *)(intptr_t)cpu;
}

size_t bt_state_save(uint8_t *buffer, size_t capacity)
{
    const size_t ym = bt_ym_save(NULL, 0), need = sizeof(StateHeader) + sizeof S + sizeof Z + ym;
    if (!buffer) return need;
    if (capacity < need) return 0;
    const StateHeader h = {STATE_MAGIC, (uint32_t)sizeof S, (uint32_t)sizeof Z, (uint32_t)ym, 0};
    z80 cpus[2];
    memcpy(cpus, Z, sizeof Z);
    for (int n = 0; n < 2; n++) {                                    /* (no addresses of this run in a file) */
        cpus[n].read_byte = NULL; cpus[n].write_byte = NULL; cpus[n].port_in = NULL; cpus[n].port_out = NULL;
        cpus[n].userdata = NULL;
    }
    memcpy(buffer, &h, sizeof h);
    memcpy(buffer + sizeof h, &S, sizeof S);
    memcpy(buffer + sizeof h + sizeof S, cpus, sizeof cpus);
    return bt_ym_save(buffer + sizeof h + sizeof S + sizeof Z, ym) == ym ? need : 0;
}

int bt_state_load(const uint8_t *buffer, size_t size)
{
    StateHeader h;
    if (!buffer || size < sizeof h) return 0;
    memcpy(&h, buffer, sizeof h);
    if (h.magic != STATE_MAGIC || h.state_size != sizeof S || h.z80_size != sizeof Z
        || size != sizeof h + sizeof S + sizeof Z + h.ym_size)
        return 0;
    if (!bt_ym_load(buffer + sizeof h + sizeof S + sizeof Z, h.ym_size)) return 0;
    memcpy(&S, buffer + sizeof h, sizeof S);
    memcpy(Z, buffer + sizeof h + sizeof S, sizeof Z);
    connect(&Z[BT_CPU_MAIN], BT_CPU_MAIN);
    connect(&Z[BT_CPU_SOUND], BT_CPU_SOUND);
    return 1;
}

/* ------------------------------------------------------------------------------------------------ board text, init */

int bt_board_parse(bt_board *board, const char *text, char *error, size_t error_size)
{
    memset(board, 0, sizeof *board);
    for (const char *p = text; p && *p; p = strchr(p, '\n') ? strchr(p, '\n') + 1 : NULL) {
        sscanf(p, "set %31s", board->set);
        sscanf(p, "rotation %d", &board->rotation);
    }
    if (board->set[0]) return 0;
    if (error && error_size) snprintf(error, error_size, "board.txt has no set");
    return -1;
}

void bt_reset(void)
{
    memset(&S, 0, sizeof S);
    for (int n = 0; n < 2; n++) { z80_init(&Z[n]); Z[n].ix = Z[n].iy = 0xffff; connect(&Z[n], n); }      /* (MAME's power-on values) */
    bt_mcu_reset(&S.mcu);
    bt_ym_reset();
    memset(M.framebuffer, 0, sizeof M.framebuffer);
}

int bt_init(const bt_board *board, const bt_regions *r)
{
    if (!board || !r) return -1;
    if (r->maincpu_size < 0x50000 || r->audiocpu_size < 0x8000 || r->mcu_size < 0x1000 || r->chars_size < 0x8000
        || r->tiles_size < 0x40000 || r->sprites_size < 0x40000)
        return -1;
    M.board = *board;
    M.rom = *r;
    if (!decode_gfx()) return -1;
    for (int p = 0; p < BT_PORTS; p++) g_ports[p] = bt_port_default(p);
    bt_ym_set_irq(ym_irq);
    mix_filter_init();
    bt_reset();
    return 0;
}

void bt_shutdown(void)
{
    free(M.chars); free(M.tiles); free(M.sprites);
    M.chars = M.tiles = M.sprites = NULL;
}
