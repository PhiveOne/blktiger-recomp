/* bt_runner.c - the program of the Capcom Black Tiger port: the recomp family's runner (rh_runner.c, the C:\agent recomp
 * ports' shared window and loop) around the board model and its native Z80 and i8751 code, and the headless runs the
 * pipeline, refine and verify steps use.
 *
 * License: GPL-3.0-or-later. From ajax-recomp's ajax_runner.c, with the same command line. The board's own parts here: the
 * cabinet's controls, the DIP switches (the menu's DIP switches page, settings.ini [dips]), the high scores the game keeps
 * in RAM (ram_scores.h), cheats on the main CPU's RAM ($E000-$FFFF; its ROM is translated, so ROM codes are refused).
 * Nothing is written beside the game unless the player changes settings, saves a state, takes a title screen (F12), or the
 * game's high-score table changes (saves/<set>.hi). */
#ifndef SDL_MAIN_HANDLED
#define SDL_MAIN_HANDLED
#endif
#include <SDL3/SDL.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#ifdef _WIN32
#include <direct.h>
#define make_dir(p) _mkdir(p)
#else
#include <sys/stat.h>
#define make_dir(p) mkdir(p, 0755)
#endif

#include "miniz.h"
#include "bt_game.h"
#include "bt_host.h"
#include "bt_machine.h"
#include "rh_headless.h"
#include "rh_runner.h"

/* High scores the game keeps only in RAM (ram_scores.h), kept in saves/<set>.hi: the rows come from the game header. */
#define RAM_SCORES_PEEK(a) bt_main_peek((uint16_t)(a))
#define RAM_SCORES_POKE(a, v) bt_main_poke((uint16_t)(a), (v))
#include "ram_scores.h"
#ifdef BT_HISCORE
static const RamScoreRow score_rows[] = {BT_HISCORE};
#define SCORE_ROW_COUNT ((int)(sizeof score_rows / sizeof *score_rows))
#else
#define score_rows ((const RamScoreRow *)NULL)
#define SCORE_ROW_COUNT 0
#endif

#define AUDIO_RATE 48000


static char s_base[1024];
static char s_path_buf[4][1200];
static int s_path_next;
static const char *exe_relative(const char *name) {
    char *out = s_path_buf[s_path_next++ & 3];
    snprintf(out, sizeof s_path_buf[0], "%s%s", s_base, name);
    return out;
}

/* ------------------------------------------------------------ frames and the report */

static uint32_t s_frame;
static int s_diagnostics;
static uint64_t s_image_hash = RH_HASH_START, s_pcm_hash = RH_HASH_START, s_samples, s_nonzero;
static unsigned s_nonuniform;
static const char *s_capture_dir;
static unsigned s_capture_every = 600;
static FILE *s_wav;
static uint32_t s_wav_samples;
static int s_wav_chip; /* --wav-chip: the board's own stereo mix at its rate (state and verify checks) */

uint32_t bt_host_frame_index(void) { return s_frame; }
void bt_host_restore_frame(uint32_t value) {
    s_frame = value;
    rh_script_restart();
    if (value) ram_scores_rebase();
    else ram_scores_reset(); /* (a state loaded, or the board reset) */
}

static void wav_header(void) {
    const uint16_t channels = 2;
    const uint32_t rate = s_wav_chip ? bt_audio_rate() : AUDIO_RATE, bytes = s_wav_samples * 2u * channels;
    uint8_t h[44];
    const uint32_t v[] = {36u + bytes, 16, rate, rate * 2u * channels, bytes};
    memcpy(h, "RIFF", 4), memcpy(h + 8, "WAVEfmt ", 8), memcpy(h + 36, "data", 4);
    for (int b = 0; b < 4; b++) h[4 + b] = (uint8_t)(v[0] >> 8 * b), h[16 + b] = (uint8_t)(v[1] >> 8 * b);
    h[20] = 1, h[21] = 0, h[22] = (uint8_t)channels, h[23] = 0;
    for (int b = 0; b < 4; b++) h[24 + b] = (uint8_t)(v[2] >> 8 * b), h[28 + b] = (uint8_t)(v[3] >> 8 * b);
    h[32] = (uint8_t)(2 * channels), h[33] = 0, h[34] = 16, h[35] = 0;
    for (int b = 0; b < 4; b++) h[40 + b] = (uint8_t)(v[4] >> 8 * b);
    fseek(s_wav, 0, SEEK_SET);
    fwrite(h, 1, sizeof h, s_wav);
}

/* One board frame. With a report: the picture and the sound hashed. */
static void step_frame(void) {
    bt_run_frame();
    s_frame++;
    if (s_diagnostics) {
        size_t n = 0;
        const int16_t *pcm = bt_audio(&n);
        const uint32_t *px = bt_framebuffer();
        rh_hash_pixels(&s_image_hash, px, BT_SCREEN_W * BT_SCREEN_H);
        s_nonuniform += !rh_picture_uniform(px, BT_SCREEN_W * BT_SCREEN_H);
        rh_hash_samples(&s_pcm_hash, pcm, n * 2, &s_samples, &s_nonzero); /* (n: stereo frames) */
    }
    if (s_wav && s_wav_chip) {
        size_t n = 0;
        const int16_t *chip = bt_audio(&n);
        fwrite(chip, 4, n, s_wav);
        s_wav_samples += (uint32_t)n;
    } else if (s_wav) {
        static int16_t heard[8192];
        const size_t n = bt_host_audio(heard, sizeof heard / sizeof *heard);
        fwrite(heard, 4, n / 2, s_wav);
        s_wav_samples += (uint32_t)(n / 2);
    }
    rh_capture(s_capture_dir, s_capture_every, s_frame, bt_host_pixels(), bt_host_visible_width(),
               bt_host_visible_height(), bt_host_visible_width());
}

static int write_report(const char *path) {
    FILE *f = fopen(path, "wb");
    if (!f) return 0;
    bt_cpu_state cpu;
    bt_cpu_state_get(&cpu);
    const uint64_t *native = rr_bt_native_z80, *interpreted = rr_bt_interpreted_z80;
    fprintf(f,
            "{\"stage\":\"blktiger\",\"set\":\"%s\",\"frames\":%u,\"native_main\":%llu,\"interpreted_main\":%llu,"
            "\"native_sound\":%llu,\"interpreted_sound\":%llu,\"native_mcu\":%llu,\"interpreted_mcu\":%llu,"
            "\"reference\":%s,\"pc\":%u,\"sound_pc\":%u,\"mcu_pc\":%u,"
            "\"image_hash\":\"%016llx\",\"pcm_hash\":\"%016llx\",\"pcm_samples\":%llu,\"nonzero_samples\":%llu,"
            "\"nonuniform_frames\":%u,\"rotation\":%d,\"cpu_hash\":\"%016llx\",\"ram_hash\":\"%016llx\",",
            BT_SET, s_frame, (unsigned long long)native[0], (unsigned long long)interpreted[0], (unsigned long long)native[1],
            (unsigned long long)interpreted[1], (unsigned long long)rr_bt_native_mcu, (unsigned long long)rr_bt_interpreted_mcu,
            rr_bt_force_reference ? "true" : "false", cpu.main_pc, cpu.sound_pc, cpu.mcu_pc, (unsigned long long)s_image_hash,
            (unsigned long long)s_pcm_hash, (unsigned long long)s_samples, (unsigned long long)s_nonzero, s_nonuniform,
            BT_ROTATION, (unsigned long long)bt_cpu_hash(), (unsigned long long)bt_ram_hash());
    bt_fallback_report(f);
    fputs("}\n", f);
    const int ok = !ferror(f);
    return fclose(f) == 0 && ok;
}

/* ------------------------------------------------------------ cheats: the main CPU's RAM */

/* $E000-$FFFF: the work RAM and the sprite list. The ROM runs translated, so a ROM patch would not take effect: codes
 * elsewhere are refused (they read as nothing mapped). */
#define CHEAT_RAM 0xE000u
static int cheat_read(uint32_t a) { return a >= CHEAT_RAM && a < 0x10000 ? bt_main_peek((uint16_t)a) : -1; }
static void cheat_write(uint32_t a, uint8_t v) {
    if (a >= CHEAT_RAM && a < 0x10000) bt_main_poke((uint16_t)a, v);
}

/* --dump-ram F:FILE: the main CPU's RAM the cheats can reach, $E000-$FFFF, to a file (finding cheat addresses) */
static struct { unsigned frame; char path[700]; } s_dumps[8];
static int s_dump_count;
static void dump_ram(const char *path, unsigned at_frame) {
    uint8_t buf[0x10000 - CHEAT_RAM];
    for (unsigned a = CHEAT_RAM; a < 0x10000; a++) buf[a - CHEAT_RAM] = bt_main_peek((uint16_t)a);
    FILE *f = fopen(path, "wb");
    if (!f) {
        fprintf(stderr, "[dump-ram] cannot write %s\n", path);
        return;
    }
    fwrite(buf, 1, sizeof buf, f);
    fclose(f);
    fprintf(stderr, "[dump-ram] %s: main RAM $E000-$FFFF at frame %u\n", path, at_frame);
}

/* ------------------------------------------------------------ DIP switches: the menu's page, settings.ini [dips] */

enum { MAX_DIPS = 32 };
static RhMenuExtra s_dip_rows[MAX_DIPS];
static int s_dip_nrows;
static uint16_t s_dips_read[3];
static int s_dips_saved;
static int dip_get(int id) {
    const int s = bt_host_dip_setting(id);
    return s < 0 ? 0 : s;
}
static void dip_set(int id, int v) { bt_host_dip_select(id, v); }
static void dip_rows(void) {
    s_dip_nrows = 0;
    for (int i = 0; i < bt_host_dip_count() && s_dip_nrows < MAX_DIPS; i++) {
        const BtDip *d = bt_host_dip(i);
        s_dip_rows[s_dip_nrows++] = (RhMenuExtra){"DIP switches", d->name, "One of the board's DIP switches, as MAME names it.",
                                                  d->labels, d->count, dip_get, dip_set, i};
    }
}
static void extra_read(const char *section, const char *key, const char *value) {
    if (strcmp(section, "dips")) return;
    const int port = !strcmp(key, "DSWA") ? 0 : !strcmp(key, "DSWB") ? 1 : !strcmp(key, "DSWC") ? 2 : -1;
    if (port < 0) return;
    s_dips_read[port] = (uint16_t)strtoul(value, NULL, 16);
    s_dips_saved = 1;
}
static void extra_write(FILE *f) {
    uint16_t v[3];
    bt_host_dip_values(v);
    fprintf(f, "[dips]\n; the board's DIP switches (menu: DIP switches), raw port values\nDSWA = %04x\nDSWB = %04x\nDSWC = %04x\n\n",
            v[0], v[1], v[2]);
}

/* ------------------------------------------------------------ the board as the runner sees it */

static void machine_frame(const uint32_t masks[RH_MAX_PLAYERS]) {
    /* (rh_config's controls B1-B6, Start, Coin, Up, Down, Left, Right are the host pad bits 0-11, in that order) */
    uint16_t pads[4];
    for (int n = 0; n < 4; n++) pads[n] = (uint16_t)(masks[n] & 0xFFF);
    bt_host_apply_pads(pads);
    step_frame();
    ram_scores_frame();
}
static const uint32_t *machine_picture(int *w, int *h) {
    *w = bt_host_visible_width(), *h = bt_host_visible_height();
    return bt_host_pixels();
}
static void machine_shape(int aspect, int *w, int *h) {
    *h = bt_host_visible_height();
    *w = aspect ? bt_host_visible_width() : bt_host_display_width();
}
static size_t machine_audio(int16_t *out, size_t cap) { return bt_host_audio(out, cap); }
static void *machine_state_image(size_t *size) { return bt_host_state_capture(size); }
static int machine_state_apply(const void *data, size_t size) { return bt_host_state_restore(data, size); }
static int machine_state_save(const char *path) { return bt_host_state_save_file(path); }
static int machine_state_load(const char *path) { return bt_host_state_load_file(path); }

/* The controls the game's input table uses (player 1's) */
static uint32_t game_controls(void) {
    static const BtInput table[] = {BT_INPUT_TABLE};
    uint32_t mask = 1u << RH_START | 1u << RH_COIN;
    for (size_t i = 0; i < sizeof table / sizeof *table; i++)
        if (table[i].action < 12) mask |= 1u << table[i].action;
    return mask;
}

/* The performance overlay's Native row (instructions of the three processors) */
static void machine_execution(uint64_t *native, uint64_t *interpreted) {
    *native = rr_bt_native_z80[0] + rr_bt_native_z80[1] + rr_bt_native_mcu;
    *interpreted = rr_bt_interpreted_z80[0] + rr_bt_interpreted_z80[1] + rr_bt_interpreted_mcu;
}

static int play(int fullscreen) {
    static const RhCheatBus bus = {cheat_read, cheat_write, 1, "E2A1:09"};
    dip_rows();
    static RhMachine m;
    m.title = BT_TITLE, m.id = BT_SET, m.frame_seconds = BT_FRAME_SECONDS, m.players = BT_PLAYERS;
    m.controls = game_controls();
    m.display_features = RH_MENU_ROTATE;
    m.picture = machine_picture, m.shape = machine_shape, m.frame = machine_frame, m.audio = machine_audio;
    m.state_image = machine_state_image, m.state_apply = machine_state_apply;
    m.state_save = machine_state_save, m.state_load = machine_state_load, m.reset = bt_host_reset_machine;
    m.execution = machine_execution;
    m.cheats = &bus, m.extras = s_dip_rows, m.nextras = s_dip_nrows;
    return rh_runner_play(&m, fullscreen);
}

/* ------------------------------------------------------------ startup */

static void usage(void) {
    fprintf(stderr,
            "%s (Capcom Black Tiger board recompilation)\n"
            "  --pack FILE          board.pack to run (default: beside the executable)\n"
            "  --headless --frames N  run without a window\n"
            "  --script FILE        scripted pads: 'frame p1 p2' (hex host pad bits)\n"
            "  --report FILE        JSON report with native/interpreted counts and fallback observations\n"
            "  --reference          run the three CPUs on their interpreters\n"
            "  --dips A,B,C         DIP switch banks (DSW1, DSW2, DSW3) for this run\n"
            "  --hiscore FILE       keep the high scores the game holds in RAM in FILE (headless; a window has saves/<set>.hi)\n"
            "  --poke F:ADDR:BYTE   write a byte of memory before frame F (headless, hexadecimal address and byte)\n"
            "  --dump-ram F:FILE    write the main CPU's RAM $E000-$FFFF to FILE at frame F (headless)\n"
            "  --load-state FILE / --save-state FILE\n"
            "  --capture DIR [--capture-every N]  BMP frames (headless)\n"
            "  --rotate N           turn the picture: 0 none, 1 clockwise 90, 2 180, 3 counter-clockwise 90\n"
            "  --wav FILE             the sound as heard: 48 kHz stereo WAV (headless)\n"
            "  --wav-chip FILE        the board's own stereo mix at 49,715 Hz (headless)\n"
            "  --vulkan, --d3d, --d3d11, --opengl  the renderer to try in this run (--d3d: Direct3D 12)\n"
            "  -f, --fullscreen     start in fullscreen\n",
            BT_TITLE);
}

static int uncompress_zlib(uint8_t *dst, unsigned long *dst_len, const uint8_t *src, unsigned long src_len) {
    mz_ulong n = (mz_ulong)*dst_len;
    const int status = mz_uncompress(dst, &n, src, (mz_ulong)src_len);
    *dst_len = (unsigned long)n;
    return status == MZ_OK ? 0 : -1;
}

static int execute(int argc, char **argv) {
    int headless = 0, frames = 0, dips_given = 0, rotate = -1, fullscreen = 0, poke_count = 0;
    const char *pack_path = NULL, *report_path = NULL, *save_path = NULL, *load_path = NULL, *hiscore_path = NULL;
    uint16_t dips[3] = {0};
    struct { unsigned frame; uint32_t address; uint8_t value; } pokes[32];
    for (int i = 1; i < argc; i++) {
        const int more = i + 1 < argc;
        if (!strcmp(argv[i], "--headless")) headless = 1;
        else if (more && !strcmp(argv[i], "--frames")) frames = atoi(argv[++i]);
        else if (more && !strcmp(argv[i], "--pack")) pack_path = argv[++i];
        else if (more && !strcmp(argv[i], "--report")) report_path = argv[++i];
        else if (!strcmp(argv[i], "--reference")) rr_bt_force_reference = 1;
        else if (more && !strcmp(argv[i], "--save-state")) save_path = argv[++i];
        else if (more && !strcmp(argv[i], "--load-state")) load_path = argv[++i];
        else if (more && !strcmp(argv[i], "--hiscore")) hiscore_path = argv[++i];
        else if (more && !strcmp(argv[i], "--poke")) {
            unsigned at, address, value;
            if (poke_count == 32 || sscanf(argv[++i], "%u:%x:%x", &at, &address, &value) != 3 || value > 0xff) return 2;
            pokes[poke_count].frame = at, pokes[poke_count].address = address, pokes[poke_count++].value = (uint8_t)value;
        } else if (more && !strcmp(argv[i], "--dips")) {
            int a = 0, b = 0, c = 0;
            if (sscanf(argv[++i], "%i,%i,%i", &a, &b, &c) < 2 || (a | b | c) > 0xffff || a < 0 || b < 0 || c < 0) return 2;
            dips[0] = (uint16_t)a, dips[1] = (uint16_t)b, dips[2] = (uint16_t)c, dips_given = 1;
        } else if (more && !strcmp(argv[i], "--dump-ram")) {
            unsigned at;
            const char *colon = strchr(argv[i + 1], ':');
            if (s_dump_count == 8 || !colon || colon == argv[i + 1] || sscanf(argv[i + 1], "%u", &at) != 1) return 2;
            snprintf(s_dumps[s_dump_count].path, sizeof s_dumps[s_dump_count].path, "%s", colon + 1);
            s_dumps[s_dump_count++].frame = at, i++;
        } else if (more && !strcmp(argv[i], "--capture")) s_capture_dir = argv[++i];
        else if (more && !strcmp(argv[i], "--rotate")) rotate = atoi(argv[++i]) & 3;
        else if (more && (!strcmp(argv[i], "--wav") || !strcmp(argv[i], "--wav-chip"))) {
            s_wav_chip = !strcmp(argv[i], "--wav-chip");
            if (!(s_wav = fopen(argv[++i], "wb"))) return 2;
            wav_header();
        } else if (more && !strcmp(argv[i], "--capture-every")) s_capture_every = (unsigned)atoi(argv[++i]);
        else if (more && !strcmp(argv[i], "--script")) {
            if (!rh_script_load(argv[++i], 4)) return 2;
        } else if (!strcmp(argv[i], "-f") || !strcmp(argv[i], "--fullscreen")) fullscreen = 1;
        else if (!strcmp(argv[i], "--help") || !strcmp(argv[i], "-h")) {
            usage();
            return 0;
        } else {
            usage();
            return 2;
        }
    }
    if (frames < 0 || frames > 10000000 || !s_capture_every || (headless && !frames)) {
        usage();
        return 2;
    }
    s_diagnostics = report_path != NULL;
    
    const char *base = SDL_GetBasePath();    /* (SDL3: owned by SDL — do not free) */
    snprintf(s_base, sizeof s_base, "%s", base ? base : "");
    if (!pack_path) pack_path = exe_relative("board.pack");
    /* (SDL3 has no timer subsystem — SDL_GetTicks & co. need no init; rh_runner_play brings up
     * VIDEO/AUDIO/GAMEPAD itself) */
    static const char *const names[] = {"board.txt", "maincpu.bin", "audiocpu.bin", "mcu.bin", "chars.bin", "tiles.bin", "sprites.bin"};
    enum { REGIONS = sizeof names / sizeof *names };
    RhRegion r[REGIONS];
    uint8_t *content = NULL;
    if (!rh_pack_read(pack_path, "BTZ1", "BTIGPACK", uncompress_zlib, &content, r, names, REGIONS)) {
        fprintf(stderr, "Cannot read the game's data: %s\n", pack_path);
        SDL_Quit();
        return 3;
    }
    for (int n = 0; n < REGIONS; n++)
        if (!r[n].data) {
            fprintf(stderr, "%s has no %s\n", pack_path, names[n]);
            free(content);
            SDL_Quit();
            return 3;
        }
    char *text = malloc(r[0].size + 1);
    if (!text) {
        free(content);
        SDL_Quit();
        return 3;
    }
    memcpy(text, r[0].data, r[0].size);
    text[r[0].size] = 0;
    bt_board board;
    char error[256] = "";
    const int parsed = bt_board_parse(&board, text, error, sizeof error) == 0;
    free(text);
    if (!parsed) {
        fprintf(stderr, "board.txt: %s\n", error);
        free(content);
        SDL_Quit();
        return 3;
    }
    const bt_regions rom = {r[1].data, r[1].size, r[2].data, r[2].size, r[3].data, r[3].size,
                            r[4].data, r[4].size, r[5].data, r[5].size, r[6].data, r[6].size};
    if (bt_init(&board, &rom) != 0) {
        fprintf(stderr, "The board did not start.\n");
        free(content);
        SDL_Quit();
        return 3;
    }

    int result = 0;
    uint16_t none[4] = {0};
    if (headless) {
        if (dips_given) bt_host_set_dip_values(dips);
        bt_host_set_rotate(rotate > 0 ? rotate : 0);
        bt_host_apply_pads(none);
        if (load_path && !bt_host_state_load_file(load_path)) {
            fprintf(stderr, "Cannot load %s\n", load_path);
            result = 4;
        }
        if (hiscore_path) ram_scores_begin(hiscore_path, score_rows, SCORE_ROW_COUNT);
        for (int n = 0; !result && n < frames; n++) {
            for (int k = 0; k < poke_count; k++)
                if (pokes[k].frame == (unsigned)n) RAM_SCORES_POKE(pokes[k].address, pokes[k].value);
            if (rh_script_loaded()) {
                uint16_t pads[4];
                rh_script_pads(s_frame, pads);
                bt_host_apply_pads(pads);
            }
            step_frame();
            for (int d = 0; d < s_dump_count; d++)
                if (s_dumps[d].frame == s_frame) dump_ram(s_dumps[d].path, s_frame);
            ram_scores_frame();
        }
        if (s_wav) {
            wav_header();
            fclose(s_wav);
            s_wav = NULL;
        }
        ram_scores_close();
        if (!result && save_path && !bt_host_state_save_file(save_path)) result = 3;
        if (!result && report_path && !write_report(report_path)) result = 3;
    } else {
        rh_config_set_extra(extra_read, extra_write);
        if (!rh_runner_settings(s_base)) rh_cfg.window_scale = 3;
        if (rotate >= 0) rh_cfg.rotate = rotate;
        bt_host_set_rotate(0); /* (Display > Rotate is the runner's: the picture stays as the game shows it) */
        if (dips_given) bt_host_set_dip_values(dips);
        else if (s_dips_saved) bt_host_set_dip_values(s_dips_read);
        bt_host_apply_pads(none);
        if (load_path && !bt_host_state_load_file(load_path)) fprintf(stderr, "Cannot load %s\n", load_path);
        if (SCORE_ROW_COUNT) { /* the high scores the game keeps only in RAM */
            make_dir(exe_relative("saves"));
            ram_scores_begin(exe_relative("saves/" BT_SET ".hi"), score_rows, SCORE_ROW_COUNT);
        }
        result = play(fullscreen);
        ram_scores_close();
        if (!result && report_path && !write_report(report_path)) result = 3;
    }
    bt_host_audio_shutdown();
    bt_shutdown();
    free(content);
    rh_script_free();
    SDL_Quit();
    return result;
}

int main(int argc, char **argv) {
    return rh_main(argc, argv, execute, BT_TITLE, "Unable to start this game (is board.pack beside it?).");
}
