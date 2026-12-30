/*
 * GEN Follow travel guide, Master mode (bank 2): the Master sequence's chords, and the GEN role Bass that plays them.
 * Called only from genlive.c's gen_tick (audio task, bank 2); nothing here is called from bank 1.
 */
#ifndef GUIDEPLAY_H
#define GUIDEPLAY_H
#include <stdint.h>
#include "seqmod.h"
#include "gen.h"

/* one step's place in a GEN's bar */
struct guide_at {
    int cell, len;
    int64_t unit, base;                  /* step length in ticks, this pass's start */
    unsigned n, d;                       /* the GEN's Ratio */
    uint32_t bar, seed;
};
/* is this GEN the Bass of a Master guide that has chords? Then the table is up to date with the master's setting. 0 = play as before */
int guide_bass(uint8_t *mem, seqmod_state_t *sm, int cell);
/* its note for step st, 35..58 (C2 = 36); hits = every step it plays this bar */
int guide_bass_midi(uint8_t *mem, seqmod_state_t *sm, const struct guide_at *q, uint64_t hits, int st);
/* a call with no step due: now and then, has the master's pattern changed? 1 = the table was built again in this call */
int guide_idle(uint8_t *mem, seqmod_state_t *sm, int cell);
/* a note of a KEYS or MIDI sequence with a melodic role, from stock's player (genlive.c's gen_player_note), about to sound at
   transport time t: with the chance 100 - Independence it moves to the nearest note of the master's chord. Returns the pitch */
int guide_note(uint8_t *mem, seqmod_state_t *sm, const uint8_t *seq, int64_t t, int pitch);
#endif
