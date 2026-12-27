/* rh_headless.c - rh_headless.h. Part of the recomp host; GPL-3.0-or-later. */
#ifndef SDL_MAIN_HANDLED
#define SDL_MAIN_HANDLED
#endif
#include "rh_headless.h"

#include <SDL3/SDL.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <shellapi.h>
#endif

/* ---- scripts ---------------------------------------------------------------------------------------------- */

typedef struct { uint32_t frame; uint16_t p[4]; } Row;
static Row *rows;
static size_t nrows, at;
static uint16_t held[4];

int rh_script_load(const char *path, int players) {
    FILE *f = fopen(path, "rb");
    if (!f) return 0;
    char line[256];
    size_t cap = 0;
    uint32_t last = 0;
    int ok = 1;
    while (ok && fgets(line, sizeof line, f)) {
        if (line[0] == '#' || line[0] == '\n' || line[0] == '\r') continue;
        unsigned fr, p[4] = {0, 0, 0, 0};
        const int n = sscanf(line, "%u %x %x %x %x", &fr, &p[0], &p[1], &p[2], &p[3]);
        if (!(n == 3 || (n == 5 && players > 2)) || fr < last || p[0] > 0xFFF || p[1] > 0xFFF || p[2] > 0xFFF ||
            p[3] > 0xFFF) {
            ok = 0;
            break;
        }
        if (nrows == cap) {
            cap = cap ? cap * 2 : 256;
            Row *grown = cap <= (1u << 20) ? realloc(rows, cap * sizeof *rows) : NULL;
            if (!grown) { ok = 0; break; }
            rows = grown;
        }
        rows[nrows++] = (Row){fr, {(uint16_t)p[0], (uint16_t)p[1], (uint16_t)p[2], (uint16_t)p[3]}};
        last = fr;
    }
    fclose(f);
    return ok && nrows > 0;
}
int rh_script_loaded(void) { return nrows > 0; }
void rh_script_pads(uint32_t frame, uint16_t pads[4]) {
    while (at < nrows && rows[at].frame <= frame) memcpy(held, rows[at++].p, sizeof held);
    memcpy(pads, held, sizeof held);
}
void rh_script_restart(void) {
    at = 0;
    memset(held, 0, sizeof held);
}
void rh_script_free(void) {
    free(rows);
    rows = NULL, nrows = at = 0;
}

/* ---- captures and hashes ---------------------------------------------------------------------------------- */

void rh_capture(const char *dir, unsigned every, uint32_t frame, const uint32_t *px, int w, int h, int stride) {
    if (!dir || !every || frame % every || !px || w <= 0 || h <= 0) return;
    char path[4096];
    snprintf(path, sizeof path, "%s/frame-%06u.bmp", dir, frame);
    FILE *f = fopen(path, "wb");
    if (!f) {
        fprintf(stderr, "Frame capture failed: %s\n", path);
        return;
    }
    const uint32_t data = (uint32_t)w * (uint32_t)h * 4, fields[6] = {54 + data, 0, 54, 40, (uint32_t)w, (uint32_t)h};
    uint8_t head[54] = {'B', 'M'};
    for (int i = 0; i < 6; i++)
        for (int b = 0; b < 4; b++) head[2 + i * 4 + b] = (uint8_t)(fields[i] >> (8 * b));
    head[26] = 1, head[28] = 32;
    for (int b = 0; b < 4; b++) head[34 + b] = (uint8_t)(data >> (8 * b));
    fwrite(head, 1, sizeof head, f);
    for (int y = h - 1; y >= 0; y--) { /* (bottom row first; BGRA bytes, an opaque alpha) */
        const uint32_t *row = px + (size_t)y * stride;
        for (int x = 0; x < w; x++) {
            const uint32_t p = row[x] | 0xFF000000u;
            fwrite(&p, 4, 1, f);
        }
    }
    fclose(f);
}

void rh_hash_pixels(uint64_t *hash, const uint32_t *px, size_t n) {
    uint64_t h = *hash;
    for (size_t i = 0; i < n; i++) h = (h ^ px[i]) * 1099511628211ull;
    *hash = h;
}
void rh_hash_samples(uint64_t *hash, const int16_t *pcm, size_t n, uint64_t *samples, uint64_t *nonzero) {
    uint64_t h = *hash;
    for (size_t i = 0; i < n; i++) {
        h = (h ^ (uint16_t)pcm[i]) * 1099511628211ull;
        *nonzero += pcm[i] != 0;
    }
    *samples += n;
    *hash = h;
}
int rh_picture_uniform(const uint32_t *px, size_t n) {
    for (size_t i = 1; i < n; i++)
        if (px[i] != px[0]) return 0;
    return 1;
}

/* ---- board.pack ------------------------------------------------------------------------------------------- */

static uint32_t le32(const uint8_t *p) { return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24; }

int rh_pack_read(const char *path, const char magic[4], const char inner[8], RhUncompress uncompress, uint8_t **content,
                 RhRegion *regions, const char *const *names, unsigned count) {
    for (unsigned n = 0; n < count; n++) regions[n].data = NULL, regions[n].size = 0;
    FILE *f = fopen(path, "rb");
    if (!f) return 0;
    long fsize = 0;
    if (!fseek(f, 0, SEEK_END)) fsize = ftell(f);
    uint8_t *packed = fsize > 8 && fsize < (512L << 20) ? malloc((size_t)fsize) : NULL;
    const int got = packed && !fseek(f, 0, SEEK_SET) && fread(packed, 1, (size_t)fsize, f) == (size_t)fsize;
    fclose(f);
    if (!got || memcmp(packed, magic, 4)) {
        free(packed);
        return 0;
    }
    const size_t size = le32(packed + 4);
    uint8_t *raw = size >= 16 && size <= (256u << 20) ? malloc(size) : NULL;
    unsigned long out = (unsigned long)size;
    const int unpacked = raw && uncompress(raw, &out, packed + 8, (unsigned long)(fsize - 8)) == 0 && out == size &&
                         !memcmp(raw, inner, 8);
    free(packed);
    if (!unpacked) {
        free(raw);
        return 0;
    }
    const uint32_t entries = le32(raw + 8);
    size_t offset = 12 + (size_t)entries * 20;
    if (entries > 64 || offset > size) {
        free(raw);
        return 0;
    }
    for (uint32_t e = 0; e < entries; e++) {
        const uint8_t *entry = raw + 12 + e * 20;
        const uint32_t length = le32(entry + 16);
        if (length > size - offset) {
            free(raw);
            return 0;
        }
        for (unsigned n = 0; n < count; n++)
            if (!strncmp((const char *)entry, names[n], 16)) regions[n].data = raw + offset, regions[n].size = length;
        offset += length;
    }
    if (offset != size) {
        free(raw);
        return 0;
    }
    *content = raw;
    return 1;
}

/* ---- main ------------------------------------------------------------------------------------------------- */

/* --vulkan, --d3d (Direct3D 12), --d3d11 or --opengl: that renderer for this run, to try it out. Taken out of the
 * arguments, so the port's own options do not see it; rh_runner.c reads the hint (as it does SDL_RENDER_DRIVER). */
static int take_renderer(int n, char **args) {
    static const char *const kSwitches[][2] = {{"--vulkan", "vulkan"}, {"--d3d", "direct3d12"}, {"--d3d12", "direct3d12"},
                                               {"--d3d11", "direct3d11"}, {"--opengl", "opengl"}};
    int kept = 0;
    for (int i = 0; i < n; i++) {
        const char *driver = NULL;
        for (size_t k = 0; i && k < sizeof kSwitches / sizeof *kSwitches; k++)
            if (!strcmp(args[i], kSwitches[k][0])) driver = kSwitches[k][1];
        if (driver) SDL_SetHintWithPriority(SDL_HINT_RENDER_DRIVER, driver, SDL_HINT_OVERRIDE);
        else args[kept++] = args[i];
    }
    return kept;
}

int rh_main(int argc, char **argv, int (*execute)(int, char **), const char *title, const char *failed) {
#ifdef _WIN32
    (void)argc, (void)argv;
    int n = 0;
    wchar_t **wide = CommandLineToArgvW(GetCommandLineW(), &n);
    char **args = calloc((size_t)n + 1, sizeof *args);
    if (!wide || !args) return 3;
    for (int i = 0; i < n; i++) {
        const int len = WideCharToMultiByte(CP_UTF8, 0, wide[i], -1, NULL, 0, NULL, NULL);
        args[i] = malloc((size_t)len);
        if (args[i]) WideCharToMultiByte(CP_UTF8, 0, wide[i], -1, args[i], len, NULL, NULL);
    }
    char **given = calloc((size_t)n + 1, sizeof *given); /* (args keeps every string, to free it) */
    if (!given) return 3;
    for (int i = 0; i < n; i++) given[i] = args[i];
    const int count = take_renderer(n, given);
    const int result = execute(count, given);
    if (result && count == 1 && failed) SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, title, failed, NULL);
    for (int i = 0; i < n; i++) free(args[i]);
    free(given);
    free(args);
    LocalFree(wide);
    return result;
#else
    (void)title, (void)failed;
    return execute(take_renderer(argc, argv), argv);
#endif
}
