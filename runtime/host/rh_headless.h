/* rh_headless.h - what the board and console ports' headless runs share: scripted pads, BMP captures, the report's
 * hashes, the board.pack container, and a main() that takes UTF-8 arguments on Windows.
 *
 * Part of the recomp host ("rh_*"), GPL-3.0-or-later. The formats are the ones the ports' pipelines already use (the
 * RetroRecomp lineage's): a script line is "frame p1 p2 [p3 p4]" with host pad bits in hex (at most 0xFFF), each held
 * from that frame on; a pack is MAGIC, the raw size (32 bits, little-endian), then zlib(INNER, count, {name[16],
 * size}..., data...). */
#ifndef RH_HEADLESS_H
#define RH_HEADLESS_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* --script: 1 when read. players: the most columns a line may have (2 or 4: 3 or 5 fields). */
int rh_script_load(const char *path, int players);
int rh_script_loaded(void);
/* The pads held at `frame` (four players, the unused ones 0) */
void rh_script_pads(uint32_t frame, uint16_t pads[4]);
void rh_script_restart(void); /* (a state loaded or the board reset: the script goes on from its frame) */
void rh_script_free(void);

/* --capture: every `every` frames, dir/frame-NNNNNN.bmp of a 0x?RRGGBB picture */
void rh_capture(const char *dir, unsigned every, uint32_t frame, const uint32_t *px, int w, int h, int stride);

/* The report's FNV-1a style hashes: start at RH_HASH_START; a picture's pixels and a frame's samples */
#define RH_HASH_START 14695981039346656037ull
void rh_hash_pixels(uint64_t *hash, const uint32_t *px, size_t n);
void rh_hash_samples(uint64_t *hash, const int16_t *pcm, size_t n, uint64_t *samples, uint64_t *nonzero);
int rh_picture_uniform(const uint32_t *px, size_t n); /* 1 when every pixel is the first one's */

/* board.pack: the regions named, found in it (data NULL where absent). uncompress: zlib's (miniz's mz_uncompress).
 * *content holds them all (free() it at the end). 1 when the file was read and is whole. */
typedef struct { const uint8_t *data; size_t size; } RhRegion;
typedef int (*RhUncompress)(uint8_t *dst, unsigned long *dst_len, const uint8_t *src, unsigned long src_len);
int rh_pack_read(const char *path, const char magic[4], const char inner[8], RhUncompress uncompress, uint8_t **content,
                 RhRegion *regions, const char *const *names, unsigned count);

/* main(): on Windows the arguments as UTF-8 (a folder's name in any language) and, when the program fails with no
 * argument (a double click), a message box saying why; elsewhere argc/argv as given. Takes --vulkan, --d3d (--d3d12),
 * --d3d11 and --opengl out of the arguments: the renderer to try in this run. */
int rh_main(int argc, char **argv, int (*execute)(int argc, char **argv), const char *title, const char *failed);

#ifdef __cplusplus
}
#endif
#endif
