/*
 * GEN rhythm followers (FOL 1b), bank 2. A GEN sequence with Link set to a leader and one of the roles Kick, Snare, Hihat,
 * Clap, Perc or Drums plays its own hits where the leader's rhythm says: every step gets a score, the best ones play
 * (followplay.c). Called only from genlive.c's gen_tick (bank 2); nothing here is called from bank 1.
 */
#ifndef FOLLOWPLAY_H
#define FOLLOWPLAY_H
#include <stdint.h>
#include "seqmod.h"
#include "gen.h"
#include "gen_engine.h"
#include "genrep.h"

/* the follower: reshape o (gen_eval's output for this bar) after the step's own call; 1 = changed. soft: bit s = a hit to play
   at 65 % velocity (Perc next to the kick). clap_prob2: the pitch engine's clap chance table (0 when it is not used). how (0 = not
   asked): Perc or Glitch and the leader's hits, for the ratchets (genrep.h). A call
   that is not a follower returns 0 and touches nothing. */
int followplay_apply(uint8_t *mem, seqmod_state_t *sm, const uint8_t *seq, int cell, const struct gen_knobs *g, int pitched,
                     uint32_t bar, int len, int64_t unit, unsigned n, unsigned d, int64_t base, struct gen_out *o,
                     uint8_t *clap_prob2, uint64_t *soft, struct gen_follow *how);
/* role Glitch on a Keys, MIDI or Euclid sequence with a Link: the repeats of its hit at time t, as a REP field (rep.h); 0 = plain.
   Never on a leader's hit, and over before the leader's next one. room = the steps the hit has (its length, or up to the lane's
   next hit); salt = the lane; *span = ticks the repeats fill */
unsigned followplay_glitch(uint8_t *mem, seqmod_state_t *sm, const uint8_t *seq, int64_t t, int room, unsigned salt, int32_t *span);
/* the sequence's cell (pattern x 20 + row x 5 + col) when it has a Link, else -1 */
int followplay_linked(uint8_t *mem, const uint8_t *seq);
/* the sequence's step in ticks at its Ratio, 0 = none */
int32_t followplay_step(seqmod_state_t *sm, const uint8_t *seq);
/* the leader: what it plays this bar (step masks per lane, after every chance), kept for its followers */
void followplay_record(uint8_t *mem, const uint8_t *seq, uint32_t bar, int len, const uint64_t *hits);
/* a call with no step due: the leader works out its next bar once, in the second half of the bar */
void followplay_idle(uint8_t *mem, seqmod_state_t *sm, const uint8_t *seq, int cell, const struct gen_knobs *g, int len,
                     int64_t unit, unsigned n, unsigned d, int64_t base, int64_t k, struct gen_out *o);
uint64_t genlive_lane_hits(const struct gen_out *o, const uint8_t *clap_prob, const struct gen_pset *ps, uint32_t seed,
                           uint32_t bar, int lane, int len);
#endif
