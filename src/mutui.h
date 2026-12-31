/*
 * MUT on the piano roll's Event bar (mutui2.c, bank 2; the field is mut.h's). State: the tail of the piano strip's
 * SDRAM part, after the GEN page. Built with the strip (pianostrip2.c build), so the strip's magic covers it.
 */
#ifndef MUTUI_H
#define MUTUI_H
#include <stdint.h>
#include "genpage.h"

#define MUT_UI_OFFSET  (GEN_PAGE_OFFSET + GEN_PAGE_BYTES)
#define MUT_UI_BYTES   0xc0u                      /* to the strip part's end (0x2c00) */

struct mut_ui {
    uint32_t widget[13];                          /* a stock widget's base (0x34), our vtable, child of the roll view */
    uint8_t *view;
    uint32_t sum;                                 /* what is drawn */
    int32_t acc[2];                               /* counts not yet a step: pitch, chance */
    uint8_t open;                                 /* the lent Clear box shows our two values */
    uint8_t asked;                                /* the readout was tapped */
    uint8_t lent;                                 /* its two labels are ours, until its owner sets its own */
    uint8_t rep_asked;                            /* REP was tapped (repui2.c) */
    uint32_t rep_bar[13], rep_pop[13];            /* two more widgets: over stock's REP readout, and its pop-up */
    uint32_t rep_sum;                             /* what they show */
    int16_t rep_tap;                              /* a cell tapped, + 1; 0 = none */
    uint8_t rep_up;                               /* the pop-up is to be up: a page that comes back restores its flag as it was */
    uint8_t _r;
};
_Static_assert(sizeof(struct mut_ui) <= MUT_UI_BYTES, "inside the strip's part");
_Static_assert(MUT_UI_OFFSET + MUT_UI_BYTES == 0x56800u + 0x3f110u + 0x2c00u, "songstrip.h has what follows");

/* bank 2, the strip built (its magic up); box = the strip's Clear box, two rows */
void mut_ui_build(uint8_t *mem, uint8_t *view);
int  mut_ui_asked(uint8_t *mem);                                  /* tapped since the last look: 1 = shut, 2 = open it */
void mut_ui_open(uint8_t *mem, uint8_t *box);
void mut_ui_give(uint8_t *mem);                                   /* the box has its owner's labels again */
int  mut_ui_lent(uint8_t *mem);                                   /* the box's rows are ours, shut or not: never a Clear */
void mut_ui_tick(uint8_t *mem, uint8_t *view, int up, uint8_t *box);   /* every roll frame; up 0 = another page is up */
int  mut_ui_knob(uint8_t *mem, uint8_t *view, const uint16_t *msg);    /* 1 = ours: knob 3 pitch, knob 4 chance */

/* ratchetui2.c: the note the Event bar shows, in the edited layer (0 = none), and what follows a change of it */
/* repui2.c: REP's readout and pop-up, timing over velocity */
void rep_ui_build(uint8_t *mem, uint8_t *view);                    /* the readout: before the strip's boxes */
void rep_ui_build_pop(uint8_t *mem, uint8_t *view);                /* the pop-up: after them */
int  rep_ui_asked(uint8_t *mem);                                  /* tapped since the last look: 1 = shut, 2 = open it */
void rep_ui_show(uint8_t *mem, int open);
int  rep_ui_shut(uint8_t *mem);                                   /* 1 = it was open (drumpage2.c) */
void rep_ui_tick(uint8_t *mem, uint8_t *view, int up);

struct event;
struct event *roll_note2(const uint8_t *view, unsigned *layer);
void roll_note_send2(const uint8_t *view, const struct event *e, unsigned layer);

#endif
