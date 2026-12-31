/*
 * Drum sequencer (batch 7). Original 1010music Blackbox, firmware 3.1.9.
 *
 * Drum mode: a 4th entry in the sequence's mode list (param 0xb7: PADS / KEYS / MIDI). Stock never sees it: the cell
 * stays PADS (0) and P_DRUM = 1 in its layer 0 store says Drum (saved as "drum"; stock ignores the attribute and opens
 * a plain Pads sequence with its notes). seqmod.c: drum_mode_set / drum_mode_get.
 *
 * Lanes: pads 1 .. 8. In Drum mode all eight are ours, so they share one phase: a lane loops on its own length (1 ..
 * 64 steps, per pattern, P_DRUM_LEN / P_DRUM_LEN2: 7 bits a pad), or on the pattern's Step Count while it has none (0).
 * A pad's note is a stock event with chan 0x100 | pad (pad = row x 4 + col) and pitch 0 = the pad's root (read from
 * disassembly: 0x0805cf1a, 0x0805d470, 0x080c11be); on a Slicer pad pitch 36 (C2) = slice 1, 37 = slice 2 .. (0x08065e9c),
 * and 0 = the slice the pad itself plays (its Slice Seq). Stock keeps one pass of the lane (events at step x 960 in Step Mode, stock's default, else at step x Step Len ticks);
 * drum.c plays it again and again, free-running on the transport's step grid (polymeter), and stock's own note-on for
 * those pads is skipped (seqmod_arp_on), so nothing plays twice. Pads 9 .. 16 stay stock's.
 * The engine knows a Drum sequence by its lane record (seqmod_state.last[].drum, sent as every sequence param is);
 * the lengths are read where the app keeps them.
 *
 * State: the tail of the LFO block, below GEN's patterns B-D (gen.h). DYN_END is unchanged. Boot clears the magic,
 * which covers the page (drumpage2.c) too: a warm restart builds it again.
 * Bank 2 never calls the cave: bank 1 (seqmod.c) hands every entry its pointers.
 */
#ifndef DRUM_H
#define DRUM_H
#include <stdint.h>
#include "gen.h"
#include "seqmod.h"

#define P_DRUM       0x17a                           /* layer 0: 1 = Drum, 2 = Euclid Pads, 3 = melodic Euclid (KEYS, not PADS; euclidpage.h). Free id (test_param_ids.py) */
#define P_DRUM_LEN   0x19a                           /* every pattern's store: pads 1 .. 4, 7 bits each, pad 1 lowest */
#define P_DRUM_LEN2  0x19c                           /* ... pads 5 .. 8. Ids from 0x1f4 up do not register (0x0808c0aa): not saved */
#define P_MODE       0xb7
#define MODE_DRUM    3                               /* only in the list and on its way to / from it, never stored */
#define MODE_EUCLID  4                               /* the list's 5th name: PADS + P_DRUM = 2 */
#define MODE_EUCMEL  5                               /* the 6th: KEYS + P_DRUM = 3 */

#define DRUM_LANES   8
#define DRUM_CHAN    0x100u                          /* a pad's event: 0x100 | pad */
#define DRUM_MAGIC   0x44524d31u                     /* "DRM1" */
#define DRUM_MAX_LEN 64
#define DRUM_BYTES   0x100u
#define DRUM_OFFSET  (GEN2_OFFSET - DRUM_BYTES)      /* 8-aligned: GEN2_OFFSET is */

struct drum_page {                                   /* drumpage2.c, GUI task */
    uint32_t widget[13];                             /* a stock widget's base (0x34), our vtable, child of the roll view */
    uint8_t *view;                                   /* the roll view it was added to (0: not yet) */
    uint32_t kids;                                   /* the view's children it hid */
    uint32_t sum;                                    /* what is drawn, summed: a change draws again */
    uint64_t hit[DRUM_LANES];                        /* the lanes' steps, bit k = step k */
    uint8_t len[DRUM_LANES];
    uint8_t shown, lane, page, step;                 /* lane 0 .. 7, page 0 .. 3, the selected step (0 .. 63) */
    uint8_t event;                                   /* the Event button is down */
    int8_t rot;                                      /* what Rotate moved this lane since it was picked */
    uint8_t tap_step, tap_did;                       /* the last tap: its step, and whether it changed that step */
    uint16_t tap_id;                                 /* the sequence it was on */
    uint32_t tap_ms;
    int16_t acc[4];                                  /* knob counts not yet a detent */
    uint8_t drag;                                    /* a finger on the bottom strip: its knob + 1 */
    uint8_t lit;                                     /* the value being turned (knob or finger): its label is lit; 0 = none */
    int16_t drag_at;                                 /* where it last counted a click */
    /* the time marker: the audio task writes where the shown sequence is, the page reads */
    volatile uint32_t code;                          /* page: the shown sequence and pattern, engine code | pattern << 24 */
    volatile uint32_t beat;                          /* audio: counts every look, so a stop shows as no change */
    volatile int32_t now;                            /* audio: the transport's step (a lane's own = now mod its length) */
    uint32_t lit_ms;
    uint32_t seen_beat, seen_ms;
    int32_t pos;                                     /* the step the marker is drawn at, -1 = none */
    /* a small box tapped while the shown pattern plays: the audio task plays it (so stock's recorder, which takes
       every pad message, does not write it too) and, when the sequence records, says which step it belongs on */
    volatile uint8_t tap, tap_pitch;                 /* page: lane + 1, taken by the audio task (0) */
    volatile uint8_t wrote;                          /* audio: lane + 1 of a hit to write, taken by the page (0) */
    uint8_t held, held_pitch;                        /* page: lane + 1 of a pad sounding by the app's own pad message */
    uint8_t skip;                                    /* audio: lane + 1 whose step skip_k was just played by hand */
    volatile int32_t wrote_k;                        /* the transport step of that hit */
    int32_t skip_k;
    uint8_t clr;                                     /* the CLR box is asked open (pianostrip2.c shows it) */
    uint32_t note_of;                                /* the sequence and pattern note[] is for */
    uint8_t note[DRUM_LANES];                        /* the pitch a new step gets: the lane's last, 0 = the pad's own */
};

struct drum_state {
    uint32_t magic;
    uint32_t _r;
    struct drum_page page;
};
/* the page, from seqmod's block (the same permanent block): the audio task has only that */
static inline struct drum_state *drum_block(seqmod_state_t *s)
{
    return (struct drum_state *)(uintptr_t)((uint32_t)(uintptr_t)s - (0x56800u + 0x3e110u) + DRUM_OFFSET);
}
_Static_assert(sizeof(struct drum_state) <= DRUM_BYTES, "the drum block is 0x100 bytes");

/* bank 2, b2_live() only */
int  drum_melodic(seqmod_state_t *s, const uint8_t *seq);                   /* 1 = melodic Euclid */
int  drum_is(seqmod_state_t *s, const uint8_t *seq);   /* 1 = a Drum or Euclid Pads sequence (GEN stays silent on it, genlive.c) */
int  drum_skip(seqmod_state_t *s, const uint8_t *seq, unsigned chan);      /* 1 = a drum lane's note: stock's note-on is skipped */
void drum_tick(seqmod_state_t *s, uint8_t *seq, uint8_t *clock, int32_t a3, uint32_t a5, const int64_t *win);   /* the steps due in [win[0], win[1]) */
int  drum_len(const void *store, unsigned lane);     /* the lane's own length in a pattern's store, 0 = none */
int  drum_page_tick(uint8_t *mem, uint8_t *view);    /* every roll frame (pianostrip2.c); 1 = the drum view is up */
int  drum_page_up(uint8_t *mem);
int  drum_page_clr(uint8_t *mem, int set);           /* set 0 / 1: the CLR box closed / open, -1: only asked; the answer: is it */
unsigned drum_page_lane(uint8_t *mem);
void drum_page_clear(uint8_t *mem, int all);         /* the shown pattern's notes: the picked pad's, or every pad's */
int  drum_page_knob(uint8_t *mem, uint8_t *view, const uint16_t *msg);   /* 1 = the knob is ours */

#endif
