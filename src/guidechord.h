/*
 * GEN Follow travel guide, Master mode: the chord table and the Bass role's notes (bank 2, pure functions, no firmware access).
 * A Keys sequence is a sorted list of note events. A chord = the notes that sound together, held until the next change, also
 * across silence. Notes that start within `win` ticks of each other are one chord (played by hand they never start together),
 * and a note of the chord before that hangs over by less than `win` is not part of the new one.
 * Up to GC_MAX chords of 4 bytes. Time unit = 60 ticks.
 */
#ifndef GUIDECHORD_H
#define GUIDECHORD_H
#include <stdint.h>

#define GC_MAX    16
#define GC_UNIT   60u
#define GC_EVENTS 256u       /* more notes than this in the master's pattern: the rest is not read */

struct gc_ev {               /* the stock event record, 0x18 bytes */
    uint8_t type, cond; uint16_t chan; uint32_t start, length, id; uint16_t pitch, velocity, ratchet, silayer;
};
_Static_assert(sizeof(struct gc_ev) == 0x18, "the stock event record");

struct gc_chord {
    uint16_t start;          /* GC_UNIT ticks into the pattern */
    uint16_t pcs;            /* bits 0..11 = pitch classes present (bit 0 = C); bits 12..15 = the lowest note's pitch class */
};
struct gc_table { struct gc_chord c[GC_MAX]; uint8_t n; uint8_t _r[3]; uint32_t len; };   /* len = pattern length, ticks */
_Static_assert(sizeof(struct gc_table) == 72, "72 bytes");

/* h = the pattern's handles (& 0x3fff = index into pool). Returns the chord count, 0 = no notes. */
int gc_build(struct gc_table *t, const uint16_t *h, const struct gc_ev *pool, uint32_t count, uint32_t pat_len, uint32_t win);
int gc_index(const struct gc_table *t, uint32_t tick);       /* the chord at tick (taken modulo len), -1 = empty table */

int gc_root(unsigned pcs);                                   /* the chord's root, 0..11: an inversion is seen through */
int gc_fifth(unsigned pcs, int root);                        /* semitones above the root: 7, or the chord's own 6 or 8 */
int gc_third(unsigned pcs, int root);                        /* 3 or 4, else the chord's 2 or 5, else -1 */

/* one bass note. now / next = the pcs of the chord under this hit and under the next one, change = the next hit is on another
   chord, i = this hit's number since the chord (or the bar) began, inext = the next hit's number, ind = Independence.
   rnd = a hash that is the same for the whole bar. Returns 35..58 (C2 = 36). */
int gc_bass_note(unsigned now, unsigned next, int change, unsigned i, unsigned inext, int ind, uint32_t rnd);
#endif
