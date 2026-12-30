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
int euc_hit(const struct euc_lane *l, int32_t k);                               /* hit index + 1, or 0; k from Reset */
unsigned euc_pulse(const struct euc_lane *l, int32_t k, int32_t k0, unsigned n, unsigned d, uint32_t seed); /* velocity, 0 = none */
#endif
