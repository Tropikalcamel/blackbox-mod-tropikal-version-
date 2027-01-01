/*
 * Automation table (AUT 1a). Original 1010music Blackbox, firmware 3.1.9. See /mnt/project-files/automation/.
 *
 * One table per SEQUENCE PATTERN (the cell key gen.h uses: pattern * 20 + row * 5 + column), opened from the
 * "..." menu. Row 0 is always N:D / time (rubato); rows 1.. are added when a parameter is sent to Automate.
 * A row is one curve of AUTO_STEPS steps x AUTO_PTS points, one byte a point, with its own Min / Max, Rotate
 * and Amount. Draw rows are read interpolated, Step rows flat.
 *
 * MEMORY (the permanent block is spent: registry section 2). Everything but one pointer lives in a heap block
 * taken on demand, the way dynmem.c takes Prism's and the inserts': struct auto_pool below, AUTO_POOL_BYTES.
 * Permanent cost: the pool's address, 4 B at AUTO_PTR_OFFSET, plus 4 B of flags - claimed in REGISTRY.md.
 * The block is handed back before every preset load (dyn_release), so a project load meets the pool as stock
 * would. Curves are reloaded from the project file afterwards.
 *
 * Bank 2 holds all of this (auto.c). Bank 1 only calls in, and only when b2_live().
 */
#ifndef AUTO_H
#define AUTO_H
#include <stdint.h>

#define AUTO_MAX_ROWS   32u           /* rows in the whole project, shared by every sequence */
#define AUTO_SEQ_ROWS   8u            /* rows one pattern may hold, row 0 included */
#define AUTO_STEPS      64u           /* a curve's length; a longer sequence wraps the curve */
#define AUTO_PTS        8u            /* points a step (Roi, 2026-12-30: "start with 8") */
#define AUTO_ROW_PTS    (AUTO_STEPS * AUTO_PTS)        /* 512 B a row */
#define AUTO_MID        128u          /* the point value that means "no change" on row 0 */

/* REGISTRY.md: the pool's address and its flags, in struct dyn_state's tail. Bank 1 reads the pointer to tell,
   without a bank 2 call, whether this project has any automation at all. */
#define AUTO_PTR_OFFSET (0x56800u + 0x37730u)
#define AUTO_FLG_OFFSET (0x56800u + 0x37734u)

/* what a row writes */
enum {
    AUTO_K_FREE = 0,
    AUTO_K_RUBATO,                    /* row 0: bends the step length (seqmod_step_ticks) */
    AUTO_K_PAD,                       /* a pad setting, posted with the knobs' own call */
    AUTO_K_MACRO,                     /* Macro 1 .. 8, written where macro_feed writes */
    AUTO_K_CC                         /* a MIDI CC on the sequence's port and channel */
};

#define AUTO_FREE_KEY   0xffffu

struct auto_row {                     /* 16 B */
    uint16_t key;                     /* the pattern's cell key, AUTO_FREE_KEY = free */
    uint16_t target;                  /* setting id (PAD), 0 .. 7 (MACRO), CC number (CC), 0 (RUBATO) */
    uint8_t  kind;                    /* AUTO_K_* */
    uint8_t  type;                    /* 0 = Draw (interpolated), 1 = Step (flat) */
    uint8_t  lo, hi;                  /* Min / Max, over the target's own range */
    uint8_t  amount;                  /* depth, 255 = full */
    int8_t   rotate;                  /* the curve is read this many steps earlier */
    uint8_t  pad;                     /* row * 4 + column of the pad it writes (AUTO_K_PAD) */
    uint8_t  slot;                    /* its place in the pool's curves */
    uint8_t  last;                    /* the value last sent (a post only on a change) */
    uint8_t  index;                   /* the number shown in the table: 0 = rubato */
    uint8_t  sent;                    /* 0 = `last` means nothing yet, so the first value always goes out */
    uint8_t  _r;
};

/*
 * What the player sampled (AUT 1b). seqmod_ratchet_tick runs once a block for each sequence that plays and knows
 * the exact tick window (TRACE-player-placement.md); it only writes the position down here. duck_block reads it
 * the next block and does the writing, where the setting queue is safe to post into.
 */
#define AUTO_LIVE       8u            /* sequences playing automation at once */
struct auto_live {
    const uint8_t *seq;               /* the engine's sequence object (CC rows need its port and channel) */
    uint16_t key;                     /* the pattern's cell key */
    uint8_t  len;                     /* the pattern's step count, clamped to AUTO_STEPS */
    uint8_t  step;                    /* the step the window starts in, on the STRAIGHT clock: what the rows read */
    uint8_t  frac;                    /* how far into it, in 1/256 */
    uint8_t  on;                      /* 2 = sampled this block, 0 = the lane went quiet */
    uint8_t  idx;                     /* under rubato: the player's step counter as last seen */
    uint8_t  gi;                      /* .. and the table's step at that moment */
    uint8_t  hstep, hfrac;            /* the step that is HEARD: the same two but under rubato. Row 0's ticker */
    uint16_t _r;
};

/*
 * The rubato grid (AUT 1b). The player's clock asks for a step's time thousands of times a minute, so the
 * cumulative table is kept here and rebuilt only when something about row 0 changes (p->ver), or the pattern's
 * length or its base step does. The times are in 1/den ticks, den being the ratio's N, so the exact ratio grid
 * and the bend live in the same number.
 */
#define AUTO_BASE_MAX   0x7fffffu     /* the biggest base step a table may be built on, in 1/den ticks */
#define AUTO_GRIDS      4u            /* sequences bending their clock at once */
struct auto_grid {
    uint16_t key;                     /* the pattern's cell key */
    uint16_t ver;                     /* the pool's version this was built from */
    uint32_t base;                    /* the step's own length in 1/den ticks */
    uint32_t cycle;                   /* the whole pattern, same units */
    uint8_t  len;                     /* steps */
    uint8_t  used;                    /* 0 = never used, 1 = a bend, 2 = neutral (the plain grid does) */
    uint16_t _r;
    uint32_t tab[AUTO_STEPS + 1];
};

struct auto_pool {
    uint32_t magic;
    uint16_t used;                    /* rows in use */
    uint8_t  rr;                      /* round robin: the row the next block starts its posts at */
    uint8_t  _r;
    struct auto_row row[AUTO_MAX_ROWS];
    uint8_t  pts[AUTO_MAX_ROWS][AUTO_ROW_PTS];
    struct auto_live live[AUTO_LIVE];
    uint16_t ver;                     /* bumped by every change a grid has to see */
    uint16_t _r2;
    struct auto_grid grid[AUTO_GRIDS];
};
#define AUTO_MAGIC      0x41555431u   /* "AUT1" */
#define AUTO_POOL_BYTES ((uint32_t)sizeof(struct auto_pool) + 0x100u)

/* The post cap a block (TRACE-cc-out-and-tick.md): the setting queue stalls its producer above 32 unread, and
   the only consumer is the audio task itself, after duck_block. 16 leaves room for the knobs. */
#define AUTO_POSTS_PER_BLOCK 16u

/* rubato: the factor is 0.5x at point 0, 1x at AUTO_MID, 2x at 255, exponential so that halving and doubling
   sit the same distance from the middle. Q16 (65536 = 1x). */
#define AUTO_Q 65536
uint32_t auto_factor_q16(unsigned point);

/* the pure core (auto.c, also built for the host test) */
void auto_pool_start(struct auto_pool *p);
struct auto_row *auto_find(struct auto_pool *p, unsigned key, unsigned index);
struct auto_row *auto_alloc(struct auto_pool *p, unsigned key, unsigned kind, unsigned target);
struct auto_row *auto_owner(struct auto_pool *p, unsigned kind, unsigned target, unsigned pad);
/* the pattern's rubato table, or 0 when row 0 is missing or neutral. base and the times are in 1/den ticks. */
const uint32_t *auto_grid_of(struct auto_pool *p, unsigned key, unsigned len, uint32_t base, uint32_t *cycle);
void auto_row_free(struct auto_pool *p, struct auto_row *r);
unsigned auto_rows_of(struct auto_pool *p, unsigned key);

/* the curve's raw point, rotate applied, for `len` steps of sequence (len is clamped to AUTO_STEPS) */
unsigned auto_point(const struct auto_pool *p, const struct auto_row *r, unsigned len, unsigned step,
                    unsigned pt);
/* the row's value 0 .. 255 at (step, fraction of the step in 1/256), Min / Max / Amount applied */
unsigned auto_value(const struct auto_pool *p, const struct auto_row *r, unsigned len, unsigned step,
                    unsigned frac);
/* row 0: the ticks one step takes, the integral of 1 / factor over its AUTO_PTS points */
uint32_t auto_step_ticks(const struct auto_pool *p, const struct auto_row *r, unsigned len, unsigned step,
                         uint32_t base_ticks);
/* row 0: the start time of every step, so the grid (seqmod_grid_thunk) stops assuming one length.
   Writes len + 1 entries; returns the cycle's length in ticks. */
uint32_t auto_prefix(const struct auto_pool *p, const struct auto_row *r, unsigned len, uint32_t base_ticks,
                     uint32_t *out);

/* write a point (the drawing hand): every point of the step for a Step row, one point for a Draw row */
void auto_draw(struct auto_pool *p, struct auto_row *r, unsigned len, unsigned step, unsigned pt,
               unsigned value);
void auto_clear(struct auto_pool *p, struct auto_row *r, unsigned value);

/* ---- the player (autoplay.c, bank 2) ---- */
/* the audio task, from seqmod_ratchet_tick: write down where this sequence's window starts */
void auto_sample(uint8_t *mem, const uint8_t *seq, const int64_t *win);
/* the audio task, from duck_block after macro_feed: pad and macro rows */
void auto_play_tick(uint8_t *engine, uint8_t *mem);
/* the audio task, from duck_block after fw_process, beside macro_cc_flush_b2: MIDI CC rows */
void auto_cc_flush(uint8_t *mem, void *midi_q);
/* a project load hands the pool back: forget what was playing */
void auto_live_drop(struct auto_pool *p);
/* the clock's way in (autoplay.c): this sequence's rubato table, in 1/den ticks, or 0 */
const uint32_t *auto_grid_for(uint8_t *mem, const uint8_t *seq, uint32_t base, unsigned *len, uint32_t *cycle);

#endif
