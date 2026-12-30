/*
 * Euclid Pads, the screen (euclidpage2.c, bank 2). Original 1010music Blackbox, firmware 3.1.9. See TRACE-euclid.md.
 *
 * A sequence in Euclid Pads mode is PADS + P_DRUM = 2 in its layer 0 store (drum.h: 1 = Drum, 2 = Euclid Pads, 3 kept
 * for melodic Euclid). Stock opens such a file as a plain Pads sequence. The page is a child of the roll view where the
 * Pads roll is, as Drum's (drumpage2.c). The player is euclidlive.c (called from drum_tick). Saving is NOT here yet.
 *
 * State: the free tail of the note-repeat block (repeat.h: struct rpt_state is 0x15c of 0x800 bytes): the table of
 * 16 Euclid sequences (euclid.h) and the page. Boot clears the magic (master.c). DYN_END is unchanged.
 * A table entry belongs to a PATTERN: cell = pattern x 20 + row x 5 + column (0 .. 79, gen.h's numbering); the mode flag
 * stays the sequence's. A pattern without an entry shows the defaults (silent) and gets one on its first value change
 * or on mode entry; the 16 places are shared by every pattern of every Euclid sequence.
 * Bank 2 never calls the cave: bank 1 (seqmod.c) hands every entry its pointers.
 */
#ifndef EUCLIDPAGE_H
#define EUCLIDPAGE_H
#include <stdint.h>
#include "drum.h"
#include "euclid.h"
#include "repeat.h"

#define EUC_FLAG     2                               /* P_DRUM's value */
#define EUC_OFFSET   (REPEAT_OFFSET + 0x160u)        /* 8-aligned; rpt_state ends at 0x15c */
#define EUC_BYTES    (0x800u - 0x160u)
#define EUC_MAGIC    0x45554331u                     /* "EUC1" */
#define EUC_FREE     0xffu

struct euc_page {                                    /* GUI task (the audio task writes k / beat only) */
    uint32_t widget[13];                             /* a stock widget's base (0x34), our vtable, child of the roll view */
    uint8_t *view;                                   /* the roll view it was added to (0: not yet) */
    uint32_t kids;                                   /* the view's children it hid */
    uint32_t sum;                                    /* what is drawn, summed: a change draws again */
    uint8_t shown, lane, row, seq;                   /* the picked lane 0 .. 3, the lit value row 0 / 1, the entry */
    uint8_t edit_hid, ev_on, run, scan;               /* EDIT button was hidden before; Event was down; the ticker runs */
    int16_t acc[4];                                  /* knob counts not yet a detent */
    volatile uint8_t reset;                          /* counts every Reset (Event button): the player takes it later */
    char ev_label[12];                               /* Event's own label, put back when the page goes */
    /* the ticker: the audio task writes the transport's pulse and counts every look, so a stop shows as no change */
    volatile uint32_t beat;
    volatile int32_t now;
    uint32_t seen_beat, seen_ms;
    int32_t k;                                       /* the pulse the ticker is drawn at (valid while run) */
    /* from here on, after the fields the tests know */
    volatile uint32_t code;                          /* page: the shown sequence and pattern, as drum.h's (engine code | pattern << 24) */
    volatile uint8_t fired;                          /* audio: bit = lane, its pulse fired_k sounded (PROB can skip a hit) */
    uint8_t msg, key, _q;                            /* "16 MAX" is on the value row; the shown pattern's key */
    volatile int32_t fired_k;
    uint32_t msg_until;
    struct euc_seq blank;                            /* what a pattern without an entry shows: the defaults */
};

struct euc_state {
    uint32_t magic;
    uint32_t _r;
    struct euc_seq seq[EUC_MAX_SEQS];                /* 648 B with the magic */
    struct euc_page page;
    int32_t pend[EUC_MAX_SEQS];                      /* audio: a Reset's pulse, waiting for its bar (EUC_NONE: none) */
    volatile uint8_t want[EUC_MAX_SEQS];             /* page -> audio: Reset asked for this entry (while playing) */
};
#define EUC_NONE     ((int32_t)0x80000000)
#define EUC_KEY(slot, row, col) ((unsigned)(slot) * 20u + (unsigned)(row) * 5u + (unsigned)(col))   /* gen.h's cell index */
/* the block, from seqmod's (the audio task has only that): drum.h's drum_block with another offset */
static inline struct euc_state *euc_block(seqmod_state_t *s)
{
    return (struct euc_state *)(uintptr_t)((uint32_t)(uintptr_t)s - (0x56800u + 0x3e110u) + EUC_OFFSET);
}
_Static_assert(sizeof(struct rpt_state) <= 0x160, "the table starts after note repeat's state");
_Static_assert(sizeof(struct euc_state) <= EUC_BYTES, "the repeat block's free tail");
_Static_assert((EUC_OFFSET & 7u) == 0, "8-aligned");

/* bank 2, from pianostrip2.c and drumpage2.c */
int euclid_page_tick(uint8_t *mem, uint8_t *view);                  /* every roll frame; 1 = the Euclid page is up */
int euclid_page_up(uint8_t *mem);
int euclid_page_knob(uint8_t *mem, uint8_t *view, const uint16_t *msg);   /* 1 = the knob is ours */

#endif
