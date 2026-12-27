/* The board's two YM2203s -- ymfm::ym2203 behind a C interface. See bt_ym.cpp. */
#ifndef BT_YM_H
#define BT_YM_H
#include <stddef.h>
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif
#define BT_YM_STEP 12u           /* input clocks a chip sample takes (OPN_FIDELITY_MED, MAME's setting) */

void bt_ym_set_irq(void (*callback)(int asserted));       /* chip 0's IRQ output: the sound CPU's INT line */
void bt_ym_reset(void);
void bt_ym_write(int chip, uint32_t offset, uint8_t data);
uint8_t bt_ym_read(int chip, uint32_t offset);
uint64_t bt_ym_next_timer(void);                          /* the clock at which a running timer ends, or UINT64_MAX */
/* Run a chip `count` samples on, adding its four outputs (FM and the three SSG channels) into sums[0..count-1]. */
void bt_ym_run(int chip, int32_t *sums, uint32_t count);
size_t bt_ym_save(uint8_t *buffer, size_t capacity);
int bt_ym_load(const uint8_t *buffer, size_t size);
#ifdef __cplusplus
}
#endif
#endif
