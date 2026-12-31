/* GEN's ratchets as REP fields: see genrep.h. Bank 2. */
#include "genrep.h"
#include "gen_pitch.h"

#define BOUNCE_FROM  450                          /* GRID, 0 .. 1000 */
#define TRIPLET_FROM 750
#define BOUNCE_ROOM  3                            /* steps: in less, the hits are too close to tell a bounce from a roll */
#define LIFE_FROM    600
#define DYN_FROM     70                           /* DYN, 0 .. 100 */

void gen_rep_marks(const struct gen_params *p, uint32_t bar, struct gen_out *o)
{
    int life = p->tak.perf, chance = 20 + (life - LIFE_FROM) * 20 / 400;      /* the engine's own chance, on LIFE */
    for (int s = 0; s < p->length; s++) {
        o->tak.ratchet[s] = 0;
        if (life <= LIFE_FROM || !o->tak.hits[s] || o->tak.weight[s] <= 128)
            continue;
        uint32_t h = gen_xor32(p->tak.seed ^ 0x42555253u ^ (uint32_t)(s + 1 + (int)(bar & 3u) * 71) * 0x9e3779b9u);
        int m = (int)(h % 100u);
        if (m < chance)
            o->tak.ratchet[s] = m * 10 < chance * 3 ? 2 : 1;
    }
}

/* DYN over 70 % (Roi, 2026-12-31: "like a fill"): one ratchet that closes every 4th bar, from 80 % every 2nd, over 90 % on
   both lanes; its kind is drawn anew each time. How many passes make the phrase: a pass of 32 steps is 2 bars, of 64 is 4. */
#define DYN_TWO      80
#define DYN_BOTH     90

int gen_phrase_end(uint32_t bar, int len, unsigned bars)
{
    unsigned passes = bars / (len > 47 ? 4u : len > 23 ? 2u : 1u);
    return passes < 2u || bar % passes == passes - 1u;
}

static unsigned dyn_kind(uint32_t seed, uint32_t bar, int room, int strong, int *span)
{
    uint32_t h = gen_xor32(seed ^ 0x44594e52u ^ (bar + 1u) * 0x85ebca6bu);
    unsigned kind = h >> 8 & 3u, more = h >> 16 & 1u;
    if (kind == REP_BOUNCE && room < BOUNCE_ROOM)
        kind = REP_STRAIGHT;
    *span = room > 4 ? 4 : room;
    return (kind == REP_BOUNCE ? 8u : *span < 2 ? 2u + more : *span < 3 ? 4u : 6u) | kind << 4 | (unsigned)(strong ? REP_RISE : REP_FADE) << 6;
}

/* the lane's last hit, if it is in the bar's second half; else -1 */
static int last_hit(const struct gen_lane_o *L, int len)
{
    for (int s = len - 1; s >= len / 2; s--)
        if (L->hits[s])
            return s;
    return -1;
}

static unsigned grid_kind(unsigned mark, unsigned grid, int room, int strong, int *span)
{
    *span = 1;
    if (grid < BOUNCE_FROM || (grid < TRIPLET_FROM && room < BOUNCE_ROOM))
        return mark + 1u;                                                      /* 2 or 3 in the step, as the engine means it */
    if (grid >= TRIPLET_FROM) {
        if (mark < 2u || room < 2)
            return 2u | REP_TRIPLET << 4;                                      /* 3 hits */
        *span = 2;
        return 4u | REP_TRIPLET << 4 | (unsigned)(strong ? REP_RISE : REP_FADE) << 6;    /* 6 hits over two steps */
    }
    *span = room > 4 ? 4 : room;
    return 8u | REP_BOUNCE << 4 | (unsigned)(strong ? REP_RISE : REP_FADE) << 6;
}

#define LOOP_LOOK 24                              /* bars looked back; a place unchanged for so long (1 in 1,000) changes */

uint32_t gen_loop_draw(uint32_t key, uint32_t bar)
{
    uint32_t b = bar, end = bar > LOOP_LOOK ? bar - LOOP_LOOK : 0u;
    while (b > end && (gen_xor32(key ^ (b + 1u) * 0x85ebca6bu) * 0x9e3779b1u) >> 30)      /* the product: xor32 alone would change the same places together */
        b--;
    uint32_t h = gen_xor32(key ^ 0x54555249u ^ (b + 1u) * 0xc2b2ae35u) * 0x9e3779b1u;
    return h ^ h >> 15;
}

unsigned gen_glitch(uint32_t h, unsigned ind, int room, int *span)
{
    unsigned r = h >> 9 & 7u, shape = (h >> 16 & 1u ? REP_FADE : REP_RISE) << 6;
    if (h % 100u >= 25u + ind / 2u)
        return 0;
    if (room >= BOUNCE_ROOM && r < 5u) {
        *span = room > 4 ? 4 : room;
        return 8u | REP_BOUNCE << 4 | shape;
    }
    *span = room > 1 && r & 1u ? 2 : 1;
    return (2u + (h >> 20 & 1u) + (*span > 1 ? 2u : 0u) + (ind > 50u ? h >> 21 & 1u : 0u)) | (h >> 24) % 3u << 4 | shape;
}

/* a follower's own repeats: 0 = none on this hit */
static unsigned role_kind(const struct gen_follow *how, uint32_t seed, uint32_t bar, int s, unsigned grid, int room, int strong, int *span)
{
    uint32_t x = seed ^ 0x474c5443u ^ (uint32_t)(s + 1) * 0x9e3779b9u;
    if (how->role == GEN_AS_GLITCH)
        return gen_glitch(gen_loop_draw(x, bar), how->ind, room, span);
    uint32_t h = gen_xor32(x);
    return h % 100u >= 20u + how->ind * 3u / 10u ? 0u : grid_kind(1u + (h >> 9 & 1u), grid, room, strong, span);   /* GRID picks the kind */
}

/* Perc closes the 4 bars: Dum rolls over the first half of the last beat, Tak, twice as fast, over the second. A pitched Tak stays */
static uint64_t close_phrase(struct gen_out *o, int len, int keep_tak)
{
    int beat = len < 8 ? 2 : len < 16 ? len / 4 : 4, half = beat / 2, a = len - beat, b = len - half;
    for (int s = a; s < len; s++) {
        o->dum.hits[s] = o->dum.orn[s] = o->clap[s] = 0;
        if (!keep_tak)
            o->tak.hits[s] = o->tak.orn[s] = 0;
    }
    struct { struct gen_lane_o *L; int at, span; unsigned f; } roll[2] = {
        {&o->dum, a, keep_tak ? beat : half, (keep_tak ? 8u : 4u) | REP_RISE << 6}, {&o->tak, b, half, 8u | REP_RISE << 6}};
    for (int i = 0; i < (keep_tak ? 1 : 2); i++) {
        struct gen_lane_o *L = roll[i].L;
        int s = roll[i].at;
        L->hits[s] = L->prob[s] = 100;
        L->weight[s] = 255;
        L->ratchet[s] = (uint8_t)roll[i].f;
        L->gate[s] = (uint8_t)roll[i].span;
    }
    return ((uint64_t)1 << a | (uint64_t)1 << b);
}

static void lane(struct gen_lane_o *L, const struct gen_params *p, uint32_t seed, uint32_t bar, const uint8_t *tfl, int fill,
                 const struct gen_follow *how)
{
    int len = p->length;
    for (int s = 0; s < len; s++) {
        unsigned mark = L->ratchet[s], f;
        int room = 1, span = 1;
        L->ratchet[s] = 0;
        if (!L->hits[s] || (s != fill && tfl && tfl[s] & GEN_TF_TRILL))        /* a trill is a repeat already */
            continue;
        while (s + room < len && !L->hits[s + room] && !(how && how->role && how->lead >> (s + room) & 1u))
            room++;
        int strong = s + room >= len || L->weight[s + room] > 192;
        if (s == fill)
            f = dyn_kind(seed, bar, room, strong, &span);
        else if (mark)
            f = grid_kind(mark, p->grid, room, strong, &span);
        else
            f = how && how->role ? role_kind(how, seed, bar, s, p->grid, room, strong, &span) : 0;
        if (!f)
            continue;
        L->ratchet[s] = (uint8_t)f;
        L->gate[s] = (uint8_t)span;
        for (int i = 1; i < span; i++)
            L->orn[s + i] = 0;                                                 /* no ghost hit inside the repeats */
    }
}

uint64_t gen_reps(const struct gen_params *p, uint32_t bar, struct gen_out *o, const uint8_t *tfl, const struct gen_follow *how)
{
    int d = -1, t = -1, closes = how && how->role == GEN_AS_PERC && p->length >= 4 && gen_phrase_end(bar, p->length, 4u);
    if (!closes && p->dyn > DYN_FROM && gen_phrase_end(bar, p->length, p->dyn >= DYN_TWO ? 2u : 4u)) {
        d = last_hit(&o->dum, p->length);
        t = last_hit(&o->tak, p->length);
        if (t >= 0 && p->dyn <= DYN_BOTH)
            d = -1;                                                            /* Tak's, Dum's when Tak has none */
    }
    lane(&o->dum, p, p->dum.seed, bar, 0, d, how);
    lane(&o->tak, p, p->tak.seed, bar, tfl, t, how);
    if (closes) {
        int from = p->length - (p->length < 8 ? 2 : p->length < 16 ? p->length / 4 : 4);
        for (int s = 0; s < from; s++) {                                       /* repeats that ran into the roll end before it */
            if (o->dum.ratchet[s] && s + o->dum.gate[s] > from)
                o->dum.gate[s] = (uint8_t)(from - s);
            if (!how->keep_tak && o->tak.ratchet[s] && s + o->tak.gate[s] > from)
                o->tak.gate[s] = (uint8_t)(from - s);
        }
        return close_phrase(o, p->length, how->keep_tak);
    }
    return 0;
}
