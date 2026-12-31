/*
 * Host test of the automation core (src/auto.c). Build: gcc -I src tests/auto/test_auto_core.c src/auto.c
 *
 * It checks the row table (alloc, find, free, the numbering that closes a gap), the curve reader against a
 * double-precision reference, and the rubato maths: the factor's shape, and that the integral of 1 / factor
 * is what a step's length comes out as.
 */
#include "auto.h"
#include <stdio.h>
#include <string.h>
#include <math.h>
#include <stdlib.h>

static int fails, checks;
#define CK(c, ...) do { checks++; if (!(c)) { if (fails++ < 25) { printf("FAIL " __VA_ARGS__); puts(""); } } } while (0)

static struct auto_pool pool;

/* the reference: what the comment in auto.h says the value is */
static double ref_value(const struct auto_row *r, unsigned len, unsigned step, unsigned frac)
{
    unsigned pt = (frac * AUTO_PTS) >> 8;
    double v;
    unsigned a = auto_point(&pool, r, len, step, pt);
    if (r->type) {
        v = a;
    } else {
        unsigned nx = pt + 1, ns = step;
        if (nx >= AUTO_PTS) { nx = 0; ns = step + 1; }
        unsigned b = auto_point(&pool, r, len, ns, nx);
        double f = ((frac * AUTO_PTS) & 0xff) / 256.0;
        v = a + (b - (double)a) * f;
    }
    double span = r->hi >= r->lo ? r->hi - r->lo : 0;
    double out = span * v / 255.0;
    out = out * r->amount / 255.0;
    out += r->lo;
    return out > 255 ? 255 : out;
}

int main(void)
{
    auto_pool_start(&pool);
    CK(pool.used == 0, "fresh pool is empty");
    CK(auto_find(&pool, 7, 0) == 0, "nothing found in a fresh pool");

    /* --- the row table ----------------------------------------------------------------- */
    struct auto_row *r0 = auto_alloc(&pool, 7, AUTO_K_RUBATO, 0);
    CK(r0 && r0->index == 0, "rubato is row 0");
    CK(auto_alloc(&pool, 7, AUTO_K_RUBATO, 0) == r0, "only one rubato row a pattern");
    struct auto_row *r1 = auto_alloc(&pool, 7, AUTO_K_PAD, 0x4c);
    struct auto_row *r2 = auto_alloc(&pool, 7, AUTO_K_MACRO, 2);
    struct auto_row *r3 = auto_alloc(&pool, 7, AUTO_K_CC, 74);
    CK(r1 && r1->index == 1 && r2 && r2->index == 2 && r3 && r3->index == 3, "rows are numbered in order");
    CK(auto_alloc(&pool, 7, AUTO_K_PAD, 0x4c) == r1, "the same target is the same row");
    CK(pool.used == 4, "four rows used, got %u", pool.used);
    CK(auto_rows_of(&pool, 7) == 4 && auto_rows_of(&pool, 8) == 0, "rows counted per pattern");

    /* another pattern numbers its own rows from 0 */
    struct auto_row *o1 = auto_alloc(&pool, 8, AUTO_K_PAD, 0x4c);
    CK(o1 && o1->index == 1 && o1 != r1, "another pattern, its own row");

    /* the cap on rows a pattern may hold */
    for (unsigned i = 0; i < AUTO_SEQ_ROWS; i++)
        auto_alloc(&pool, 7, AUTO_K_PAD, 0x200 + i);
    CK(auto_rows_of(&pool, 7) == AUTO_SEQ_ROWS, "a pattern stops at %u rows, got %u",
       AUTO_SEQ_ROWS, auto_rows_of(&pool, 7));

    /* removing a row closes the gap */
    struct auto_row *mid = auto_find(&pool, 7, 2);
    CK(mid == r2, "row 2 is the macro row");
    auto_row_free(&pool, mid);
    CK(auto_find(&pool, 7, 2) == r3 && r3->index == 2, "the rows below move up");
    CK(auto_rows_of(&pool, 7) == AUTO_SEQ_ROWS - 1, "one row fewer");

    /* the whole pool fills and then refuses */
    auto_pool_start(&pool);
    unsigned made = 0;
    for (unsigned k = 0; k < 64; k++)
        for (unsigned i = 0; i < AUTO_SEQ_ROWS; i++)
            if (auto_alloc(&pool, 100 + k, AUTO_K_PAD, 0x300 + i))
                made++;
    CK(made == AUTO_MAX_ROWS, "the pool holds %u rows, made %u", AUTO_MAX_ROWS, made);
    CK(pool.used == AUTO_MAX_ROWS, "used counts them");

    /* --- the curve --------------------------------------------------------------------- */
    auto_pool_start(&pool);
    struct auto_row *d = auto_alloc(&pool, 1, AUTO_K_PAD, 0x4c);
    unsigned len = 16;
    srand(7);
    for (unsigned s = 0; s < len; s++)
        for (unsigned pt = 0; pt < AUTO_PTS; pt++)
            pool.pts[d->slot][s * AUTO_PTS + pt] = (uint8_t)(rand() & 0xff);
    CK(auto_point(&pool, d, len, 0, 0) == pool.pts[d->slot][0], "point 0 is the first byte");
    CK(auto_point(&pool, d, len, len, 3) == auto_point(&pool, d, len, 0, 3), "the curve wraps at len");

    for (int type = 0; type < 2; type++) {
        d->type = (uint8_t)type;
        for (int rot = -5; rot <= 5; rot++) {
            d->rotate = (int8_t)rot;
            for (unsigned lo = 0; lo < 256; lo += 51)
                for (unsigned hi = lo; hi < 256; hi += 51)
                    for (unsigned am = 0; am < 256; am += 85) {
                        d->lo = (uint8_t)lo; d->hi = (uint8_t)hi; d->amount = (uint8_t)am;
                        for (unsigned s = 0; s < len + 2; s++)
                            for (unsigned frac = 0; frac < 256; frac += 17) {
                                unsigned got = auto_value(&pool, d, len, s, frac);
                                double want = ref_value(d, len, s, frac);
                                CK(fabs((double)got - want) <= 1.0,
                                   "value t%d rot%d lo%u hi%u am%u s%u f%u: %u vs %.2f",
                                   type, rot, lo, hi, am, s, frac, got, want);
                            }
                    }
        }
    }
    d->type = 0; d->rotate = 0; d->lo = 0; d->hi = 255; d->amount = 255;

    /* a flat curve reads back flat whatever the row's settings */
    auto_clear(&pool, d, 200);
    for (unsigned s = 0; s < len; s++)
        for (unsigned frac = 0; frac < 256; frac += 9)
            CK(auto_value(&pool, d, len, s, frac) == 200, "flat curve, s%u f%u", s, frac);

    /* drawing: a Draw row writes one point, a Step row the whole step */
    auto_clear(&pool, d, 0);
    d->type = 0;
    auto_draw(&pool, d, len, 3, 5, 199);
    CK(auto_point(&pool, d, len, 3, 5) == 199 && auto_point(&pool, d, len, 3, 4) == 0, "Draw writes one point");
    d->type = 1;
    auto_draw(&pool, d, len, 4, 2, 77);
    for (unsigned pt = 0; pt < AUTO_PTS; pt++)
        CK(auto_point(&pool, d, len, 4, pt) == 77, "Step writes the whole step, pt %u", pt);
    d->type = 0;

    /* --- rubato ------------------------------------------------------------------------ */
    CK(auto_factor_q16(0) >= 32000u && auto_factor_q16(0) <= 33300u, "point 0 is about 0.5x (%u)",
       auto_factor_q16(0));
    CK(auto_factor_q16(255) >= 129000u && auto_factor_q16(255) <= 131100u, "point 255 is nearly 2x (%u)",
       auto_factor_q16(255));
    CK(auto_factor_q16(AUTO_MID) == 65536u, "the middle is exactly 1x (%u)", auto_factor_q16(AUTO_MID));
    for (unsigned i = 1; i < 256; i++)
        CK(auto_factor_q16(i) >= auto_factor_q16(i - 1), "the factor only rises, at %u", i);
    for (unsigned i = 0; i < 256; i++) {
        double want = pow(2.0, ((double)i - AUTO_MID) / AUTO_MID) * 65536.0;
        double got = auto_factor_q16(i);
        CK(fabs(got - want) / want < 0.02, "factor %u: %.0f vs %.0f", i, got, want);
    }

    struct auto_row *rb = auto_alloc(&pool, 1, AUTO_K_RUBATO, 0);
    CK(rb->index == 0, "the rubato row is row 0");
    uint32_t base = 480;
    /* a fresh rubato row is the middle everywhere: the step keeps its own length */
    for (unsigned s = 0; s < len; s++) {
        uint32_t t = auto_step_ticks(&pool, rb, len, s, base);
        CK(t == base, "a flat middle curve leaves the step alone: %u vs %u", t, base);
    }
    /* EXACTLY, for every base: the first cut rounded per point and lost up to 4 ticks a step, which moved the
       grid under a neutral row (found 2026-12-31) */
    for (uint32_t b = 1; b < 4000u; b += 7u)
        CK(auto_step_ticks(&pool, rb, len, 0, b) == b, "a neutral row keeps base %u", b);
    { uint32_t b2 = 0x3ffffu;
      CK(auto_step_ticks(&pool, rb, len, 0, b2) == b2, "... and the biggest base too: %u", b2); }
    /* 2x everywhere halves the step, 0.5x doubles it */
    auto_clear(&pool, rb, 255);
    uint32_t fast = auto_step_ticks(&pool, rb, len, 0, base);
    CK(fast > base / 2 - 6 && fast < base / 2 + 8, "2x halves the step: %u", fast);
    auto_clear(&pool, rb, 0);
    uint32_t slow = auto_step_ticks(&pool, rb, len, 0, base);
    CK(slow > base * 2 - 10 && slow < base * 2 + 10, "0.5x doubles the step: %u", slow);

    /* the integral: eight points, half of them fast, half slow */
    for (unsigned pt = 0; pt < AUTO_PTS; pt++)
        pool.pts[rb->slot][pt] = pt < 4 ? 255 : 0;
    uint32_t mixed = auto_step_ticks(&pool, rb, len, 0, base);
    double want = base / 1.989 * 0.5 + base * 2.0 * 0.5;  /* half the step at the top, half at 0.5x */
    CK(fabs((double)mixed - want) < 8.0, "the integral of 1/factor: %u vs %.0f", mixed, want);

    /* Amount 0 on row 0 means no bend at all, whatever is drawn */
    rb->lo = 0; rb->hi = 255; rb->amount = 0;
    auto_clear(&pool, rb, 255);
    uint32_t none = auto_step_ticks(&pool, rb, len, 0, base);
    CK(none > base * 2 - 10 && none < base * 2 + 10,
       "Amount 0 pins row 0 to Min (0.5x here): %u", none);
    rb->lo = AUTO_MID; rb->hi = AUTO_MID; rb->amount = 255;
    uint32_t pinned = auto_step_ticks(&pool, rb, len, 0, base);
    CK(pinned == base, "Min = Max = middle leaves the clock alone: %u", pinned);

    /* the prefix table: every step starts where the one before it ended */
    rb->lo = 0; rb->hi = 255; rb->amount = 255;
    for (unsigned s = 0; s < len; s++)
        for (unsigned pt = 0; pt < AUTO_PTS; pt++)
            pool.pts[rb->slot][s * AUTO_PTS + pt] = (uint8_t)((s * 37 + pt * 11) & 0xff);
    uint32_t tab[AUTO_STEPS + 1];
    uint32_t total = auto_prefix(&pool, rb, len, base, tab);
    CK(tab[0] == 0, "the first step starts at 0");
    uint32_t acc = 0;
    for (unsigned s = 0; s < len; s++) {
        CK(tab[s] == acc, "step %u starts at %u, table says %u", s, acc, tab[s]);
        acc += auto_step_ticks(&pool, rb, len, s, base);
        CK(tab[s + 1] > tab[s], "time only moves forward at step %u", s);
    }
    CK(total == acc && tab[len] == total, "the cycle is the sum of its steps");
    /* the bend is real: this cycle is not the plain one */
    CK(total != base * len, "a drawn curve changes the cycle's length");

    /* ---- the rubato table the clock reads (AUT 1b) ---- */
    {
        uint32_t cyc = 0;
        auto_clear(&pool, rb, AUTO_MID);                 /* neutral: the plain grid does, so no table */
        CK(auto_grid_of(&pool, 1, len, base, &cyc) == 0, "a neutral row 0 needs no table");
        auto_clear(&pool, rb, 255);                      /* 2x everywhere */
        const uint32_t *tab = auto_grid_of(&pool, 1, len, base, &cyc);
        CK(tab != 0, "a bent row 0 gives a table");
        CK(tab[0] == 0, "it starts at 0");
        CK(cyc == tab[len], "the cycle is its last point");
        CK(cyc < base * len, "2x everywhere makes the cycle shorter");
        const uint32_t *again = auto_grid_of(&pool, 1, len, base, &cyc);
        CK(again == tab, "the same table comes back without a rebuild");
        uint32_t was = tab[1];
        auto_draw(&pool, rb, len, 0, 0, 0);              /* an edit must be seen */
        tab = auto_grid_of(&pool, 1, len, base, &cyc);
        CK(tab && tab[1] > was, "an edit rebuilds the table");
        CK(auto_grid_of(&pool, 99, len, base, &cyc) == 0, "a pattern with no row 0 has no table");
        for (unsigned i = 0; i < AUTO_GRIDS + 2u; i++) { /* more patterns than slots: still answers */
            struct auto_row *r2 = auto_alloc(&pool, 100 + i, AUTO_K_RUBATO, 0);
            auto_clear(&pool, r2, 10);
            CK(auto_grid_of(&pool, 100 + i, 16, base, &cyc) != 0, "pattern %u gets a table", 100 + i);
        }
    }

    printf("%d checks, %d failures\n", checks, fails);
    return fails ? 1 : 0;
}
