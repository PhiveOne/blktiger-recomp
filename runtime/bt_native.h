/* Native step plumbing shared by the board and the generated code: the Z80 step descriptor the patched Z80 core looks
 * up for both Z80s (structure from toaplanrecomp's tp011_native.h), their code views and the switches. */
#ifndef BT_NATIVE_H
#define BT_NATIVE_H
#include <stdint.h>
#include <stdio.h>
#include "z80.h"

/* z80.userdata: which of the board's two Z80s this is. */
#define BT_CPU_MAIN 0
#define BT_CPU_SOUND 1
#define BT_CPU_OF(z) ((int)(intptr_t)(z)->userdata)

extern int rr_bt_force_reference;
extern uint64_t rr_bt_native_z80[2], rr_bt_interpreted_z80[2];

/* Structural steps keyed by program ROM offsets; the opcode bytes are checked before a step runs. */
typedef struct { unsigned mask; uint8_t bytes[4]; unsigned (*execute)(z80 *); } RrBtZ80Step;
int rr_bt_z80_code_location(int cpu, uint16_t pc, uint32_t *offset);
int rr_bt_z80_code_byte(int cpu, uint16_t pc, uint8_t *byte);
void rr_bt_z80_note_fallback(int cpu, uint16_t pc);
#endif
