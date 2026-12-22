/*
 * Stage 2a, bank 2 half (scales.h): builds the 106-slot copy of stock's scale table in master.c's permanent block
 * and keeps its User slot equal to the global setting P_USERSCALE; gives the Scale setting its 106 names. GUI task only (theme.c calls scales_poll every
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
_Static_assert(SCALE_USER == SCALE_LIST - 1, "User closes the first 33 (Roi 2026-12-08)");

/* SCL 2c: Allami's other maqamat, 33 .. 105 (keys_scales.inc) */
#define SCALE_MORE SCALE_LIST
static const struct { uint16_t mask; char tag[4] __attribute__((nonstring)); } more[] = {
#define KN(name)
#define K(mask, tag, name) {mask, tag},
#include "keys_scales.inc"
#undef KN
#undef K
};
_Static_assert(sizeof more / sizeof more[0] == SCALE_SLOTS - SCALE_MORE, "a slot for each");

/* the Scale setting's names, all 106: bank 2's own, so the list needs no RAM */
static const char *const names[] = {
#define KN(name) name,
#define K(mask, tag, name) name,
#include "keys_scales.inc"
#undef KN
#undef K
};
_Static_assert(sizeof names / sizeof names[0] == SCALE_SLOTS, "a name for each");

/* the GEN page's Scale box (genpage2.c): slot i's name */
const char *scale_name_b2(unsigned i)
{
    return i < SCALE_SLOTS ? names[i] : "";
}

/* stock's setting registry: 28 bytes a setting, the list's names at + 8 and their count at + 0xc */
#define REGISTRY (*(uint8_t *volatile *)0x2401f4fcu)

/* Bank 1's list of 33 becomes ours. Only that list: an image without the sequencer keeps stock's 23. */
static void list_take(void)
{
    uint8_t *t = REGISTRY;
    if (!t)
        return;
    uint8_t *e = t + P_KEYS_SCALE * 28u;
    volatile uint32_t *count = (volatile uint32_t *)(e + 0xc);
    if (*count != SCALE_LIST)
        return;
    *(const char *const *volatile *)(e + 8) = names;
    __asm__ volatile("dmb" ::: "memory");           /* a reader that sees 106 also sees our names */
    *count = SCALE_SLOTS;
}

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

/* a new slot: id = slot + 1, its notes, its 4-letter tag (0 after it) */
static void slot(struct scales *s, int i, unsigned mask, const char *tag)
{
    volatile uint8_t *e = s->e[i];                    /* volatile: no call to the cave's memset (test_bank2.py) */
    for (int b = 0; b < SCALE_BYTES; b++)
        e[b] = 0;
    e[0] = (uint8_t)(i + 1);
    fill(e, mask);
    for (int b = 0; b < 4 && tag[b]; b++)
        e[SCALE_TAG + b] = (uint8_t)tag[b];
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
        for (int k = 0; k < SCALE_USER - SCALE_MAQAM; k++)
            slot(s, SCALE_MAQAM + k, maqam[k].mask, maqam[k].tag);
        slot(s, SCALE_USER, user, "USER");            /* only in the copy: stock's table has no 33rd slot */
        for (int k = 0; k < SCALE_SLOTS - SCALE_MORE; k++)
            slot(s, SCALE_MORE + k, more[k].mask, more[k].tag);
        s->user = (uint16_t)user;
        *(volatile uint32_t *)&s->magic = SCALES_MAGIC;   /* last: the lookups use the copy from here on */
    } else if (s->user != user) {
        fill(s->e[SCALE_USER], user);
        s->user = (uint16_t)user;
    }
    list_take();                                      /* after the table: no number without its notes */
}
