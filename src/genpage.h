/*
 * The GEN page (genpage2.c, bank 2): opened by the piano roll's GEN button (stock's EDIT, id 0x27), a child widget of
 * the roll view like the Macros page in the EQ view. State in the tail of the piano strip's SDRAM part
 * (pianostrip.c's struct strip uses 0x292c of 0x2c00). Bank 1 stand-ins in pianostrip.c, each behind b2_live().
 */
#ifndef GENPAGE_H
#define GENPAGE_H
#include <stdint.h>

#define GEN_PAGE_OFFSET  (0x56800u + 0x3f110u + 0x2940u)   /* the strip's part, after struct strip */
#define GEN_PAGE_BYTES   0x200u                            /* then mutui.h's 0xc0, to 0x2c00 */
#define GEN_STEPS        64

struct gen_page {
    uint32_t magic;
    uint32_t widget[13] __attribute__((aligned(4)));   /* a stock widget's base (0x34), our vtable, child of the roll view */
    uint8_t *view;                                     /* the roll view it was added to (0: not yet) */
    const void *seq;                                   /* the shown sequence's pattern A store (gen.c's key) */
    uint32_t seen_ms;                                  /* its last frame */
    uint32_t kids;                                     /* the view's children it hid */
    volatile uint8_t open;                             /* asked: GEN tapped (GUI), BACK (app task) clears */
    uint8_t shown;                                     /* drawn so */
    uint8_t row;                                       /* the knobs' row: 0 Dum, 1 Tak, 2 Clap / Grid / Grouping */
    uint8_t dirty;                                     /* draw the page again */
    uint8_t stale;                                     /* run the engine again */
    uint8_t len, meter, ratio_n, ratio_d, drag, popup, flash, _r;   /* flash: the Scale / Root box is up */
    uint32_t flash_ms;                                 /* ...since then */   /* popup: the Coupling list is open */
    int32_t acc[4];                                    /* knob counts not yet a step */
    uint8_t lane[3][GEN_STEPS];                        /* what the grid shows: Dum, Tak, Clap (GP_* bits) */
    uint8_t tab;                                       /* 0 RHY, 3 SETUP (appended: the fields above keep their offsets) */
    uint8_t bake_to;                                   /* SETUP: Bake to pattern 0..3 (A-D), 0xff = the edited one */
    uint8_t bake_mode;                                 /* 0 Replace, 1 Merge */
    uint8_t layer;                                     /* the edited pattern 0..3 */
    volatile uint8_t bake_req;                         /* BAKE tapped (the tick does it) */
    uint8_t seq_mode;                                  /* the sequence's mode: 0 PADS, 1 KEYS, 2 MIDI (3 pads needs PADS; a Drum sequence never shows GEN) */
    uint16_t sid;                                      /* the shown sequence's ref id (row << 4 | col, as the roll's) */
    uint16_t baked;                                    /* notes the last BAKE wrote (its box) */
};
#define GP_HIT    1u        /* a hit */
#define GP_SOFT   2u        /* its chance is below 100 */
#define GP_RATCH  4u        /* it repeats */
_Static_assert(sizeof(struct gen_page) <= GEN_PAGE_BYTES, "inside the strip's part");

/* bank 2, b2_live() only; mem = master_block() */
int  gen_open_b2(uint8_t *mem, uint8_t *view);            /* GEN tapped: 1 = the page opens (stock's EDIT menu not) */
void gen_tick_b2(uint8_t *mem, uint8_t *view);            /* every roll frame */
int  gen_note_b2(uint8_t *mem, uint8_t *view, const uint16_t *msg);   /* 1 = a knob the page took */
int  gen_back_b2(uint8_t *mem);                           /* app task: BACK; 1 = taken (the page closes) */

#endif
