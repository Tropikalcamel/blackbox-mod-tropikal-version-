/*
 * REP, a note's repeats: how many, how they are spaced and how loud they are. Original 1010music Blackbox, firmware 3.1.9.
 *
 * Kept in the note event's +0x14 halfword (stock uses it on automation events only):
 *   bits 0 .. 3   count, 2 .. 8; 0 = one hit
 *   bits 4 .. 5   timing: Straight, Triplet, Dotted, Bounce
 *   bits 6 .. 7   velocity: Flat, Fade, Rise
 *   bits 8 .. 15  spare, 0
 * Saved as "ratchet" (the count alone, as every build before: those and stock play or ignore it as they did) and
 * "repkind" (bits 4 .. 7 moved down, only when not 0). Stock ignores both.
 *
 * The count divides the note's length. Triplet hits are 2/3 as far apart and fill the note (a count of 4 plays 6), Dotted
 * ones 1.5 times as far, cut at the note's end (8 play 6). Bounce plays the count, close together in the middle.
 */
#ifndef REP_H
#define REP_H
#include <stdint.h>

#define REP_MAX        8
#define REP_HITS       12                         /* the most one note plays: 8 as triplets */
#define REP_KIND_MASK  0xf0u
enum { REP_STRAIGHT, REP_TRIPLET, REP_DOTTED, REP_BOUNCE };
enum { REP_FLAT, REP_FADE, REP_RISE };
#define REP_TIMING(f)  ((unsigned)(f) >> 4 & 3u)
#define REP_SHAPE(f)   ((unsigned)(f) >> 6 & 3u)
#define REP_KIND_OK(k) ((unsigned)(k) <= 11u)     /* repkind in a file: shape 3 does not exist */

static inline unsigned rep_count(unsigned f)      /* 1 .. 8 */
{
    unsigned n = f & 15u;
    return n < 2u ? 1u : n > REP_MAX ? REP_MAX : n;
}

struct rep_plan {
    int n;
    int32_t at[REP_HITS], gate[REP_HITS];         /* ticks from the note's start; at[0] = 0 */
    uint8_t vel[REP_HITS];
};

/* ratchet.c, bank 2: whole = the note's length, gated = the same x Duty (gates keep that share of the spacing) */
void rep_plan(struct rep_plan *p, unsigned f, int32_t whole, int32_t gated, unsigned vel);

#endif
