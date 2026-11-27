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

#define SLOTS         64         /* sequence objects: 20 engine cells, room to spare */
#define RATCHET_HITS  32         /* hits waiting to play, all lanes together */
#define RATCHET_MAX   8
#define BANKS         3
#define RATCHET_STALE 480        /* ticks: a hit this far behind the clock is dropped (the transport stopped) */

struct seqmod_state {
    uint32_t magic;
    struct {
        const void *seq;
        uint8_t n, d, _r[2];
    } ratio[SLOTS];
    struct {                                 /* per lane: the grid time of its last played step (0d), its launch mode */
        const void *seq;
        uint8_t mode, realign, pending, has_t;   /* launch mode; realign index; a Continue entry is due */
        int64_t t, prev;                         /* this step's grid time, the one before */
        int32_t step;                            /* the (rounded) step it last entered with; 0 = none yet */
    } last[SLOTS];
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

typedef int64_t *(*seqmod_step_ticks_fn)(int64_t *out, uint8_t *seq);
#define seqmod_fw_step_ticks ((seqmod_step_ticks_fn)(0x0805cac0u | 1u))   /* stock: Step Len x 960, whole ticks */

/* A sequence's ratio, 1:1 when it has none (or there is no state). */
static inline void seqmod_ratio_in(seqmod_state_t *s, const void *seq, unsigned *n, unsigned *d)
{
    *n = *d = 1u;
    if (!s)
        return;
    for (int i = 0; i < SLOTS; i++)
        if (s->ratio[i].seq == seq) {
            *n = s->ratio[i].n;
            *d = s->ratio[i].d;
            return;
        }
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
    for (int i = 0; i < SLOTS; i++) {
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
        s->last[free_slot].seq = seq;
        return free_slot;
    }
    return -1;
}

/* seqcore.c, in bank 2: called only once b2_live() says the matching payload is there. */
int64_t seqcore_snap_time(seqmod_state_t *s, uint8_t *seq, uint32_t step, int64_t t);
int64_t seqcore_pattern_time(seqmod_state_t *s, uint8_t *seq, int64_t now);
int64_t seqcore_launch_time(seqmod_state_t *s, uint8_t *seq, int64_t now);
int seqcore_step_enter(seqmod_state_t *s, uint8_t *seq, int idx, int64_t t, int count);
/* ratchet.c, in bank 2 too */
void ratchet_note(seqmod_state_t *s, uint8_t *seq, uint32_t voice, uint8_t *frame);
void ratchet_tick(seqmod_state_t *s, uint8_t *seq, uint8_t *clock, int32_t a3, uint32_t a5, int64_t limit);

#endif
