/*
 * Automation table: the core (bank 2). See auto.h for the model and why the pool is a heap block.
 *
 * Everything here is pure: it reads and writes the pool and nothing else, so the host test
 * (tests/auto/test_auto_core.c) builds the same file and checks it against a reference.
 */
#include <stdint.h>
#include "auto.h"

/* 2^(k/16) in Q16, k = 0 .. 15: the rubato factor's curve, so no libm and no float in the audio path. */
static const uint32_t pow2_q16[16] = {
    65536, 68438, 71468, 74632, 77936, 81386, 84990, 88752,
    92682, 96785, 101070, 105545, 110218, 115098, 120194, 125515
};

/*
 * factor(point) = 2 ^ ((point - AUTO_MID) / AUTO_MID): point 0 = 0.5x, AUTO_MID = exactly 1x, 255 = 1.99x.
 * The fraction goes through the table above, the whole part is a shift, so no float and no libm.
 */
uint32_t auto_factor_q16(unsigned point)
{
    if (point > 255u)
        point = 255u;
    /* the exponent in 1/256 of an octave: (p - AUTO_MID) / AUTO_MID, so the middle is exactly 1x
       (nothing changes) and point 0 exactly 0.5x; the top reaches 1.99x, half a cent short of 2x. */
    unsigned t = 2u * point;
    int whole = (int)(t >> 8) - 1;               /* -1, 0 or 1 */
    unsigned rem = t & 0xffu;
    unsigned i = rem >> 4, f = rem & 15u;
    uint32_t m = pow2_q16[i];
    uint32_t nx = i < 15u ? pow2_q16[i + 1u] : 131072u;
    m += ((nx - m) * f + 8u) / 16u;              /* between two table points, so the bend is smooth */
    uint32_t v = whole >= 0 ? (m << whole) : (m >> (-whole));
    return v ? v : 1u;
}

void auto_pool_start(struct auto_pool *p)
{
    /* a heap block is whatever was there before: the lanes and the rubato tables have to read as unused */
    volatile uint32_t *w = (volatile uint32_t *)(void *)p;
    for (unsigned i = 0; i < sizeof *p / 4u; i++)
        w[i] = 0;
    for (unsigned i = 0; i < AUTO_MAX_ROWS; i++) {
        p->row[i].key = AUTO_FREE_KEY;
        p->row[i].kind = AUTO_K_FREE;
        p->row[i].slot = (uint8_t)i;
    }
    p->used = 0;
    p->rr = 0;
    p->magic = AUTO_MAGIC;
}

unsigned auto_rows_of(struct auto_pool *p, unsigned key)
{
    unsigned n = 0;
    for (unsigned i = 0; i < AUTO_MAX_ROWS; i++)
        if (p->row[i].kind != AUTO_K_FREE && p->row[i].key == (uint16_t)key)
            n++;
    return n;
}

struct auto_row *auto_find(struct auto_pool *p, unsigned key, unsigned index)
{
    for (unsigned i = 0; i < AUTO_MAX_ROWS; i++)
        if (p->row[i].kind != AUTO_K_FREE && p->row[i].key == (uint16_t)key &&
            p->row[i].index == (uint8_t)index)
            return &p->row[i];
    return 0;
}

/*
 * Who already has this target. A macro, a send or a pad parameter belongs to one pattern only (Roi, 2026-12-31:
 * "a macro can be used only by one seq ... if not I believe it will be a mess"), so the picker asks first.
 * Pad rows carry the pad they write, so the same parameter on another pad is another target.
 */
struct auto_row *auto_owner(struct auto_pool *p, unsigned kind, unsigned target, unsigned pad)
{
    if (kind == AUTO_K_FREE || kind == AUTO_K_RUBATO)
        return 0;
    for (unsigned i = 0; i < AUTO_MAX_ROWS; i++) {
        struct auto_row *r = &p->row[i];
        if (r->kind == (uint8_t)kind && r->target == (uint16_t)target &&
            (kind != AUTO_K_PAD || r->pad == (uint8_t)pad))
            return r;
    }
    return 0;
}

struct auto_row *auto_alloc(struct auto_pool *p, unsigned key, unsigned kind, unsigned target)
{
    if (kind == AUTO_K_FREE)
        return 0;
    /* row 0 is the rubato row and there is only ever one of it a pattern */
    unsigned index = kind == AUTO_K_RUBATO ? 0u : 1u;
    if (kind == AUTO_K_RUBATO) {
        struct auto_row *e = auto_find(p, key, 0);
        if (e)
            return e;
    } else {
        /* the same target twice in one pattern is the same row */
        for (unsigned i = 0; i < AUTO_MAX_ROWS; i++) {
            struct auto_row *r = &p->row[i];
            if (r->kind == kind && r->key == (uint16_t)key && r->target == (uint16_t)target)
                return r;
            if (r->kind != AUTO_K_FREE && r->key == (uint16_t)key && r->index >= index)
                index = (unsigned)r->index + 1u;
        }
        if (index >= AUTO_SEQ_ROWS)
            return 0;
    }
    for (unsigned i = 0; i < AUTO_MAX_ROWS; i++) {
        struct auto_row *r = &p->row[i];
        if (r->kind != AUTO_K_FREE)
            continue;
        r->key = (uint16_t)key;
        r->target = (uint16_t)target;
        r->type = 0;
        r->lo = 0;
        r->hi = 255;
        r->amount = 255;
        r->rotate = 0;
        r->pad = 0;
        r->slot = (uint8_t)i;
        r->last = 0;
        r->sent = 0;
        r->index = (uint8_t)index;
        p->used++;
        auto_clear(p, r, kind == AUTO_K_RUBATO ? AUTO_MID : 0u);
        __asm__ volatile("" ::: "memory");       /* the kind last: the audio task must not play a half-made row */
        r->kind = (uint8_t)kind;
        return r;
    }
    return 0;
}

void auto_row_free(struct auto_pool *p, struct auto_row *r)
{
    if (!r || r->kind == AUTO_K_FREE)
        return;
    p->ver++;
    unsigned key = r->key, index = r->index;
    r->kind = AUTO_K_FREE;
    r->key = AUTO_FREE_KEY;
    if (p->used)
        p->used--;
    /* the rows below move up, so the table stays 0, 1, 2 .. with no gap */
    for (unsigned i = 0; i < AUTO_MAX_ROWS; i++) {
        struct auto_row *q = &p->row[i];
        if (q->kind != AUTO_K_FREE && q->key == (uint16_t)key && q->index > index)
            q->index--;
    }
}

static unsigned clamp_len(unsigned len)
{
    if (len == 0)
        return 1u;
    return len > AUTO_STEPS ? AUTO_STEPS : len;
}

unsigned auto_point(const struct auto_pool *p, const struct auto_row *r, unsigned len, unsigned step,
                    unsigned pt)
{
    len = clamp_len(len);
    int s = (int)(step % len) - (int)r->rotate;
    s %= (int)len;
    if (s < 0)
        s += (int)len;
    if (pt >= AUTO_PTS)
        pt = AUTO_PTS - 1u;
    return p->pts[r->slot][(unsigned)s * AUTO_PTS + pt];
}

unsigned auto_value(const struct auto_pool *p, const struct auto_row *r, unsigned len, unsigned step,
                    unsigned frac)
{
    if (frac > 255u)
        frac = 255u;
    unsigned pt = (frac * AUTO_PTS) >> 8;                       /* 0 .. 7 */
    unsigned a = auto_point(p, r, len, step, pt);
    unsigned v8;                                                /* the curve, in 1/256 of a point's unit */
    if (r->type) {                                              /* Step: flat over the whole step */
        v8 = a << 8;
    } else {                                                    /* Draw: between this point and the next */
        unsigned nx = pt + 1u, ns = step;
        if (nx >= AUTO_PTS) {
            nx = 0;
            ns = step + 1u;
        }
        unsigned b = auto_point(p, r, len, ns, nx);
        unsigned f = (frac * AUTO_PTS) & 0xffu;                 /* position between the two points */
        v8 = (a << 8) + (unsigned)((((int)b - (int)a) * (int)f));
    }
    /* Min / Max over the target's own range, then Amount as the depth from Min. One division, so the
       rounding error stays below half a step of the target's range. */
    unsigned span = r->hi >= r->lo ? (unsigned)(r->hi - r->lo) : 0u;
    uint32_t num = (uint32_t)span * v8 * r->amount;
    unsigned out = (unsigned)r->lo + (unsigned)((num + 255u * 255u * 128u) / (255u * 255u * 256u));
    return out > 255u ? 255u : out;
}

uint32_t auto_step_ticks(const struct auto_pool *p, const struct auto_row *r, unsigned len, unsigned step,
                         uint32_t base_ticks)
{
    /* The step's length is the integral of 1 / factor over its points: each point owns 1/8 of the step.
       The division is done ONCE PER POINT ON A CONSTANT, not on the step: u = 2^29 / factor is exactly 8192 at
       1x, so eight neutral points sum to 65536 and the step comes back as base_ticks exactly. Rounding the
       ticks per point instead (the first cut) lost up to 4 ticks a step on a neutral row, which moved the grid.
       Only the last step is 64 bit, a multiply and a shift: the firmware has no 64-bit divide. */
    uint32_t sum = 0;
    uint32_t b = base_ticks > AUTO_BASE_MAX ? AUTO_BASE_MAX : base_ticks;
    for (unsigned pt = 0; pt < AUTO_PTS; pt++) {
        unsigned raw = auto_point(p, r, len, step, pt);
        /* Min / Max / Amount act on row 0 too, around the middle (no change) */
        unsigned span = r->hi >= r->lo ? (unsigned)(r->hi - r->lo) : 0u;
        unsigned v = (unsigned)r->lo +
                     (span * raw * r->amount + 255u * 255u / 2u) / (255u * 255u);
        if (v > 255u)
            v = 255u;
        uint32_t f = auto_factor_q16(v);
        sum += ((1u << 29) + (f >> 1)) / f;       /* 8192 at 1x: an eighth of the step, Q16 */
    }
    uint32_t t = (uint32_t)(((uint64_t)b * sum + 32768u) >> 16);
    return t ? t : 1u;
}

uint32_t auto_prefix(const struct auto_pool *p, const struct auto_row *r, unsigned len, uint32_t base_ticks,
                     uint32_t *out)
{
    unsigned n = clamp_len(len);
    uint32_t acc = 0;
    for (unsigned s = 0; s < n; s++) {
        out[s] = acc;
        acc += auto_step_ticks(p, r, n, s, base_ticks);
    }
    out[n] = acc;
    return acc;
}

/*
 * The rubato table for a pattern, in 1/den ticks. Rebuilt only when the pool changed (any edit bumps p->ver) or
 * the pattern's length or base step did; a neutral row 0 answers 0, so the plain grid is used and nothing is
 * recomputed. The caller is the clock, in the audio task: no allocation and no division here beyond the rebuild.
 */
const uint32_t *auto_grid_of(struct auto_pool *p, unsigned key, unsigned len, uint32_t base, uint32_t *cycle)
{
    if (!p || p->magic != AUTO_MAGIC || !base || base > AUTO_BASE_MAX)
        return 0;
    len = clamp_len(len);
    struct auto_row *r = auto_find(p, key, 0);
    if (!r || r->kind != AUTO_K_RUBATO)
        return 0;
    struct auto_grid *g = 0, *free_slot = 0;
    for (unsigned i = 0; i < AUTO_GRIDS; i++) {
        if (p->grid[i].used && p->grid[i].key == (uint16_t)key) {
            g = &p->grid[i];
            break;
        }
        if (!free_slot && !p->grid[i].used)
            free_slot = &p->grid[i];
    }
    if (!g)
        g = free_slot ? free_slot : &p->grid[key % AUTO_GRIDS];
    if (g->key != (uint16_t)key || g->ver != p->ver || g->base != base || g->len != (uint8_t)len || !g->used) {
        g->key = (uint16_t)key;
        g->ver = p->ver;
        g->base = base;
        g->len = (uint8_t)len;
        g->cycle = auto_prefix(p, r, len, base, g->tab);
        g->used = 1;
        for (unsigned sx = 0; sx < len; sx++)            /* a row that bends nothing: let the plain grid do it */
            if (g->tab[sx + 1] - g->tab[sx] != base) {
                g->used = 1;
                goto bent;
            }
        g->used = 2;
bent:;
    }
    if (g->used != 1)
        return 0;
    if (cycle)
        *cycle = g->cycle;
    return g->tab;
}

void auto_draw(struct auto_pool *p, struct auto_row *r, unsigned len, unsigned step, unsigned pt,
               unsigned value)
{
    len = clamp_len(len);
    unsigned s = step % len;
    p->ver++;
    if (value > 255u)
        value = 255u;
    if (r->type) {                       /* Step rows hold one value over the whole step */
        for (unsigned i = 0; i < AUTO_PTS; i++)
            p->pts[r->slot][s * AUTO_PTS + i] = (uint8_t)value;
    } else {
        if (pt >= AUTO_PTS)
            pt = AUTO_PTS - 1u;
        p->pts[r->slot][s * AUTO_PTS + pt] = (uint8_t)value;
    }
}

void auto_clear(struct auto_pool *p, struct auto_row *r, unsigned value)
{
    p->ver++;
    if (value > 255u)
        value = 255u;
    for (unsigned i = 0; i < AUTO_ROW_PTS; i++)
        p->pts[r->slot][i] = (uint8_t)value;
}
