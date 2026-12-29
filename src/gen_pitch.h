/* GEN pitch engine, port of emulator v51 (integer only). Pure logic, no hooks.
 * Runs after gen_eval() on the same bar: eval_pitch -> apply_wire -> apply_ornament -> clap answer prob.
 * Stateless: the chord ring (Lock) and the Evolve genome are replayed from bar 0 each call (Roi's choice, 2026-12-16).
 * Chance, Legato, Portamento, Decay and Octave are playback-side and not part of this file. */
#ifndef GEN_PITCH_H
#define GEN_PITCH_H
#include <stdint.h>
#include "gen_engine.h"
#include "gen_keys.h"

#define GEN_DEG_NONE    (-128)
#define GEN_GRACE_NONE  (-99)
#define GEN_CENTS_NONE  (-32768)
#define GEN_MAX_SEG     4
/* step A (Roi 2026-12-22): no per-note cents on the unit yet, so the cents arrays are left out
   and the output fits the arp block tail. Step B sets GEN_PITCH_CENTS 1. */
#ifndef GEN_PITCH_CENTS
#define GEN_PITCH_CENTS 0
#endif

struct gen_pitch_params {
    uint16_t stab, evolve, range, wire, orn, intiqal;   /* 0..1000 (0 = off for wire/orn/intiqal/evolve) */
    int16_t  grav;                                      /* -1000..1000 */
    uint8_t  lock;                                      /* 0..100, chord ring: 100 = frozen */
    uint8_t  scale, root, motif, phrase;                /* scale 0..105 (Keys list), root 0..11, motif 0..2, phrase 0..2 */
    uint8_t  rangemode, evomode, chord_on, follow;      /* rangemode 0 width, 1 split, 2 leap (the emulator's); 3 arch, 4 octave jumps (Roi 2026-12-28) */
                                                             /* follow 0 = Maqam (Intiqal allowed), 1 = Scale */
    int8_t   gravdir;                                   /* -1 desc, 0 off, +1 asc */
    uint32_t seed;
    const uint8_t *fit;                                 /* the Intiqal moves allowed: count (uint16), one bit a move (gen_intiqal_fit.c); 0 = all, as the emulator */
};

/* tfl bits (Tak): descending form, trill, octave up, slide in from -150 c */
#define GEN_TF_DESC  1
#define GEN_TF_TRILL 2
#define GEN_TF_OCT   4
#define GEN_TF_SLIDE 8
#define GEN_DF_SLIDE 1   /* Dum: slide in from -700 c */
#define GEN_CF_DESC  1   /* Clap: descending form */

struct gen_pitch_out {
    int8_t  tak[GEN_MAX_STEPS], dum[GEN_MAX_STEPS], clap[GEN_MAX_STEPS];   /* scale degree, GEN_DEG_NONE = none, negative = below tonic */
    int8_t  gdeg[GEN_MAX_STEPS];                                           /* grace degree, GEN_GRACE_NONE = none */
    int8_t  tm_sc[GEN_MAX_STEPS], cm_sc[GEN_MAX_STEPS];                    /* Tak / Clap modulation: Keys slot (-1 = home) */
    int16_t tm_t[GEN_MAX_STEPS], cm_t[GEN_MAX_STEPS];                      /* tonic shift in cents */
#if GEN_PITCH_CENTS
    int16_t takc[GEN_MAX_STEPS], dumc[GEN_MAX_STEPS], clapc[GEN_MAX_STEPS];/* blues dominant-7th: cents above the tonic, GEN_CENTS_NONE = use the degree */
#endif
    uint8_t dgate[GEN_MAX_STEPS], tgate[GEN_MAX_STEPS], cgate[GEN_MAX_STEPS]; /* gate %, 100 = unchanged */
    uint8_t tfl[GEN_MAX_STEPS], dfl[GEN_MAX_STEPS], cfl[GEN_MAX_STEPS];
    uint8_t clap_prob[GEN_MAX_STEPS];
    uint8_t ends[GEN_MAX_STEPS];                                           /* phrase end steps */
    uint8_t span, per, nphr, nmod;
    int8_t  lo, hi;
    uint8_t wired[3];                                                      /* dropped, ratchets, pulled */
    uint8_t orncnt[5];                                                     /* slides, trills, octaves, graces, unison */
    uint8_t nseg, chord_n, has_cents;                                      /* chord progression: nseg chords, prog[] = root degrees */
    int8_t  prog[GEN_MAX_SEG]; uint8_t prog_dim[GEN_MAX_SEG];
};

/* v52 stepped Evolve (Roi 2026-12-23): one per playing GEN. The genome is carried from bar to bar and mutated once
   per bar. valid = 0 starts fresh (play start, jump, new seed/scale/root/length/mode). Pass NULL for v51 replay. */
struct gen_evo_state {
    int8_t   tak[GEN_MAX_STEPS], dum[GEN_MAX_STEPS];
    uint32_t bar, key;
    uint8_t  valid, _pad[3];
};

/* absolute cents above C of degree deg (octave offset already added) of Keys slot sc on tonic abs_t (cents above C) */
int gen_pitch_cents(int sc, int deg, int desc, int abs_t);
int gen_home_tonic(int scale, int root);   /* root*100, minus 50 for quarter-tone-tonic maqamat */
int gen_intiqal_count(const struct gen_pitch_params *P);
const uint8_t *gen_intiqal_fit(int scale, int root);   /* genpitchplay.c: this home's moves that stay in its tuning; scale = Keys list, root 0 = C */
void gen_pitch_eval(const struct gen_pitch_params *pp, const struct gen_params *gp, uint32_t bar,
                    struct gen_out *o, struct gen_pitch_out *po, struct gen_evo_state *es);
/* genpitchplay.c (PITCH stage 2): the players' side. mem = the master block; cell = 0..79 */
struct gen_knobs;
int gen_pitch_run(uint8_t *mem, int cell, const struct gen_knobs *g, const struct gen_params *gp, uint32_t bar,
                  struct gen_out *o, struct gen_pitch_out *po, int task);   /* task: 0 audio, 1 GUI (stack probe). 0 = pitch off for this cell, o untouched;
                                                              else pk = 1 | octave offsets, to pass on to gen_pitch_midi */
void gen_pitch_probe_text(const uint8_t *mem, char *out);   /* test build: "A.... G...." room in bytes */
int gen_pitch_midi(const struct gen_knobs *g, const struct gen_pitch_out *po, int lane, int st, int pk);   /* note, or -1 */
/* PIT 3e, for both players (live and Bake) */
#define GEN_LANE_UP 3                                                  /* gen_pitch_midi's lane: Tak one degree up, a trill's other note */
int gen_pitch_ghost(const struct gen_knobs *g, const struct gen_pitch_out *po, int st, int nx, int pk);   /* a ghost hit before Tak's step nx: a grace note (one degree
                                                                          below it) where Ornament made one, else its own note */
int gen_prev(uint64_t hits, int st, int len);                          /* the lane's last hit before st, round the pattern's start; st itself if there is none */
int gen_next(uint64_t hits, int st, int len);                          /* steps from st to the lane's next hit, round the pattern's end; 1 .. len */
int32_t gen_length(unsigned len20, int32_t now, int32_t next, int32_t pass, int hits);   /* LENGTH: a note's ticks. now = as LENGTH 0, next = to the next hit,
                                                                          pass = the whole pattern, hits = all lanes' hits in it */
int gen_pitch_gate(const struct gen_pitch_out *po, int lane, int st);  /* percent */
#endif
