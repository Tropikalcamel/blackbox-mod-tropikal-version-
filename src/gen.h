/* GEN 1g: comment touched on purpose so B2_ID changes and the loader gets fresh tries (the 1a payload spent its 2 on the unit). */
/*
 * GEN state: per-sequence rhythm knobs. Pattern A lives in the tail of keystrip.c's 0x2000 SDRAM block, from 0x1800 on
 * (moved there from seqmod's block, which seqmod_state outgrew: GEN was 4 mod 8 there). Saved data is unchanged (the file). Keyed by sequence cell
 * (4 rows x 5 columns, pattern store A only), not by pointer: the cells sit at fixed addresses.
 * Save: savexml.c (bank 1) -> seqmod_gen_save -> gen_save, a <gen> element per cell that has GEN data.
 * Load: the cell loader's wrap (seqmod_gen_load_thunk) -> seqmod_gen_load -> gen_load.
 * Bank 2 never calls the cave: every entry takes mem = master_block() from its bank 1 caller.
 */
#ifndef GEN_H
#define GEN_H
#include <stdint.h>

#define GEN_CELLS     20                       /* 4 rows x 5 columns: pattern A (this block) */
#define GEN_LIVE      4u                       /* gen_knobs.used bit 2 */
#define GEN_ALL       80                       /* x 4 patterns: index = pattern x 20 + row x 5 + col */
#define GEN_MAGIC     0x47454e31u              /* "GEN1" */
#define GEN_BYTES     0x2d4u                   /* 4 + 20 x 36 */
#define GEN_OFFSET    (0x56800u + 0x44110u + 0x1800u)   /* the tail of keystrip.c's 0x2000 block, right behind struct keystrip (0x1800); 8-aligned */
#define GEN_APP_SEQ   0x24021c88u              /* APP + 0x1c00: cell (0,0)'s pattern store A */
/* Patterns B-D (Roi 2026-12-22): a second table in the tail of lfo.c's 0x1000 block (struct lfo_state 0x59c, GCC 15.2.1;
   dyn.h LFO_OFFSET). Same 36 B entries, own magic. DYN_END unchanged (a bigger permanent block stopped a build booting,
   2026-12-11). Cleared at boot by master.c (the magic word). */
#define GEN2_MAGIC    0x47454e32u              /* "GEN2" */
#define GEN2_CELLS    (GEN_ALL - GEN_CELLS)
#define GEN2_BYTES    (4u + GEN2_CELLS * 36u)  /* 0x874 */
#define GEN2_OFFSET   ((0x56800u + 0x37800u + 0x1000u - GEN2_BYTES) & ~7u)   /* 8-aligned (test_layout) */

struct gen_rhy {
    uint16_t density, spread;
    int16_t  rotation;
    uint16_t perf;         /* Drive (Dum) or Life (Tak), 0..1000 */
    uint32_t seed;
};

struct gen_knobs {
    struct gen_rhy dum, tak;
    uint16_t grid;         /* 0..1000: straight <-> triplet */
    uint16_t clap_macro;   /* 0..1000 */
    uint8_t  coupling:4;   /* GEN_CPL_*, 0..6 (one byte with grouping, frees 3 B for the bake notes) */
    uint8_t  grouping:4;   /* 0..2 */
    uint8_t  dyn;          /* 0..100 */
    uint8_t  used;         /* bit 0 = this cell has GEN data (saved), bit 1 GEN_LEFT_OPEN (genpage2.c), bit 2 GEN_LIVE (plays from the
                              audio block, genlive.c; saved as lv), bit 3 reserved (REPLACE: LIVE replaces now) */
    uint8_t  scale;        /* Roi 2026-12-18: GEN's own, per sequence; the scale list's index (0 .. 105), as Keys' 0x89 */
    uint8_t  root;         /* 0 = A, as Keys' root (0x8a) */
    uint8_t  dum_note, tak_note, clp_note;   /* Bake pitches, MIDI 0..127 (defaults 36/38/39) */
};
_Static_assert(sizeof(struct gen_knobs) == 36, "gen_knobs packing");


/* PITCH stage 2: the pitch engine's per-sequence settings (80 x 12 B), the keys block's tail right behind pattern A. All
   zero = pitch off (GEN plays its three fixed notes as before). Zeroed whenever pattern A's table is (re)started (gen.c
   entry(), boot). Not saved yet: the Pitch tab and its <gen> attributes are stage 3. Values are percent. */
#define GEN_PSET_OFFSET  ((GEN_OFFSET + GEN_BYTES + 7u) & ~7u)
#define GEN_PSET_ON      1u     /* flags bit 0: use the pitch engine */
#define GEN_PSET_CHORD   2u     /* bit 1: chord_on */
#define GEN_PSET_SCALE   4u     /* bit 2: follow = Scale (else Maqam) */
#define GEN_PSET_PADS    0x20u  /* bit 5: output = one pad per engine (else all on the sequence's own pad) */
#define GEN_PSET_GDIR(f) ((((f) >> 3) & 3u) == 1u ? 1 : (((f) >> 3) & 3u) == 2u ? -1 : 0)   /* bits 3-4: 0 Off, 1 Up, 2 Down (all zero = Off) */
#define GEN_PSET_GDIR_SET(ps, d) ((ps)->flags = (uint8_t)(((ps)->flags & ~0x18u) | ((d) > 0 ? 8u : (d) < 0 ? 16u : 0u)))
#define GEN_PSET_INIT    0x40u  /* bit 6: the knobs were given their start values (the first look at the PIT / PIT2 tab) */
struct gen_pset {
    uint8_t flags, stab, evolve, range, wire, orn, intiqal, lock;   /* 0..100 */
    int8_t  grav;                                                   /* -100..100 */
    uint8_t mode;                  /* bits 0-1 motif, 2-3 phrase, 4-5 rangemode, 6-7 evomode */
    uint8_t oct[2];                /* PITCH 3: octave offsets, signed nibbles -3..+3: oct[0] = Dum | Tak << 4, oct[1] = Clap (bits 4-7 spare) */
    uint8_t pseed;                 /* PITCH 3: the pitch's own seed (0 = none; Reseed pitch changes it) */
    uint8_t pad[2];                /* PADS output: the pad (0..15 = pad 1..16) of each destination, nibbles: pad[0] = Dum | Tak << 4, pad[1] = Clap; pad[1] bit 4 = Range mode 5 */
    uint8_t thin;                  /* PIT 3d, the CHANCE fader: 100 - chance (0 = every hit plays, so an older file does) */
};
_Static_assert(sizeof(struct gen_pset) == 16, "gen_pset packing");
#define GEN_PSET_BYTES   (GEN_ALL * 16u)
#define GEN_PSET_PAD(ps, e)  (((ps)->pad[(e) >> 1] >> (((e) & 1) * 4)) & 15u)   /* 0..15 = pad 1..16; destination 0 Dum, 1 Tak (the pitched one), 2 Clap */
#define GEN_PSET_PAD_SET(ps, e, v) ((ps)->pad[(e) >> 1] = (uint8_t)(((ps)->pad[(e) >> 1] & ~(15u << (((e) & 1) * 4))) | (((unsigned)(v) & 15u) << (((e) & 1) * 4))))
_Static_assert(GEN_PSET_OFFSET + GEN_PSET_BYTES <= 0x56800u + 0x44110u + 0x2000u, "the settings stay inside keystrip.c's 0x2000 block");
/* PIT 3e, the LENGTH fader, 0 .. 20 (x 5 on the screen), in spare bits: oct[1] bits 4-7 the low four, flags bit 7 the fifth */
#define GEN_PSET_LEN(ps)       ((unsigned)((ps)->oct[1] >> 4) | (((ps)->flags & 0x80u) >> 3))
#define GEN_PSET_LEN_SET(ps, v) ((ps)->oct[1] = (uint8_t)(((ps)->oct[1] & 15u) | (((unsigned)(v) & 15u) << 4)), \
                                 (ps)->flags = (uint8_t)(((ps)->flags & 0x7fu) | (((unsigned)(v) & 16u) << 3)))
/* Range mode as the button counts it, 0 .. 4: Width, Split, Leap, Arch, Jumps. mode bits 4-5 hold 0 .. 3; Jumps is 3 + pad[1] bit 4 */
#define GEN_PSET_RNG(ps)        ((((ps)->mode >> 4) & 3u) + ((((ps)->mode >> 4) & 3u) == 3u ? ((unsigned)(ps)->pad[1] >> 4 & 1u) : 0u))
#define GEN_PSET_RNG_SET(ps, v) ((ps)->mode = (uint8_t)(((ps)->mode & ~0x30u) | (((v) > 3 ? 3u : (unsigned)(v)) << 4)), \
                                 (ps)->pad[1] = (uint8_t)(((ps)->pad[1] & ~0x10u) | ((v) > 3 ? 0x10u : 0u)))
/* a hit's own chance (percent) with the whole GEN's CHANCE on top; 0 = it never plays. Live and Bake, pitch on or off */
static inline int gen_chance(const struct gen_pset *ps, int prob)
{
    int c = ps ? 100 - (int)ps->thin : 100, p = prob * c / 100;
    return c >= 100 ? prob : c <= 0 || prob <= 0 ? 0 : p < 1 ? 1 : p;
}
/* lane 0 Dum, 1 Tak, 2 Clap: octave offset -3..+3 (0 = the engine's own base: Dum C2, Tak and Clap C4) */
#define GEN_PSET_OCT(ps, l)  ((int)(((ps)->oct[(l) >> 1] >> (((l) & 1) * 4)) & 15u) - ((((ps)->oct[(l) >> 1] >> (((l) & 1) * 4)) & 8u) ? 16 : 0))
#define GEN_PSET_OCT_SET(ps, l, v) ((ps)->oct[(l) >> 1] = (uint8_t)(((ps)->oct[(l) >> 1] & ~(15u << (((l) & 1) * 4))) | (((unsigned)(v) & 15u) << (((l) & 1) * 4))))

struct gen_block {
    uint32_t magic;
    struct gen_knobs cell[GEN_CELLS];
};
_Static_assert(sizeof(struct gen_block) == GEN_BYTES, "gen_block size");

struct gen_block2 {
    uint32_t magic;
    struct gen_knobs cell[GEN2_CELLS];
};
_Static_assert(sizeof(struct gen_block2) == GEN2_BYTES, "gen_block2 size");

/* bank 2, b2_live() only */
int gen_cell_index(const void *seq);                              /* 0..79 (pattern x 20 + row x 5 + col), or -1 */
struct gen_knobs *gen_find(uint8_t *mem, const void *seq);        /* used entry, or 0 */
struct gen_knobs *gen_entry(uint8_t *mem, int i);                 /* entry i (0..79) as it is, or 0 (genlive.c) */
struct gen_knobs *gen_get(uint8_t *mem, const void *seq);         /* entry, made used with defaults if new */
void gen_defaults(struct gen_knobs *g);
struct gen_pset *gen_pset(uint8_t *mem, int i);                      /* PITCH 2: settings of entry i (0..79), or 0 */
void gen_drop(uint8_t *mem, const void *seq);                     /* stock reset the cell to defaults: no GEN */
void gen_save(uint8_t *mem, void *prn, const void *seq);          /* <gen .../> if the cell has GEN data */
void gen_load(uint8_t *mem, const void *seq, const void *element);
void gen_attr_int(void *prn, const char *name, int32_t v);           /* follow.c writes its attributes the same way */
int32_t gen_rd(const void *el, const char *name, int32_t def, int32_t lo, int32_t hi);   /* an int attribute in range, else def */
void euc_save(uint8_t *mem, void *prn, const void *seq);          /* the Euclid rings ride along (euclidtab.c) */
void euc_load(uint8_t *mem, const void *seq, const void *element);
void euc_drop(uint8_t *mem, const void *seq);

/* bank 1 (seqmod.c): guarded entries */
void seqmod_gen_save(void *prn, const void *seq);
void seqmod_gen_load(const void *seq, const void *element);

#endif
