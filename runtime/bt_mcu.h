/* The board's i8751 protection MCU (bd.6k), 8 MHz: 666,667 machine cycles a second.
 *
 * Its program is a dozen instructions: it waits, and an INT1 edge (the main CPU wrote port 7) makes it read the value
 * on P0, look its low nibble up in a table and answer on P0. Only the opcodes that program holds are described here;
 * any other one is counted in `illegal`, which the pipeline treats as an error. The semantics are written once
 * (mcs51_exec): the generated native steps call it with the instruction's constant bytes, the reference interpreter
 * with fetched ones. Timing and interrupt rules follow the Intel MCS-51 manual and MAME's mcs51 core. */
#ifndef BT_MCU_H
#define BT_MCU_H
#include <stdint.h>
#include <stdio.h>

typedef struct Mcs51 {
    uint64_t cycles;             /* machine cycles run */
    uint32_t illegal;
    uint16_t pc, dptr;
    uint8_t acc, sp, tcon, ie, ip;
    uint8_t p[4];                /* the port latches */
    uint8_t int1;                /* the INT1 pin is held low */
    uint8_t in_irq, inhibit;     /* inhibit: RETI and IE writes hold interrupts off for one instruction */
    uint8_t ram[128];
} Mcs51;

typedef void (*BtMcuStep)(Mcs51 *);
extern BtMcuStep const bt_mcu_native[0x1000];
extern uint64_t rr_bt_native_mcu, rr_bt_interpreted_mcu;

void bt_mcu_reset(Mcs51 *c);
void bt_mcu_int1(Mcs51 *c, int asserted);
void bt_mcu_run(Mcs51 *c, const uint8_t *rom, uint64_t until);
void bt_mcu_fallback_json(FILE *file);

/* The board's side of P0 (bt_machine.c) */
uint8_t bt_mcu_p0_read(void);
void bt_mcu_p0_write(uint8_t data);

/* Direct addresses: internal RAM below 0x80, special function registers above */
static inline uint8_t mcs51_direct_read(Mcs51 *c, uint8_t a, int latch)
{
    if (a < 0x80) return c->ram[a];
    switch (a) {
    case 0x80: return latch ? c->p[0] : (uint8_t)(c->p[0] & bt_mcu_p0_read());
    case 0x90: return c->p[1];
    case 0xa0: return c->p[2];
    case 0xb0: return latch || !c->int1 ? c->p[3] : (uint8_t)(c->p[3] & ~0x08);
    case 0x81: return c->sp;
    case 0x82: return (uint8_t)c->dptr;
    case 0x83: return (uint8_t)(c->dptr >> 8);
    case 0x88: return c->tcon;
    case 0xa8: return c->ie;
    case 0xb8: return c->ip;
    case 0xe0: return c->acc;
    default: c->illegal++; return 0xff;
    }
}

static inline void mcs51_direct_write(Mcs51 *c, uint8_t a, uint8_t v)
{
    if (a < 0x80) { c->ram[a] = v; return; }
    switch (a) {
    case 0x80: c->p[0] = v; bt_mcu_p0_write(v); break;
    case 0x90: c->p[1] = v; break;
    case 0xa0: c->p[2] = v; break;
    case 0xb0: c->p[3] = v; break;
    case 0x81: c->sp = v; break;
    case 0x82: c->dptr = (uint16_t)((c->dptr & 0xff00) | v); break;
    case 0x83: c->dptr = (uint16_t)((c->dptr & 0x00ff) | (v << 8)); break;
    case 0x88: c->tcon = v; break;
    case 0xa8: c->ie = v; c->inhibit = 1; break;
    case 0xb8: c->ip = v; c->inhibit = 1; break;
    case 0xe0: c->acc = v; break;
    default: c->illegal++; break;
    }
}

/* One instruction: c->pc already points past it; b1 and b2 are its operand bytes (0 when it has none). */
static inline __attribute__((always_inline)) void mcs51_exec(Mcs51 *c, const uint8_t *rom, uint8_t op, uint8_t b1, uint8_t b2)
{
    switch (op) {
    case 0x02: c->pc = (uint16_t)((b1 << 8) | b2); c->cycles += 2; break;                        /* LJMP addr16 */
    case 0x32: {                                                                                  /* RETI */
        const uint8_t high = c->ram[c->sp & 0x7f], low = c->ram[(c->sp - 1) & 0x7f];
        c->sp = (uint8_t)(c->sp - 2);
        c->pc = (uint16_t)((high << 8) | low);
        c->in_irq = 0; c->inhibit = 1; c->cycles += 2;
        break;
    }
    case 0x54: c->acc &= b1; c->cycles += 1; break;                                               /* ANL A,#data */
    case 0x74: c->acc = b1; c->cycles += 1; break;                                                /* MOV A,#data */
    case 0x75: mcs51_direct_write(c, b1, b2); c->cycles += 2; break;                              /* MOV direct,#data */
    case 0x78: c->ram[0] = b1; c->cycles += 1; break;                                             /* MOV R0,#data (bank 0) */
    case 0x80: c->pc = (uint16_t)(c->pc + (int8_t)b1); c->cycles += 2; break;                     /* SJMP rel */
    case 0x90: c->dptr = (uint16_t)((b1 << 8) | b2); c->cycles += 2; break;                       /* MOV DPTR,#data16 */
    case 0x93: c->acc = rom[(c->dptr + c->acc) & 0xfff]; c->cycles += 2; break;                   /* MOVC A,@A+DPTR */
    case 0xc2: case 0xd2: {                                                                       /* CLR bit, SETB bit */
        const uint8_t a = b1 < 0x80 ? (uint8_t)(0x20 + (b1 >> 3)) : (uint8_t)(b1 & 0xf8), bit = (uint8_t)(1u << (b1 & 7));
        const uint8_t v = mcs51_direct_read(c, a, 1);
        mcs51_direct_write(c, a, op == 0xc2 ? (uint8_t)(v & ~bit) : (uint8_t)(v | bit));
        c->cycles += 1;
        break;
    }
    case 0xd8: if (--c->ram[0]) c->pc = (uint16_t)(c->pc + (int8_t)b1); c->cycles += 2; break;    /* DJNZ R0,rel */
    case 0xe5: c->acc = mcs51_direct_read(c, b1, 0); c->cycles += 1; break;                       /* MOV A,direct */
    case 0xf5: mcs51_direct_write(c, b1, c->acc); c->cycles += 1; break;                          /* MOV direct,A */
    case 0xf6: c->ram[c->ram[0] & 0x7f] = c->acc; c->cycles += 1; break;                          /* MOV @R0,A */
    default: c->illegal++; c->cycles += 1; break;
    }
}
#endif
