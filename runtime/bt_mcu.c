/* The i8751's run loop: the interrupt check, the native steps and the reference interpreter. See bt_mcu.h. */
#include "bt_mcu.h"
#include "bt_native.h"
#include <string.h>

static uint8_t seen[0x1000 / 8];

void bt_mcu_reset(Mcs51 *c)
{
    memset(c, 0, sizeof *c);
    c->sp = 7;
    c->p[0] = c->p[1] = c->p[2] = c->p[3] = 0xff;
}

void bt_mcu_int1(Mcs51 *c, int asserted)
{
    if (asserted && (!c->int1 || !(c->tcon & 0x04))) c->tcon |= 0x08;        /* IE1: an edge, or the level (IT1 = 0) */
    if (!asserted && !(c->tcon & 0x04)) c->tcon &= (uint8_t)~0x08;
    c->int1 = (uint8_t)(asserted != 0);
}

static int length(uint8_t op)
{
    switch (op) {
    case 0x02: case 0x75: case 0x90: return 3;
    case 0x54: case 0x74: case 0x78: case 0x80: case 0xc2: case 0xd2: case 0xd8: case 0xe5: case 0xf5: return 2;
    default: return 1;
    }
}

void bt_mcu_run(Mcs51 *c, const uint8_t *rom, uint64_t until)
{
    while (c->cycles < until) {
        if (c->inhibit) {
            c->inhibit = 0;
        } else if (!c->in_irq && (c->ie & 0x84) == 0x84 && (c->tcon & 0x08)) {
            c->ram[(uint8_t)(c->sp + 1) & 0x7f] = (uint8_t)c->pc;
            c->ram[(uint8_t)(c->sp + 2) & 0x7f] = (uint8_t)(c->pc >> 8);
            c->sp = (uint8_t)(c->sp + 2);
            if (c->tcon & 0x04) c->tcon &= (uint8_t)~0x08;
            c->in_irq = 1;
            c->pc = 0x0013;
            c->cycles += 2;
        }
        const uint16_t pc = c->pc & 0xfff;
        const BtMcuStep step = rr_bt_force_reference ? NULL : bt_mcu_native[pc];
        if (step) {
            ++rr_bt_native_mcu;
            step(c);
        } else {
            const uint8_t op = rom[pc];
            const int n = length(op);
            ++rr_bt_interpreted_mcu;
            seen[pc >> 3] |= (uint8_t)(1u << (pc & 7));
            c->pc = (uint16_t)(pc + n);
            mcs51_exec(c, rom, op, n > 1 ? rom[(pc + 1) & 0xfff] : 0, n > 2 ? rom[(pc + 2) & 0xfff] : 0);
        }
    }
}

void bt_mcu_fallback_json(FILE *file)
{
    int first = 1;
    fprintf(file, "{\"offsets\": [");
    for (uint32_t o = 0; o < 0x1000; o++)
        if (seen[o >> 3] & (1u << (o & 7))) { fprintf(file, first ? "%u" : ",%u", o); first = 0; }
    fprintf(file, "]}");
}
