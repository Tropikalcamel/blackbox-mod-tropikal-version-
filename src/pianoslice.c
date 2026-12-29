/*
 * Slice numbers on the piano roll's keys, bank 1 half: the hook. What it draws and why: pianoslice2.c (bank 2, since LXR 1d).
 * Without a valid bank 2 the keys are stock.
 */
#include <stdint.h>

int b2_live(void);
uint8_t *master_block(void);
void slice_keys_b2(uint8_t *mem, uint8_t *roll, uint32_t ctx);

/* Replaces the roll draw's children draw (bl @0x080bd024 in FUN_080bc974). */
void pianoslice_children(uint8_t *roll, const uint8_t *dc)
{
    if (dc[0] && b2_live())
        slice_keys_b2(master_block(), roll, *(const uint32_t *)(dc + 4));
    ((void (*)(uint8_t *, const uint8_t *))(0x080aeaf8u | 1u))(roll, dc);
}
