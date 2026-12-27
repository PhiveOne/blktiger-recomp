/* rh_cheats.h - cheats from text files, applied each frame to the game's memory.
 *
 * Part of the recomp host (the runner modules of the C:\agent recomp ports), GPL-3.0-or-later.
 *
 * The files are in the .cht layout RetroArch uses (a database file can be dropped in as it is):
 *     cheats = 1
 *     cheat0_desc = "Infinite lives"
 *     cheat0_code = "0074A2C4:09"
 *     cheat0_enable = false
 * An entry's code is one or more ADDRESS:VALUE pairs joined by '+', ',', ';' or spaces. The value's hex digits give its
 * size (2 a byte, 4 a 16-bit value, 8 a 32-bit one, in the bus's byte order), written every frame; VALUE "LOCK" keeps a
 * byte counter from dropping by exactly one (a life lost) and lets any other change stand. Recompiled code cannot be
 * patched, so codes change data only; a port whose machine can patch its program (the NES's Game Genie) reads its own
 * codes through RhCheatBus's patch functions.
 *
 * Two files in <dir>cheats/: the database (the first of <id>.cht, <title>.cht, game.cht) and the player's own,
 * <name>.custom.cht, listed after it and written as a commented template when missing. The menu's switches are written
 * back to the cheatN_enable lines. */
#ifndef RH_CHEATS_H
#define RH_CHEATS_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* The game's memory, as the port reaches it. read returns -1 where nothing is mapped; write ignores such places. */
typedef struct {
    int (*read)(uint32_t address);
    void (*write)(uint32_t address, uint8_t value);
    int big_endian;
    const char *example; /* an example code for the template ("0074A2C4:09") */
    /* Program patches, where the port's machine has them (NULL where not). patch_parse: a code of the port's own (one
     * of an entry's codes, as written) as an address, a value and a compare byte (-1: none); 1 when it is one. The
     * patches of the cheats switched on are given again whenever that set changes: patch_clear, patch_set for each,
     * patch_apply. */
    int (*patch_parse)(const char *code, uint32_t *address, int *value, int *compare);
    void (*patch_clear)(void);
    void (*patch_set)(uint32_t address, int value, int compare);
    void (*patch_apply)(void);
    const char *help; /* the template's lines about the port's codes ("# ..." lines), or NULL */
} RhCheatBus;

int rh_cheats_load(const char *dir, const char *id, const char *title, const RhCheatBus *bus); /* entries read */
int rh_cheats_reload(void);
const char *rh_cheats_custom_path(void);
const char *rh_cheats_db_path(void); /* "" when there is none */

int rh_cheats_count(void);
const char *rh_cheats_name(int i);
const char *rh_cheats_code(int i);
int rh_cheats_valid(int i);  /* every code of it was understood */
int rh_cheats_custom(int i); /* from the player's own file */
int rh_cheats_enabled(int i);
void rh_cheats_set_enabled(int i, int on);
int rh_cheats_save(void); /* the switches written back; 1 when done or nothing changed */

void rh_cheats_frame(int active); /* once per frame shown; active: the master switch */

#ifdef __cplusplus
}
#endif
#endif
