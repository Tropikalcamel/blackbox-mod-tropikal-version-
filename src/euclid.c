/* Euclid sequencers, shared core: see euclid.h. Bank 2. */
#include "euclid.h"

#ifdef EUC_FIRMWARE
typedef int64_t (*ldiv_fn)(int64_t a, int64_t b);
#define ldiv64 ((ldiv_fn)(0x080c8494u | 1u))            /* the firmware's __aeabi_ldivmod, as drum.c */
#else
static int64_t ldiv64(int64_t a, int64_t b) { return a / b; }
#endif

static int64_t floor_div(int64_t a, int64_t b)          /* b > 0 */
{
    if (!((uint64_t)a >> 32) && !((uint64_t)b >> 32))   /* hours of playing fit: the chip's own divide, not the library's */
        return (uint32_t)a / (uint32_t)b;
    int64_t q = ldiv64(a, b);
    if (q * b > a)
        q--;
    return q;
}

static uint32_t wrap(int32_t k, uint32_t m)             /* k mod m, never negative */
{
    int32_t r = k % (int32_t)m;
    return (uint32_t)(r < 0 ? r + (int32_t)m : r);
}

int64_t euc_time(int64_t k, int32_t unit, unsigned n, unsigned d)
{
    return floor_div(2 * k * unit * (int64_t)d + (int64_t)n, 2 * (int64_t)n);
}

int64_t euc_first(int64_t t, int32_t unit, unsigned n, unsigned d)
{
    int64_t k = floor_div(t * (int64_t)n, (int64_t)unit * d);    /* at or before t: its rounded time is never past t */
    for (int guard = 0; guard < 4 && euc_time(k, unit, n, d) < t; guard++)
        k++;
    return k;
}

int euc_hit(const struct euc_lane *l, int32_t k)
{
    uint32_t P = l->pulses, H = l->hits;
    if (!P || !H)
        return 0;
    if (H > P)
        H = P;
    uint32_t x = wrap(k + l->rot, P) * H, j = x / P;    /* x mod P < H: exactly H of P pulses, spread evenly */
    return x - j * P < H ? (int)j + 1 : 0;
}

unsigned euc_pulse(const struct euc_lane *l, int32_t k, int32_t k0, unsigned n, unsigned d, uint32_t seed)
{
    int j = euc_hit(l, k - k0);
    if (!j)
        return 0;
    if (l->prob < 100) {                                /* the same pulse always rolls the same */
        uint32_t h = seed ^ ((uint32_t)k * 0x9e3779b9u);
        h ^= h >> 16; h *= 0x85ebca6bu; h ^= h >> 13; h *= 0xc2b2ae35u; h ^= h >> 16;
        if (h % 100u >= l->prob)
            return 0;
    }
    uint32_t H = l->hits > l->pulses ? l->pulses : l->hits, A = l->accent > H ? H : l->accent, w;
    if (A && ((uint32_t)(j - 1) * A) % H < A) {
        w = 255;                                        /* strong by the second Euclid, over the hits */
    } else {                                            /* else by where it falls on the straight beat */
        uint32_t q = wrap(k, 16u * n) * d % (16u * n);  /* in 1/n steps from the bar (16 steps) */
        w = !q ? 255 : !(q % (4u * n)) ? 192 : !(q % (2u * n)) ? 96 : 0;
    }
    int v = l->level, low = v < 60 ? v : 60;            /* GEN's Dum curve: a weak hit loses up to 25, not below 60 */
    v -= (int)((255u - w) * 25u / 255u);
    v = v < low ? low : v;
    return (unsigned)(v < 1 ? 1 : v > 127 ? 127 : v);
}
