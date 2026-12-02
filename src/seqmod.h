/*
 * Sequencer mod: what the bank 1 side (seqmod.c: hooks, settings, the state block) and the bank 2 side (seqcore.c:
 * the grid, launch, pattern change and step-enter logic) share. Bank 2 calls nothing in the cave (test_bank2.py),
 * so everything both need is here as static inline, and the state block is handed to bank 2 by pointer.
 */
#ifndef SEQMOD_H
#define SEQMOD_H
#include <stdint.h>

#define LAUNCH_BAR    0          /* stock: the next multiple of Quant Size */
#define LAUNCH_STEP   1          /* the lane's next step on its own grid */
#define LAUNCH_CYCLE  2          /* the next start of a loop, as if it had run since Play: in phase */
#define LAUNCH_CONT   3          /* the next step, entered at the step it would be on had it run since Play */
#define LAUNCH_MODES  4
#define REALIGNS      6
#define BAR_TICKS     3840       /* 4 beats x 960 (the Step Len table is in beats, x 960: 1/16 = 240) */
#define SEQ_STOCK     ((int64_t)1 << 63)    /* "do as stock" from the timing functions */

#define SLOTS         64         /* per-pattern entries: 16 sequences x 4 patterns */
#define LANES         32         /* sequence objects: 20 engine cells, room to spare (64 until 0c.6) */
#define DIRS          4          /* Direction (0c.6): Forward, Reverse, Ping-Pong, Random */
#define DIR_FWD       0
#define DIR_REV       1
#define DIR_PING      2
#define DIR_RAND      3
#define RATCHET_HITS  32         /* hits waiting to play, all lanes together */
#define RATCHET_MAX   8
#define BANKS         3
#define RATCHET_STALE 480        /* ticks: a hit this far behind the clock is dropped (the transport stopped) */
#define HOLD_X2       1          /* SEQ 0g: the SEQS page's Double held: the lane plays at twice its speed */
#define HOLD_HALF     2          /* Half held: half its speed (both: as it was) */
#define HOLD_RAND     4          /* Random held: Direction Random */
#define HOLD_ALL      7

struct seqmod_state {
    uint32_t magic;
    struct {                                 /* SEQ 0c.6: per sequence AND pattern slot (A - D): ratio and program */
        const void *seq;                     /* 0 = free; kept while not 1:1 or a program is set */
        uint8_t n, d;                        /* Ratio N:D */
        uint8_t slot;                        /* the engine's pattern slot (seq + 0x320 + slot x 0x48) */
        uint8_t pgm;                         /* 0 = none, 1 .. 128 = program 0 .. 127, sent as the pattern starts */
        uint8_t bank;                        /* 0 = none, 1 .. 128 = bank 0 .. 127: CC 0 just before the program */
        uint8_t dir;                         /* Direction: DIR_FWD .. DIR_RAND */
        uint8_t _r[2];
    } ratio[SLOTS];
    struct {                                 /* per lane: the grid time of its last played step (0d), its launch mode */
        const void *seq;
        uint8_t mode, realign, pending, has_t;   /* launch mode; realign index; a Continue entry is due */
        int64_t t, prev;                         /* this step's grid time, the one before */
        int32_t step;                            /* the (rounded) step it last entered with; 0 = none yet */
        int32_t pgm_t;                           /* PGM (0c.6): the time of the last step entered (low 32 bits) */
        uint8_t pgm_slot;                        /* ... and the pattern slot it played; 0xff = none yet */
        uint8_t hold;                            /* SEQ 0g, the SEQS page held: HOLD_X2 | HOLD_HALF | HOLD_RAND */
        uint16_t walk;                           /* Direction: steps since the pattern started (Ping-Pong's position) */
        uint32_t rnd;                            /* Direction: Random's generator state */
        uint8_t lastdir;                         /* the Direction of the last step entered (0g: a change re-enters) */
        uint8_t rephase;                         /* a speed hold let go: the next running step goes back in phase */
        uint8_t _r2[2];
    } last[LANES];
    uint32_t hits_used;                      /* ratchets: how many of hit[] are taken (a quick "none") */
    struct {                                 /* ratchets: a hit still to play, 2nd .. Nth of a note */
        const void *seq;                     /* 0 = free */
        uint32_t voice;                      /* what stock's note-on got for the note (0x0806e960's answer) */
        int64_t t;                           /* when, in sequencer ticks */
        int32_t gate;                        /* how long, in ticks */
        uint16_t chan, vel;
    } hit[RATCHET_HITS];
    uint8_t bank;                            /* stage 0c: the SEQS screen's bank (seqbank.c): 0 Internal, 1 MIDI, 2 Automation */
    uint8_t *mseq;                           /* the 16 MSeq cells (seqbank.c), 0 until first used */
};
typedef volatile struct seqmod_state seqmod_state_t;

#define SEQ_PLAYING_OFF  0xc20       /* -> the playing pattern slot */
#define SEQ_SLOT0_OFF    0x320       /* pattern slots: seq + 0x320 + i x 0x48 (the engine's message loop, 0x0805ed4a) */
#define SEQ_SLOT_SIZE    0x48
#define SEQ_SLOTS        32

/* The playing pattern slot's index, 0 when there is none (stopped, or not set up yet). */
static inline unsigned seqmod_slot_of(const uint8_t *seq)
{
    const uint8_t *p = *(const uint8_t *const *)(seq + SEQ_PLAYING_OFF);
    if (!p || p < seq + SEQ_SLOT0_OFF)
        return 0u;
    unsigned i = (unsigned)(p - (seq + SEQ_SLOT0_OFF)) / SEQ_SLOT_SIZE;
    return i < SEQ_SLOTS ? i : 0u;
}

/* The entry of (seq, slot), or -1. */
static inline int seqmod_entry_in(seqmod_state_t *s, const void *seq, unsigned slot)
{
    for (int i = 0; i < SLOTS; i++)
        if (s->ratio[i].seq == seq && s->ratio[i].slot == slot)
            return i;
    return -1;
}

typedef int64_t *(*seqmod_step_ticks_fn)(int64_t *out, uint8_t *seq);
#define seqmod_fw_step_ticks ((seqmod_step_ticks_fn)(0x0805cac0u | 1u))   /* stock: Step Len x 960, whole ticks */

/* What the SEQS page holds on a lane (SEQ 0g): HOLD_* bits, 0 for none. */
static inline unsigned seqmod_hold_in(seqmod_state_t *s, const void *seq)
{
    for (int i = 0; i < LANES; i++)
        if (s->last[i].seq == seq)
            return s->last[i].hold;
    return 0u;
}

/* The ratio of the pattern a sequence is playing, 1:1 when it has none (or there is no state). A speed hold (0g) on
   top: Double doubles N, Half doubles D, never reduced, so the stored ratio comes back exactly on release. */
static inline void seqmod_ratio_in(seqmod_state_t *s, const void *seq, unsigned *n, unsigned *d)
{
    *n = *d = 1u;
    if (!s)
        return;
    int i = seqmod_entry_in(s, seq, seqmod_slot_of((const uint8_t *)seq));
    if (i >= 0) {
        *n = s->ratio[i].n;
        *d = s->ratio[i].d;
    }
    unsigned h = seqmod_hold_in(s, seq);
    if (h & HOLD_X2)
        *n *= 2u;
    if (h & HOLD_HALF)
        *d *= 2u;
}

/* The step the player uses: stock's, then base x D / N rounded to the nearest tick. */
static inline int64_t *seqmod_step_in(seqmod_state_t *s, int64_t *out, uint8_t *seq)
{
    seqmod_fw_step_ticks(out, seq);
    unsigned n, d;
    seqmod_ratio_in(s, seq, &n, &d);
    if (n == d)
        return out;
    int32_t t = (int32_t)*out;
    if (t <= 0 || t > 30720 * 4)
        return out;                          /* not a step length this knows: leave stock's */
    int32_t scaled = (t * (int32_t)d + (int32_t)n / 2) / (int32_t)n;
    *out = scaled > 0 ? scaled : 1;
    return out;
}

/* The lane record: a lane's last played step, by grid time (0d), and its launch mode. -1 = none. */
static inline int seqmod_lane_in(seqmod_state_t *s, const void *seq, int create)
{
    if (!s)
        return -1;
    int free_slot = -1;
    for (int i = 0; i < LANES; i++) {
        if (s->last[i].seq == seq)
            return i;
        if (free_slot < 0 && !s->last[i].seq)
            free_slot = i;
    }
    if (create && free_slot >= 0) {
        s->last[free_slot].mode = LAUNCH_BAR;
        s->last[free_slot].realign = 0;
        s->last[free_slot].pending = 0;
        s->last[free_slot].has_t = 0;
        s->last[free_slot].step = 0;
        s->last[free_slot].pgm_t = 0;
        s->last[free_slot].pgm_slot = 0xff;
        s->last[free_slot].walk = 0;
        s->last[free_slot].rnd = 0;
        s->last[free_slot].hold = 0;
        s->last[free_slot].lastdir = DIR_FWD;
        s->last[free_slot].rephase = 0;
        s->last[free_slot].seq = seq;
        return free_slot;
    }
    return -1;
}

/* seqcore.c, in bank 2: called only once b2_live() says the matching payload is there. */
int64_t seqcore_snap_time(seqmod_state_t *s, uint8_t *seq, uint32_t step, int64_t t);
int64_t seqcore_pattern_time(seqmod_state_t *s, uint8_t *seq, int64_t now);
int64_t seqcore_launch_time(seqmod_state_t *s, uint8_t *seq, int64_t now);
int seqcore_step_enter(seqmod_state_t *s, uint8_t *seq, int idx, int64_t t, int count, uint8_t *ctx);
/* ratchet.c, in bank 2 too */
void ratchet_note(seqmod_state_t *s, uint8_t *seq, uint32_t voice, uint8_t *frame);
void ratchet_tick(seqmod_state_t *s, uint8_t *seq, uint8_t *clock, int32_t a3, uint32_t a5, int64_t limit);

#endif
