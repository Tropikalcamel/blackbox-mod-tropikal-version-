/*
 * GEN's ratchets as REP fields (rep.h). The engine marks a hit 1 = one more hit, 2 = two more; until FEU 1e the player and Bake
 * took the mark for the count, so a 1 was silent and a 2 played one more. Pure code, no hook, no firmware call.
 *
 * How many: Dum DRIVE over 66 % (the engine's own marks), Tak LIFE over 60 % (gen_rep_marks; the engine had them on Tak SPREAD).
 * Which: GRID, under 45 % Straight, to 75 % Bounce, over it Triplet. Bounce and the busier Triplet take the room to the
 * lane's next hit, 4 and 2 steps at most; a bounce needs 3. DYN over 70 % closes the phrase with one of a random kind.
 */
#ifndef GENREP_H
#define GENREP_H
#include <stdint.h>
#include "gen_engine.h"
#include "rep.h"

/* A linked follower with repeats of its own. Perc: the same ones in every bar, and every 4th bar closes with a roll over its last beat.
   Glitch: many, of any kind, others in every bar. Both keep clear of the leader's hits; more with Independence. */
enum { GEN_AS_NONE, GEN_AS_PERC, GEN_AS_GLITCH };
struct gen_follow {
    uint8_t role, ind;                            /* ind = Independence, 0 .. 100 */
    uint8_t keep_tak;                             /* Tak is the pitched melody: no hit of it is moved */
    uint64_t lead;                                /* the leader's kick, snare and clap on the follower's steps */
};

/* Glitch as a Turing loop (Roi, 2026-12-31): the draw of one place in the bar (key) stays from bar to bar, and in every bar about
   1 in 4 of the places get a new one. Nothing is stored: the answer is a hash of the bar the place last changed in. */
uint32_t gen_loop_draw(uint32_t key, uint32_t bar);

/* Glitch's draw: h = a hash of the hit, room = steps free after it. 0 = plain, else the REP field, *span = the steps it takes */
unsigned gen_glitch(uint32_t h, unsigned ind, int room, int *span);

void gen_rep_marks(const struct gen_params *p, uint32_t bar, struct gen_out *o);   /* after gen_eval, before the pitch */
/* after the pitch and the follow roles: every mark becomes a REP field, its gate the steps it spreads over; tfl = the pitch's Tak
   flags, 0 without pitch; how = the follow role, 0 = none. Returns the steps whose hits are the closing roll's */
uint64_t gen_reps(const struct gen_params *p, uint32_t bar, struct gen_out *o, const uint8_t *tfl, const struct gen_follow *how);
int gen_phrase_end(uint32_t bar, int len, unsigned bars);   /* is this pass the last of a phrase of so many bars */

#endif
