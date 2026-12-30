/* See guidechord.h. */
#include "guidechord.h"

#pragma GCC optimize("Os", "no-tree-loop-distribute-patterns")

int gc_build(struct gc_table *t, const uint16_t *h, const struct gc_ev *pool, uint32_t count, uint32_t pat_len, uint32_t win)
{
    t->n = 0;
    t->len = pat_len;
    if (count > GC_EVENTS)
        count = GC_EVENTS;
    if (!win)
        win = 1;                                       /* (0 would look at the same start for ever) */
    uint32_t from = 0;                                 /* the next group starts at or after this */
    while (t->n < GC_MAX) {
        uint32_t st = 0xffffffffu;
        for (uint32_t j = 0; j < count; j++) {
            const struct gc_ev *e = &pool[h[j] & 0x3fffu];
            if (e->type == 1 && e->length && e->pitch < 128 && e->start < pat_len && e->start >= from && e->start < st)
                st = e->start;
        }
        if (st == 0xffffffffu || st / GC_UNIT > 0xffffu)
            break;
        unsigned low = 128, mask = 0;
        for (uint32_t j = 0; j < count; j++) {
            const struct gc_ev *e = &pool[h[j] & 0x3fffu];
            if (e->type != 1 || !e->length || e->pitch > 127)
                continue;
            int in = e->start >= st ? e->start - st < win : e->start + e->length > st + win;
            if (!in)
                continue;
            mask |= 1u << (e->pitch % 12u);
            if (e->pitch < low)
                low = e->pitch;
        }
        from = st + win;
        uint16_t pcs = (uint16_t)(mask | (low % 12u) << 12);
        if (t->n && t->c[t->n - 1].pcs == pcs)
            continue;                                  /* the same chord again: it holds on */
        t->c[t->n].start = (uint16_t)(st / GC_UNIT);
        t->c[t->n].pcs = pcs;
        t->n++;
    }
    return t->n;
}

int gc_index(const struct gc_table *t, uint32_t tick)
{
    int k = (int)t->n - 1;                             /* before the first chord: the last one, the pattern loops */
    if (k < 0)
        return -1;
    if (t->len)
        tick %= t->len;
    for (int i = 0; i < (int)t->n; i++)
        if (t->c[i].start <= tick / GC_UNIT)
            k = i;
    return k;
}

static unsigned has(unsigned pcs, int pc) { return pcs >> ((unsigned)pc % 12u) & 1u; }

int gc_root(unsigned pcs)
{
    int low = (int)(pcs >> 12), best = -1, root = low;
    for (int k = 0; k < 12; k++) {
        int r = (low + k) % 12;                        /* the lowest note first: it wins a tie */
        if (!has(pcs, r))
            continue;
        int s = (has(pcs, r + 7) ? 4 : 0) + (has(pcs, r + 3) || has(pcs, r + 4) ? 2 : 0) + (k == 0 ? 1 : 0);
        if (s > best) {
            best = s;
            root = r;
        }
    }
    return root;
}

int gc_fifth(unsigned pcs, int root)
{
    return has(pcs, root + 7) ? 7 : has(pcs, root + 6) ? 6 : has(pcs, root + 8) ? 8 : 7;
}

int gc_third(unsigned pcs, int root)
{
    static const uint8_t t[4] = {4, 3, 5, 2};
    for (int i = 0; i < 4; i++)
        if (has(pcs, root + t[i]))
            return t[i];
    return -1;
}

/* the motif: root root fifth root(third) fifth root, over again */
static int motif(unsigned pcs, unsigned i, int third)
{
    int r = gc_root(pcs), b = 36 + r;
    i %= 6u;
    if (i == 2u || i == 4u)
        return b + gc_fifth(pcs, r);
    if (i == 3u && third) {
        int q = gc_third(pcs, r);
        return q < 0 ? b : b + q;
    }
    return b;
}

int gc_bass_note(unsigned now, unsigned next, int change, unsigned i, unsigned inext, int ind, uint32_t rnd)
{
    unsigned r1 = rnd % 100u, r2 = rnd / 100u % 100u, r3 = rnd / 10000u % 100u;
    int third = ind >= 50 && r2 < 50u;
    if (change)                                        /* the last hit of this chord: lead into the next root, in some bars */
        return i && ind >= 25 && r1 < (ind < 50 ? 50u : 70u) ? 36 + gc_root(next) - 1 : motif(now, i, third);
    if (ind >= 75 && (i & 1u) && !(inext & 1u) && (int)r3 < 40 + (ind - 75) * 60 / 25) {
        static const int8_t off[4] = {1, -1, 2, -2};   /* a half or a whole step beside the next note, which resolves it */
        int m = motif(now, inext, third), v = m + off[(rnd >> 7 ^ i >> 1) & 3u];
        return v < 35 ? 2 * m - v : v;                 /* under C2 (a C a tone down): the same step above instead */
    }
    return motif(now, i, third);
}
