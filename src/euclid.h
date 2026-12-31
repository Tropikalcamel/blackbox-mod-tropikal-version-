/*
 * Euclid sequencers, shared core (Euclid Pads and Euclid melodic). Original 1010music Blackbox, firmware 3.1.9.
 * Pure integer code, no firmware or cave calls: the caller (euclid player, bank 2) hands it a window in ticks.
 *
 * Time: pulse k sits at round(k x unit x D / N) ticks, the grid of drum.c / genlive.c. k counts from the transport's
 * zero, so there is no run state: a lane's place on its circle is (k - k0 + rot) mod pulses, k0 = the last Reset.
 */
#ifndef EUCLID_H
#define EUCLID_H
#include <stdint.h>

#define EUC_LANES      4
#define EUC_MAX_PULSES 100
#define EUC_MAX_SEQS   16       /* Roi 2026-12-30; to be checked with CPU_PROF on the unit */

struct euc_lane {               /* 8 B, saved */
    uint8_t pulses;             /* 1 .. 100: the circle */
    uint8_t hits;               /* 0 .. pulses, 0 = silent */
    uint8_t rot;                /* 0 .. pulses - 1 */
    uint8_t accent;             /* 0 .. hits: strong hits a round; 0 = the beat grid alone */
    uint8_t prob;               /* 0 .. 100 % */
    uint8_t level;              /* 1 .. 127: a strong hit's velocity */
    uint8_t note;               /* melodic: MIDI note; Pads: slot or slice, 0 = the pad's own */
    uint8_t pad_oct;            /* bits 0-3 pad, bits 4-6 octave + 3 */
};
struct euc_seq {                /* 40 B: a Euclid sequence in the runtime table */
    struct euc_lane lane[EUC_LANES];
    int32_t k0;                 /* the pulse of the last Reset (run state, not saved) */
    uint8_t cell;               /* sequence x pattern, 0 .. 79; 0xff = free */
    uint8_t mode;               /* 1 = Euclid Pads, 2 = Euclid */
    uint16_t seed;              /* the chance's seed */
};
_Static_assert(sizeof(struct euc_lane) == 8, "lane size");
_Static_assert(sizeof(struct euc_seq) == 40, "sequence size");

int64_t euc_time(int64_t k, int32_t unit, unsigned n, unsigned d);              /* pulse k's tick, rounded once */
int64_t euc_first(int64_t t, int32_t unit, unsigned n, unsigned d);             /* the first pulse at or after t */
/* Where a lane is on its own circle at pulse k (before rot): each lane turns over its own length. Pass euc_pulse k - this as
   k0. No run state here either: Random is a roll of k, the same on every start. */
#define EUC_FWD  0              /* seqmod.h's DIR_FWD .. DIR_RAND */
#define EUC_REV  1
#define EUC_PING 2
#define EUC_RAND 3
int32_t euc_pos(const struct euc_lane *l, int32_t k, int32_t k0, unsigned dir, uint32_t seed);
/* Melodic Euclid (mode 2). The same 8 bytes: level = VELOCITY (every hit the same), accent = MUT (0 .. 100 %: the chance that a hit takes
   a neighbour note of the scale, 1 .. 3 degrees away, instead of its own), note = the scale degree (0 = the root), pad_oct = octave only.
   With a Slicer on the Play Pad: note = the slice (0 = slice 1 = C2), MUT = a neighbour slice, no scale, no octave. */
#define EUC_MAX_DEGREE 11       /* past the scale's last note it goes on into the next octave */
int euc_mut(const struct euc_lane *l, int32_t k, uint32_t seed);                /* degrees to add at pulse k: 0, or -3 .. 3 */
int euc_pitch(const uint8_t *off, int count, int root, int degree, int oct);    /* off = a scale's semitones, root 0 = C; octave 0 = C4 = 60 */
int euc_hit(const struct euc_lane *l, int32_t k);                               /* hit index + 1, or 0; k from Reset */
unsigned euc_pulse(const struct euc_lane *l, int32_t k, int32_t k0, unsigned n, unsigned d, uint32_t seed); /* velocity, 0 = none */
#endif
