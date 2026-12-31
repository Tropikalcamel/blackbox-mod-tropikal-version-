/*
 * Sequencer mod: what the bank 1 side (seqmod.c: hooks, settings, the state block) and the bank 2 side (seqcore.c:
 * the grid, launch, pattern change and step-enter logic) share. Bank 2 calls nothing in the cave (test_bank2.py),
 * so everything both need is here as static inline, and the state block is handed to bank 2 by pointer.
 */
#ifndef SEQMOD_H
#define SEQMOD_H
#include <stdint.h>
#include "gen_engine.h"
#include "gen_pitch.h"
#include "rep.h"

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
#define RATCHET_HITS  32         /* hits waiting to play, all lanes together: the ones in the state ... */
#define RATCHET_MORE  56         /* ... and more of them behind the S950 bank (a chord's 12-hit REPs, Glitch) */
#define REP_MORE_OFFSET (0x56800u + 0x38800u + 0x3a40u)   /* filter_dsp.c's S9_OFFSET + 0x3a40, to 0x4000; prof.c's debug block ends below */
#define REP_MORE_MAGIC  0x52455031u   /* "REP1" */
#define RATCHET_MAX   REP_MAX
#define BANKS         3
#define RATCHET_STALE 480        /* ticks: a hit this far behind the clock is dropped (the transport stopped) */
#define HOLD_X2       1          /* SEQ 0g: the SEQS page's Double held: the lane plays at twice its speed */
#define HOLD_HALF     2          /* Half held: half its speed (both: as it was) */
#define HOLD_RAND     4          /* Random held: Direction Random */
#define HOLD_ALL      7

/* SEQ 0n, the arp: per sequence, saved in pattern A's store (as Launch), copied to the lane record by seqmod_msg.
   Values as the Keys strip's rows keep them (keystrip2.c): type 0 .. 13, SPD a Step Len index (1/16 = 10), OCT
   0 .. 3, GTE 0 .. 127, Ratch 0 (Off) or 1 .. 7 (2 .. 8 hits), Chance 0 .. 10 (tens of %). */
#define P_ARP_ON      0x16d
#define P_ARP_TYPE    0x195
#define P_ARP_SPD     0x196
#define P_ARP_OCT     0x13d
#define P_ARP_GATE    0x1f1
#define P_ARP_RATCH   0x179
#define P_ARP_CHANCE  0x17d
enum { ARP_ON, ARP_S_TYPE, ARP_S_SPD, ARP_S_OCT, ARP_S_GATE, ARP_S_RATCH, ARP_S_CHANCE, ARP_SETTINGS };
#define ARP_TYPES     14
#define ARP_SPDS      15
#define ARP_SPD_1_16  10

/* SEQ 0n, the arp's engine (arp.c, bank 2): a run per sequence whose arp is on, the notes it holds. In master.c's
   block at ARP_OFFSET (0x2000 behind the Keys strip), handed to bank 2 by pointer like the state block. */
#define ARP_OFFSET    (0x56800u + 0x46110u)
#define ARP_BYTES     0x2000u
#define ARP_MAGIC     0x41525033u        /* "ARP3": 0n.3's replace queue (0n.1 "ARP2": live keys from the app task) */
#define ARP_RUNS      8          /* sequences arpeggiating at once */
#define ARP_HELD      16         /* notes a run holds */
#define ARP_FOREVER   ((int64_t)0x7fffffffffffffffLL)   /* a key still down (stage B): no off time yet */

struct arp_note {
    int64_t on, off;             /* sequencer ticks: held from on until off */
    uint32_t voice;              /* the note as stock's note-on takes it (0x0806e960's answer: the scale's note) */
    uint32_t order;              /* when it came, for Played */
    uint16_t chan;
    uint8_t vel, _r;
};

struct arp_run {
    const void *seq;             /* 0 = free */
    uint8_t running, n, walk, _r;
    uint32_t pos;                /* steps since the run (or its 2-bar cycle) began */
    uint32_t rnd;                /* Random / Walk / Chance generator */
    uint32_t order;              /* notes taken so far */
    int64_t k;                   /* the next step: its index on the sequence's arp grid (k x step) */
    struct arp_note held[ARP_HELD];
};

/* Live keys on the Keys screen (stage B): the key's own pad sound is held back (its 0x42 still records and goes to
   MIDI), the arp plays the pad from the audio block. Times in samples (the engine's clock). */
#define ARP_EVS       32
#define ARP_KQ        16         /* keys queued from the app task (a power of 2) */
#define ARP_DELS      32         /* SEQ 0n.3: recorded notes to delete, audio -> GUI (a power of 2) */
struct arp_ev {                  /* a pad note-on or -off still to post */
    int64_t at;                  /* sample */
    uint8_t note, vel, on, used;
    uint32_t _r;
};

struct arp_live {
    /* the app (keystrip2.c, every Keys frame): the Keys sequence's arp */
    uint8_t arp[ARP_SETTINGS];   /* as a lane's (ARP_ON .. ARP_S_CHANCE); ARP_ON: on, and a Keys screen up */
    uint8_t n, d;                /* the sequence's Ratio N:D (pattern A) */
    uint8_t clocked;             /* audio: the grid is the sequencer's (1, playing) or a free one (0); 0xff = new */
    uint8_t playing;             /* audio: the transport at the last block */
    uint8_t _r;
    int32_t period;              /* audio: samples a step at the last block's tempo (the free grid) */
    uint32_t pad;                /* audio: the pad the keys play (engine id, from the key) */
    uint8_t *engine;             /* audio: the engine whose inbox takes the arp's 0x42 / 0x43 (as repeat.c) */
    int64_t now;                 /* audio: the coming block's first sample (a key's time = now + its offset) */
    int64_t s_first;             /* audio: the free grid's first step (stopped) */
    struct arp_ev ev[ARP_EVS];
    struct arp_run run;          /* the keys held (seq unused) */
    /* SEQ 0n.1: keys come from the app task (chord.c's Keys note-on / note-off, as note repeat takes its pads), go
       through this queue (app writes kq[] and kq_w, audio reads and moves kq_r) and play from the audio block */
    struct arp_key { uint32_t pad; uint8_t note, vel, on, _r; uint16_t a5, _r2; } kq[ARP_KQ];
    uint8_t kq_w, kq_r;          /* app: the next slot to write; audio: the next to read */
    uint16_t a5;                 /* audio: the key's 5th note-on argument, passed on as the app passes it */
    uint32_t claimed[4];         /* app: the keys the arp took (a bit per note), so their key-ups are the arp's too */
    /* SEQ 0n.3, replace while the live arp plays into a recording sequence: the audio task skips that sequence's old
       notes as the playhead passes them (they do not sound) and queues them here; the GUI task (keystrip2.c, on the
       Keys page) has the app delete each (message 0xdb, as the piano roll's delete), so each pass replaces the last */
    struct arp_del { uint16_t cell; uint8_t pat, _r; uint32_t id; } del[ARP_DELS];
    uint8_t del_w, del_r;        /* audio: the next slot to write; GUI: the next to read */
    uint8_t replace;             /* audio: the live arp holds notes (keys down or latched): replace is on */
    uint8_t rep_has;             /* audio: rep_prev is this pass's (0: the next block starts the window) */
    uint16_t keys_cell;          /* the app (keystrip2.c, every Keys frame): the Keys sequence; only it is replaced */
    uint16_t _r4;
    const void *rep_seq;         /* audio: the sequence rep_prev belongs to */
    int64_t rep_prev;            /* audio: the last block's end, relative to the loop start */
};

struct arp_state {
    uint32_t magic;
    uint32_t used;               /* runs taken (a quick "none" for the note player's every block) */
    struct arp_run run[ARP_RUNS];
    struct arp_live live;
    uint8_t gen_live;            /* GEN 1e (genlive.c): audio, any GEN is live this block (the note player lets sequences through) */
    uint8_t _g[3];
    struct gen_out gen_scratch;  /* GEN 1e: gen_eval's output while a live GEN plays (audio task only, 1026 B) */
    struct gen_pitch_out gen_pitch __attribute__((aligned(4)));   /* PITCH 2: the pitch engine's output for the same call (audio task only) */
    uint16_t pitch_stk[2];       /* PITCH 2 test build (GEN_PITCH_PROBE): the least stack room seen at the pitch call, audio / GUI task */
};
typedef volatile struct arp_state arp_state_t;
_Static_assert(sizeof(struct arp_state) <= ARP_BYTES, "the arp's state fits its 0x2000 in the permanent block");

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
        uint8_t drum;                            /* batch 7: the sequence is in Drum mode (P_DRUM, seqmod_msg) */
        uint8_t _r2;
        uint8_t arp[ARP_SETTINGS];               /* SEQ 0n: the sequence's arp settings (ARP_ON .. ARP_CHANCE) */
    } last[LANES];
    uint32_t hits_used;                      /* ratchets: how many of hit[] are taken (a quick "none") */
    struct rep_hit {                         /* ratchets: a hit still to play, 2nd .. Nth of a note */
        const void *seq;                     /* 0 = free */
        uint32_t voice;                      /* what stock's note-on got for the note (0x0806e960's answer) */
        int64_t t;                           /* when, in sequencer ticks */
        int32_t gate;                        /* how long, in ticks */
        uint16_t chan, vel;
    } hit[RATCHET_HITS];
    uint8_t bank;                            /* stage 0c: the SEQS screen's bank (seqbank.c): 0 Internal, 1 MIDI, 2 Automation */
    uint8_t *mseq;                           /* the 16 MSeq cells (seqbank.c), 0 until first used */
    uint8_t drum;                            /* batch 7: some sequence is in Drum mode (drum.h): the note player's tick runs its lanes */
};
typedef volatile struct seqmod_state seqmod_state_t;

struct rep_more {                            /* at REP_MORE_OFFSET; master.c clears the magic at boot, ratchet.c does the rest */
    uint32_t magic, _r;
    struct rep_hit hit[RATCHET_MORE];
};
_Static_assert(sizeof(struct rep_more) <= 0x4000 - 0x3a40, "the longer list ends with the S950 slot");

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
        s->last[free_slot].drum = 0;
        for (int a = 0; a < ARP_SETTINGS; a++)                      /* the arp Off, the strip's defaults */
            s->last[free_slot].arp[a] = a == ARP_S_SPD ? ARP_SPD_1_16 : a == ARP_S_GATE ? 64 : a == ARP_S_CHANCE ? 10 : 0;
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
void rep_book(seqmod_state_t *s, const void *seq, uint32_t voice, uint16_t chan, const struct rep_plan *p, int64_t t);
/* one hit into the list all sequences share; full = it is lost */
void rep_put(seqmod_state_t *s, const void *seq, uint32_t voice, uint16_t chan, uint16_t vel, int64_t t, int32_t gate);
void rep_first(uint8_t *frame);
void ratchet_tick(seqmod_state_t *s, uint8_t *seq, uint8_t *clock, int32_t a3, uint32_t a5, int64_t limit);
void ratchet_play(uint8_t *seq, uint8_t *clock, int32_t a3, uint32_t a5, uint32_t voice, uint16_t chan,
                  uint16_t vel, int64_t t, int32_t gate);
/* arp.c, in bank 2 */
arp_state_t *arp_state(uint8_t *mem);
void arp_note(seqmod_state_t *s, arp_state_t *a, uint8_t *seq, uint32_t voice, uint8_t *frame);
void arp_tick(seqmod_state_t *s, arp_state_t *a, uint8_t *seq, uint8_t *clock, int32_t a3, uint32_t a5, int64_t limit);
void arp_replace(arp_state_t *a, uint8_t *seq, int64_t now);   /* 0n.3: from arp_tick (global for its test) */
int arp_keys_note(arp_state_t *a, uint32_t pad, unsigned note, int vel, int a5, int on);
void arp_live_tick(arp_state_t *a, uint8_t *engine, int frames);
/* genlive.c, bank 2 (GEN 1e): live GEN playback */
void gen_tick(seqmod_state_t *s, uint8_t *mem, uint8_t *seq, uint8_t *clock, int32_t a3, uint32_t a5, const int64_t *win);
int gen_replace(seqmod_state_t *s, uint8_t *mem, const uint8_t *seq);   /* GD 1a: not for a Drum sequence */
void gen_tune_note(uint8_t *mem, const uint8_t *seq, unsigned chan);    /* PIT 3b: a note is about to sound: a pitched GEN marks its pad's tuning */
int gen_player_note(uint8_t *mem, const uint8_t *seq, uint8_t *frame, int pitch);   /* ... from stock's player (with MUT's pitch) */
void gen_live_scan(arp_state_t *a, uint8_t *mem);

/* Is the sequence's arp on (its lane record, seqmod_msg)? */
static inline int seqmod_arp_in(seqmod_state_t *s, const void *seq)
{
    int i = seqmod_lane_in(s, seq, 0);
    return i >= 0 && s->last[i].arp[ARP_ON] == 1;
}

#endif
