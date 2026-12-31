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

static uint32_t scramble(uint32_t h)
{
    h ^= h >> 16; h *= 0x85ebca6bu; h ^= h >> 13; h *= 0xc2b2ae35u; h ^= h >> 16;
    return h;
}

int32_t euc_pos(const struct euc_lane *l, int32_t k, int32_t k0, unsigned dir, uint32_t seed)
{
    int32_t c = k - k0;
    uint32_t P = l->pulses;
    if (dir == EUC_FWD || P < 2)
        return c;
    if (dir == EUC_REV)                                 /* pulse 0 stays on the start, then the last, the one before .. */
        return (int32_t)wrap(-c, P);
    if (dir == EUC_PING) {                              /* the two ends sound once, as the stock steps' ping-pong */
        uint32_t w = wrap(c, 2u * P - 2u);
        return (int32_t)(w < P ? w : 2u * P - 2u - w);
    }
    return (int32_t)(scramble(~seed ^ ((uint32_t)k * 0x9e3779b9u)) % P);       /* ~seed: not PROB's roll */
}

unsigned euc_pulse(const struct euc_lane *l, int32_t k, int32_t k0, unsigned n, unsigned d, uint32_t seed)
{
    int j = euc_hit(l, k - k0);
    if (!j)
        return 0;
    if (l->prob < 100) {                                /* the same pulse always rolls the same */
        if (scramble(seed ^ ((uint32_t)k * 0x9e3779b9u)) % 100u >= l->prob)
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

int euc_mut(const struct euc_lane *l, int32_t k, uint32_t seed)
{
    uint32_t h = scramble(seed * 0x01000193u ^ 0x4d55540u ^ ((uint32_t)k * 0x9e3779b9u));
    if (!l->accent || h % 100u >= l->accent)
        return 0;
    static const int8_t step[8] = {1, -1, 2, -2, 1, -1, 3, -3};     /* near ones more often */
    return step[h >> 16 & 7u];
}

int euc_pitch(const uint8_t *off, int count, int root, int degree, int oct)
{
    if (count < 1 || count > 12)
        return 60 + root;
    while (degree < 0) {
        degree += count;
        oct--;
    }
    int p = 60 + root + off[degree % count] + 12 * (degree / count + oct);
    while (p > 127)
        p -= 12;
    while (p < 0)
        p += 12;
    return p;
}
