/*
 * Euclid Pads, the screen (euclidpage2.c, bank 2). Original 1010music Blackbox, firmware 3.1.9. See TRACE-euclid.md.
 *
 * A sequence in Euclid Pads mode is PADS + P_DRUM = 2 in its layer 0 store (drum.h: 1 = Drum, 2 = Euclid Pads, 3 =
 * melodic Euclid, which sits on KEYS). Stock opens such a file as a plain Pads sequence. The page is a child of the roll view where the
 * Pads roll is, as Drum's (drumpage2.c). The player is euclidlive.c (called from drum_tick). The table's places and its save / load: euclidtab.c.
 *
 * State: the table of 16 Euclid sequences (euclid.h) in the tail of seqmod's block, the page in the free part of the
 * note-repeat block (repeat.h: struct rpt_state is 0x15c of 0x800 bytes). Boot clears the magic (master.c). DYN_END is unchanged.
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
#define EUC_FLAG_MEL 3                               /* melodic Euclid: KEYS + P_DRUM = 3. Stock's Keys settings do the rest: every note goes to the
                                                        Play Pad, in the project's Keys scale; stock opens the file as a plain Keys sequence */
#define EUC_MODE_PADS 1                              /* euc_seq.mode */
#define EUC_MODE_MEL  2
/* Two parts (EUC 1b, the merge with the follow line): the TABLE (magic, 16 sequences, pending Resets, Reset requests; 728 B)
 * sits in the tail of seqmod's block, behind struct seqmod_state (0xd20 kept, test_sdram_layout checks the room); the PAGE
 * (172 B) sits in the repeat block behind note repeat's state (0x160) and below pitch's Evolve slots (genpitchplay.c,
 * from 0x380). Both are 8-aligned; the audio task has only seqmod's pointer, the offsets below are what lies between. */
#define EUC_SEQMOD_AT 0xd20u                         /* the table's place in seqmod's 0x1000 */
#define EUC_OFFSET   (0x56800u + 0x3e110u + EUC_SEQMOD_AT)
#define EUC_BYTES    (0x1000u - EUC_SEQMOD_AT)
#define EUC_PG_OFFSET (REPEAT_OFFSET + 0x160u)       /* 8-aligned; rpt_state ends at 0x15c */
#define EUC_PG_BYTES (0x380u - 0x160u)               /* to the Evolve slots (0x800 - 1152) */
#define EUC_MAGIC    0x45554331u                     /* "EUC1" */
#define EUC_FREE     0xffu

struct euc_page {                                    /* GUI task (the audio task writes k / beat only) */
    uint32_t widget[13];                             /* a stock widget's base (0x34), our vtable, child of the roll view */
    uint8_t *view;                                   /* the roll view it was added to (0: not yet) */
    uint32_t kids;                                   /* the view's children it hid */
    uint32_t sum;                                    /* what is drawn, summed: a change draws again */
    uint8_t shown, lane, row, seq;                   /* the picked lane 0 .. 3, the lit value row 0 / 1, the entry */
    uint8_t panel_hid, slices, run, scan;             /* the Event bar was up and we hid it; melodic: the Play Pad's slices (0 = no Slicer); the ticker runs */
    int16_t acc[4];                                  /* knob counts not yet a detent */
    volatile uint8_t reset;                          /* counts every Reset (the "..." menu's first row) */
    volatile uint8_t dir;                            /* audio: the Direction it plays with (DIR_*), for the ticker */
    uint8_t mel, kmode, kroot;                       /* the shown sequence is melodic; the Keys scale (its slot) and root (0 = C) */
    char _l[8];                                      /* spare (Event's own label, up to EUC 1a) */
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

/* a pad's slices (pad = row x 4 + col), 0 = not a Slicer. On a Slicer note 36 (C2) = slice 1 (0x08065e9c, pianoslice.c). A plain read
   of the pad's settings: page and player use it */
#define EUC_SLICE1   36
int euc_slices(unsigned pad);

struct euc_state {
    uint32_t magic;
    uint32_t _r;
    struct euc_seq seq[EUC_MAX_SEQS];                /* 648 B with the magic */
    int32_t pend[EUC_MAX_SEQS];                      /* audio: a Reset's pulse, waiting for its bar (EUC_NONE: none) */
    volatile uint8_t want[EUC_MAX_SEQS];             /* page -> audio: Reset asked for this entry (while playing) */
};
#define EUC_NONE     ((int32_t)0x80000000)
#define EUC_KEY(slot, row, col) ((unsigned)(slot) * 20u + (unsigned)(row) * 5u + (unsigned)(col))   /* gen.h's cell index */
/* the table, from seqmod's (the audio task has only that): it sits right behind struct seqmod_state */
static inline struct euc_state *euc_block(seqmod_state_t *s)
{
    return (struct euc_state *)((uint8_t *)(uintptr_t)s + EUC_SEQMOD_AT);
}
/* the page, from the table: the two parts keep a fixed distance (both are offsets from the permanent block's base) */
static inline struct euc_page *euc_pg(struct euc_state *st)
{
    return (struct euc_page *)((uint8_t *)st - EUC_OFFSET + EUC_PG_OFFSET);
}
_Static_assert(sizeof(struct rpt_state) <= 0x160, "the page starts after note repeat's state");
_Static_assert(sizeof(struct euc_page) <= EUC_PG_BYTES, "the repeat block's free part below the Evolve slots");
_Static_assert(sizeof(struct euc_state) <= EUC_BYTES, "seqmod's block tail");
_Static_assert(sizeof(struct seqmod_state) <= EUC_SEQMOD_AT, "the table starts behind struct seqmod_state");
_Static_assert((EUC_OFFSET & 7u) == 0 && (EUC_PG_OFFSET & 7u) == 0, "8-aligned");

/* euclidtab.c: the table's places; the project file, from gen.c's three entries (seq = the cell's pattern store) */
void euc_start(struct euc_state *st);
void euc_defaults(struct euc_seq *s, unsigned key);
struct euc_seq *euc_find(struct euc_state *st, unsigned key);
struct euc_seq *euc_alloc(struct euc_state *st, unsigned key);
int  euc_still(unsigned key);
void euc_save(uint8_t *mem, void *prn, const void *seq);
void euc_load(uint8_t *mem, const void *seq, const void *element);
void euc_drop(uint8_t *mem, const void *seq);

/* bank 2, from pianostrip2.c and drumpage2.c */
int euclid_page_tick(uint8_t *mem, uint8_t *view);                  /* every roll frame; 1 = the Euclid page is up */
int euclid_page_up(uint8_t *mem);
int euclid_page_knob(uint8_t *mem, uint8_t *view, const uint16_t *msg);   /* 1 = the knob is ours */

#endif
