/*
 * Stage 2a: the scale table grows from stock's 24 slots to SCALE_SLOTS (2026-12-04; 33, then 106 in SCL 2c).
 *
 * Stock keeps its table at RAM 0x24015a38, 24 slots of 0x1c (id + 0 = slot + 1, semitone offsets + 1, count + 0x10,
 * a 4-letter tag + 0x14), built at boot by FUN_0806e9dc; stock's RAM right after it (0x24015cd8 ..) is in use, so it
 * cannot grow in place. The new table is a copy in master.c's permanent SDRAM block (SCALES_OFFSET), whose address
 * is only known at run time. So stock's three searches of the table (FUN_0806e8e0, FUN_0806e930 and the Scale
 * setting's notification at 0x080ada1e) are rewritten in place (patches/seqmod.py) to call scale_entry / scale_find
 * (scales.c, bank 1), which read the copy when its magic is there and stock's table otherwise.
 *
 * scales2.c (bank 2) builds the copy on the GUI task's first frame (theme.c) and keeps the User slot equal to the
 * global setting P_USERSCALE (settings.tml "userscale", a 12-bit note mask). Without bank 2 the copy is never
 * built: the Scale list shows bank 1's 33 names; 23 plays Rast (keystrip.c scales_init fills stock's 24th slot with
 * it), 24 .. 32 play as Chromatic (the lookup's stock fallback).
 *
 * Slots: 0 .. 22 stock, 23 .. 31 the maqamat folded to 12 notes (Roi, 2026-12-04), 32 User (Roi 2026-12-08: User
 * last; 2a.2 had User at 23 and the maqamat at 24 .. 32, so a project saved there on one of them loads one off),
 * 33 .. 105 Allami's other maqamat (SCL 2c, Roi 2026-12-10: the saved numbers 0 .. 32 stay as they are). Their notes
 * and names, and bank 2's copy of the first 33 names, are keys_scales.inc. scales_poll swaps the Scale setting's list
 * (33 names in bank 1) for the 106 once the table is built; nothing is tuned yet, every scale plays plain 12-TET.
 */
#ifndef SCALES_H
#define SCALES_H
#include <stdint.h>

#define SCALE_STOCK       ((uint8_t *)0x24015a38u)
#define SCALE_STOCK_SLOTS 24
#define SCALE_LIST        33              /* bank 1's names: 0 .. 32 (keystrip.c scale_names) */
#define SCALE_SLOTS       106
#define SCALE_BYTES       0x1c
#define SCALE_COUNT       0x10            /* the notes' count */
#define SCALE_TAG         0x14            /* 4 letters and a 0 */
#define SCALE_MAQAM       23              /* the first maqam slot (keystrip.c scales_init puts Rast in stock's 24th) */
#define SCALE_USER        32              /* the User slot, the last of the first 33 */
#define SCALES_OFFSET     (0x56800u + 0x49c10u)   /* dyn.h: the permanent block, 0xc00 (up to SCL 2b: 0x48110, 0x400) */
#define P_KEYS_SCALE      0x89            /* stock's Scale setting (song cell, keymode) */
#define SCALES_MAGIC      0x314c4353u     /* "SCL1" */
#define P_USERSCALE       0x111           /* global setting: the User scale's notes, bit n = n semitones up */
#define USERSCALE_MAJOR   0xab5

struct scales {
    uint32_t magic;                       /* SCALES_MAGIC once built; master_alloc clears it at every boot */
    uint16_t user;                        /* the mask the User slot was last built from */
    uint16_t spare;
    uint8_t e[SCALE_SLOTS][SCALE_BYTES];
};
_Static_assert(sizeof(struct scales) <= 0xc00, "dyn.h gives the scale table 0xc00");
_Static_assert(SCALE_SLOTS < 255, "a slot's id (slot + 1) is one byte");

/* bank 1 (scales.c) */
const uint8_t *scale_table(int *slots);   /* the table in use and its slot count */
const uint8_t *scale_find(unsigned id);   /* the slot with this id, or 0 */
const uint8_t *scale_entry(unsigned id);  /* ... or slot 0 (Chromatic), stock's fallback */
void scales_register(void *table);     /* comp.c's registration hook: P_USERSCALE */
void scales_defaults(void *store);
/* bank 2 (scales2.c) */
void scales_poll(uint8_t *mem);
const char *scale_name_b2(unsigned i);   /* slot i's name, all 106 (genpage2.c) */           /* GUI task, every frame: build once, then follow P_USERSCALE */
#endif
