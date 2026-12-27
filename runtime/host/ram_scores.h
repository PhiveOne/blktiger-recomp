/* ram_scores.h — high scores a game keeps only in work RAM, saved beside the port (saves/<set>.hi) and put back at the
 * next start. Shared by copy between the recomp hosts (capcomcps1/2/3recomp, toaplanrecomp): keep the copies equal.
 *
 * The method and the table format are those of MAME's hiscore plugin (plugins/hiscore, CC0); the per-game rows come
 * from its hiscore.dat (assets/hiscore.dat) through the port's game header, never from this file. A row is an address,
 * a length and the values the game writes to the row's first and last byte once it has built its own table:
 *  - at the start (and after a reset) the rows are watched until every row's first and last byte hold those values,
 *    after a moment where they did not (a reset that keeps RAM keeps the old table until the game clears it); the saved
 *    bytes then replace the game's table. If the game never clears it, the table is taken as it is after 20 seconds;
 *  - from then on the rows are written to the file once they have changed and stayed the same for a second, and at exit;
 *    a table equal to the game's own defaults is never written, nor anything when no row changed;
 *  - a loaded state or a rewind is taken as it is: its table is the one saved next time it changes.
 * A file of the wrong size is left alone and never written over.
 *
 * The includer defines, before including this file:
 *   RAM_SCORES_PEEK(address)          a byte of the main CPU's memory, as the CPU reads it (no side effects: RAM)
 *   RAM_SCORES_POKE(address, value)   a byte written there
 * and calls ram_scores_begin / ram_scores_frame (after each emulated frame) / ram_scores_reset (board reset) /
 * ram_scores_rebase (state loaded) / ram_scores_close (at exit). Everything is static: include it in one file only. */
#pragma once

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct {
    uint32_t address, length;
    int first, last;   /* the values the game's own table has in the row's first and last byte */
    int fill;          /* written to the whole row before the game starts, or -1 */
} RamScoreRow;

enum { RAM_SCORES_OFF, RAM_SCORES_WAITING, RAM_SCORES_LIVE };

static const RamScoreRow *rs_rows;
static int rs_count, rs_state, rs_seen_unset, rs_blocked, rs_have_file, rs_dirty, rs_quiet;
static unsigned rs_wait;
static size_t rs_size;
static uint8_t *rs_saved, *rs_last, *rs_default, *rs_now;
static char rs_path[1024];

static void rs_read_table(uint8_t *out)
{
    for (int r = 0; r < rs_count; r++)
        for (uint32_t i = 0; i < rs_rows[r].length; i++) *out++ = RAM_SCORES_PEEK(rs_rows[r].address + i);
}

static int rs_table_built(void)
{
    for (int r = 0; r < rs_count; r++) {
        const RamScoreRow *row = &rs_rows[r];
        if (RAM_SCORES_PEEK(row->address) != (uint8_t)row->first) return 0;
        if (RAM_SCORES_PEEK(row->address + row->length - 1) != (uint8_t)row->last) return 0;
    }
    return 1;
}

static void rs_fill(void)
{
    for (int r = 0; r < rs_count; r++)
        if (rs_rows[r].fill >= 0)
            for (uint32_t i = 0; i < rs_rows[r].length; i++) RAM_SCORES_POKE(rs_rows[r].address + i, (uint8_t)rs_rows[r].fill);
}

static void rs_write(const uint8_t *table)
{
    if (rs_blocked || !rs_path[0]) return;
    char temp[1040];
    snprintf(temp, sizeof temp, "%s.tmp", rs_path);
    FILE *f = fopen(temp, "wb");
    int ok = f && fwrite(table, 1, rs_size, f) == rs_size;
    if (f && fclose(f)) ok = 0;
    if (ok) { remove(rs_path); ok = rename(temp, rs_path) == 0; }
    if (!ok) { remove(temp); fprintf(stderr, "[scores] could not write %s\n", rs_path); return; }
    memcpy(rs_saved, table, rs_size);
    rs_have_file = 1;
    fprintf(stderr, "[scores] wrote %s\n", rs_path);
}

/* The table has changed since it was last saved (and is not the game's defaults): write it. */
static void rs_flush(void)
{
    if (rs_state != RAM_SCORES_LIVE) return;
    rs_read_table(rs_now);
    if (memcmp(rs_now, rs_default, rs_size) && (!rs_have_file || memcmp(rs_now, rs_saved, rs_size))) rs_write(rs_now);
    memcpy(rs_last, rs_now, rs_size);
    rs_dirty = 0;
}

/* rows/count: the game header's table (none: the game has no known RAM table, nothing happens). */
static void ram_scores_begin(const char *path, const RamScoreRow *rows, int count)
{
    rs_state = RAM_SCORES_OFF;
    if (!rows || count <= 0 || !path || !path[0]) return;
    size_t size = 0;
    for (int r = 0; r < count; r++) {
        if (!rows[r].length) return;
        size += rows[r].length;
    }
    rs_saved = calloc(4, size);
    if (!rs_saved) return;
    rs_last = rs_saved + size; rs_default = rs_last + size; rs_now = rs_default + size;
    rs_rows = rows; rs_count = count; rs_size = size;
    snprintf(rs_path, sizeof rs_path, "%s", path);
    FILE *f = fopen(rs_path, "rb");
    if (f) {
        uint8_t extra;
        const size_t got = fread(rs_saved, 1, size, f);
        const int longer = fread(&extra, 1, 1, f) == 1;
        fclose(f);
        if (got != size || longer) {
            rs_blocked = 1;
            fprintf(stderr, "[scores] %s is not this game's score table; it is left as it is\n", rs_path);
        } else rs_have_file = 1;
    }
    rs_fill();
    rs_state = RAM_SCORES_WAITING; rs_seen_unset = 0; rs_wait = 0;
}

static void ram_scores_frame(void)
{
    if (rs_state == RAM_SCORES_WAITING) {
        const int built = rs_table_built();
        if (!built) { rs_seen_unset = 1; rs_wait = 0; return; }
        if (!rs_seen_unset && ++rs_wait < 20 * 60) return;   /* the table of before a reset, until the game clears it */
        rs_read_table(rs_default);
        if (rs_seen_unset && rs_have_file && !rs_blocked) {
            const uint8_t *p = rs_saved;
            for (int r = 0; r < rs_count; r++)
                for (uint32_t i = 0; i < rs_rows[r].length; i++) RAM_SCORES_POKE(rs_rows[r].address + i, *p++);
            fprintf(stderr, "[scores] restored from %s\n", rs_path);
        }
        rs_read_table(rs_last);
        rs_state = RAM_SCORES_LIVE; rs_dirty = 0; rs_quiet = 0;
        return;
    }
    if (rs_state != RAM_SCORES_LIVE) return;
    rs_read_table(rs_now);
    if (memcmp(rs_now, rs_last, rs_size)) { memcpy(rs_last, rs_now, rs_size); rs_dirty = 1; rs_quiet = 0; return; }
    if (rs_dirty && ++rs_quiet >= 60) rs_flush();
}

/* The board was reset: save what changed, then wait for the game to build its table again. */
static void ram_scores_reset(void)
{
    if (rs_state == RAM_SCORES_OFF) return;
    rs_flush();
    rs_fill();
    rs_state = RAM_SCORES_WAITING; rs_seen_unset = 0; rs_wait = 0;
}

/* A state was loaded (or the game rewound): save what changed before, then take its table as it is. */
static void ram_scores_rebase(void)
{
    if (rs_state != RAM_SCORES_LIVE) return;
    if (rs_dirty) rs_flush();
    rs_read_table(rs_last);
    rs_dirty = 0;
}

static void ram_scores_close(void)
{
    if (rs_state == RAM_SCORES_OFF) return;
    rs_flush();
    rs_state = RAM_SCORES_OFF;
    free(rs_saved);
    rs_saved = rs_last = rs_default = rs_now = NULL;
}
