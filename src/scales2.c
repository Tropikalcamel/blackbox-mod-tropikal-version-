/*
 * Stage 2a, bank 2 half (scales.h): builds the 33-slot copy of stock's scale table in master.c's permanent block
 * and keeps its User slot equal to the global setting P_USERSCALE. GUI task only (theme.c calls scales_poll every
 * frame while bank 2 is live). Reaches nothing in the cave: the block comes in by pointer, stock's code by address.
 */
#include "scales.h"

#define FN(a) ((a) | 1u)
typedef int (*setting_fn)(const void *store, unsigned param);
#define fw_setting ((setting_fn)FN(0x08093e9c))
#define SETTINGS   ((const void *)(0x24020088u + 0x8c90u))   /* app: global settings store */

/* the maqamat, folded to 12 notes (plan doc 2a, Roi 2026-12-04): bit n = n semitones above the tonic */
static const struct { uint16_t mask; char tag[4]; } maqam[SCALE_USER - SCALE_MAQAM] = {
    {0xeb5, {'R', 'A', 'S', 'T'}},        /* 23 Rast          0 2 4 5 7 9 10 11 */
    {0xdad, {'N', 'A', 'H', 'W'}},        /* 24 Nahawand      0 2 3 5 7 8 10 11 */
    {0x7ad, {'B', 'A', 'Y', 'T'}},        /* 25 Bayati        0 2 3 5 7 8 9 10 */
    {0x66d, {'B', 'S', 'H', 'R'}},        /* 26 Bayati Shuri  0 2 3 5 6 9 10 */
    {0x59d, {'S', 'A', 'B', 'A'}},        /* 27 Saba          0 2 3 4 7 8 10 */
    {0x5b3, {'H', 'J', 'A', 'Z'}},        /* 28 Hijaz / Phrygian Dominant  0 1 4 5 7 8 10 */
    {0x6cd, {'N', 'K', 'R', 'Z'}},        /* 29 Nikriz        0 2 3 6 7 9 10 */
    {0x59b, {'H', 'U', 'Z', 'M'}},        /* 30 Huzam         0 1 3 4 7 8 10 */
    {0x9b5, {'S', 'U', 'Z', 'N'}},        /* 31 Suznak        0 2 4 5 7 8 11 */
};
_Static_assert(SCALE_USER == SCALE_SLOTS - 1, "User is the last slot (Roi 2026-12-08)");

/* one slot's notes from a mask. The audio task may read the slot meanwhile: the count first drops to what both the
   old and the new set hold, the notes go in, then the count becomes the new one, so no reader sees a count past the
   notes written (it may see a mix of old and new notes for one lookup) */
static void fill(volatile uint8_t *e, unsigned mask)
{
    int n = 0;
    for (int s = 0; s < 12; s++)
        n += mask >> s & 1;
    if (n < e[SCALE_COUNT])
        e[SCALE_COUNT] = (uint8_t)n;
    int k = 0;
    for (int s = 0; s < 12; s++)
        if (mask >> s & 1)
            e[1 + k++] = (uint8_t)s;
    for (int i = n; i < 12; i++)
        e[1 + i] = 0;
    e[SCALE_COUNT] = (uint8_t)n;
}

/* a mask the User slot can take: the tonic always in, 12 bits; 0 (never set) = Major */
static unsigned user_mask(void)
{
    unsigned m = (unsigned)fw_setting(SETTINGS, P_USERSCALE) & 0xfff;
    return m ? m | 1u : USERSCALE_MAJOR;
}

void scales_poll(uint8_t *mem)
{
    if (!mem)
        return;
    struct scales *s = (struct scales *)(mem + SCALES_OFFSET);
    unsigned user = user_mask();
    if (s->magic != SCALES_MAGIC) {
        const uint8_t *src = SCALE_STOCK;            /* stock's 23, with keystrip.c's Hijaz Kar */
        uint8_t *dst = &s->e[0][0];
        for (int i = 0; i < SCALE_MAQAM * SCALE_BYTES; i++)
            dst[i] = src[i];
        for (int k = 0; k < SCALE_USER - SCALE_MAQAM; k++) {
            uint8_t *e = s->e[SCALE_MAQAM + k];
            for (int i = 0; i < SCALE_BYTES; i++)
                e[i] = 0;
            e[0] = (uint8_t)(SCALE_MAQAM + 1 + k);  /* id = slot + 1 */
            fill(e, maqam[k].mask);
            for (int i = 0; i < 4; i++)
                e[SCALE_TAG + i] = (uint8_t)maqam[k].tag[i];
        }
        uint8_t *u = s->e[SCALE_USER];                /* only in the copy: stock's table has no 33rd slot */
        for (int i = 0; i < SCALE_BYTES; i++)
            u[i] = 0;
        u[0] = SCALE_USER + 1;
        u[SCALE_TAG] = 'U';
        u[SCALE_TAG + 1] = 'S';
        u[SCALE_TAG + 2] = 'E';
        u[SCALE_TAG + 3] = 'R';
        u[SCALE_TAG + 4] = 0;
        fill(u, user);
        s->user = (uint16_t)user;
        *(volatile uint32_t *)&s->magic = SCALES_MAGIC;   /* last: the lookups use the copy from here on */
    } else if (s->user != user) {
        fill(s->e[SCALE_USER], user);
        s->user = (uint16_t)user;
    }
}
