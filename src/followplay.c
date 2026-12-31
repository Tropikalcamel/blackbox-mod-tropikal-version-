/*
 * GEN rhythm followers (FOL 1b), bank 2. See followplay.h. Original 1010music Blackbox, firmware 3.1.9.
 *
 * What it does. A GEN sequence (live) with Link = a leader and a role Kick, Snare, Hihat, Clap, Perc or Drums does not play
 * its own hits as gen_eval puts them: gen_eval runs first, unchanged, then every step of each voice gets a score from the leader's
 * rhythm, the role and the GEN's own hit, and the best N steps play (N = the voice's own hit count, held inside a range per
 * role, wider as Independence goes up). The result is written back into gen_eval's output, so everything after it (chance,
 * velocity, ratchets, pitch, trills) is genlive.c's as before. Anything that is not a follower returns at once and touches nothing.
 *
 * Roles (Roi 2026-12-29): Drums = a kit: Dum by the Kick rule, Tak by the Snare rule, Clap by the Clap rule (Tak is the
 * melody and stays as it is when the Pitch engine is on). Kick plays Dum only; Snare, Hihat play Tak only; Clap plays
 * Clap only; the voices a role does not use are silent. Perc is the whole GEN (FEU 1e, Roi 2026-12-31: with Tak only, a GEN that is
 * mostly Dum fell silent): Tak picks its steps first (as it did alone), then Dum, then Clap, each by the Perc rule and never on a
 * step another voice has. With Pitch on Tak is never reshaped (single roles keep it as it is).
 * Not followers, output as today: Link None, a self link, any other role, a leader that is not playing, a leader without
 * live GEN data or a drum sequence, a ninth leader.
 *
 * The leader's rhythm (kick = Dum or drum pad 1, snare = Tak or drum pad 2):
 *  - a drum sequence is read straight from its events (pat + 0xc list, chan 0x100 | pad) on the transport grid, as drum.c plays it;
 *  - a GEN is read from the hits it stores one bar ahead (follow_block.slot[]): its played steps for this bar, after every chance,
 *    kept as it plays them; and the next bar, worked out in a call with no step due once the bar is half over. The follower
 *    plays in the same bar. Leader and follower meet by transport time: a leader hit belongs to the follower's step nearest
 *    in time, only within half a follower step; the leader's pass repeats (the next bar's hits stand in for every later pass).
 *    The first bar after a start or a pattern change has nothing stored: the follower works out the leader's bar once (the
 *    leader's own gen_eval, without its own follow). A pitch leader's Wire edits are not in what is stored.
 *  - nothing recurses: a follower reads only what is stored, so Seq 1 following Seq 2 following Seq 1 is two reads.
 * Cheap for the audio task: no state of its own except the slots; stack: 256 B of scores and, once a bar, a gen_out on the stack.
 * Addresses read from disassembly only: the engine's lane records are seqmod.h's; sequence object fields as genlive.c / drum.c.
 */
#include <stdint.h>
#include "followplay.h"
#include "follow.h"
#include "drum.h"

#pragma GCC optimize("Os", "no-tree-loop-distribute-patterns")

#define FN(addr) ((addr) | 1u)
typedef int64_t (*ldiv_fn)(int64_t num, int64_t den);
typedef int (*setting_fn)(const void *store, int param);
#define fw_ldiv    ((ldiv_fn)FN(0x080c8494))
#define fw_setting ((setting_fn)FN(0x08093e9c))

#define SEQ_CODE     0x18
#define SEQ_PLAYING  0xc20
#define SEQ_ON       0x58
#define SEQ_STEPMODE 0x5e
#define PAT_STEPS    0x04
#define PAT_LIST     0x0c
#define PAT_BASE     0x38
#define SEQ_STORES   0x24021c88u
#define P_ROLE       0x163
enum { R_PERC = 4, R_KICK = 5, R_SNARE = 6, R_HIHAT = 7, R_CLAP = 8, R_GLITCH = 12 };
enum { K_KICK, K_SNARE, K_HAT, K_CLAP, K_PERC, K_PERC_DUM, K_PERC_CLAP, K_KEEP = -1, K_OFF = -2 };

/* ---- the tables, in one place (Roi tunes them by ear): hits per 16 steps, locked (Independence 0) to free (100) ---- */
struct rng { uint8_t lo0, hi0, lo1, hi1; };
static const struct rng RANGE[7] = {{2, 4, 2, 7}, {1, 3, 1, 6}, {6, 10, 4, 14}, {1, 2, 1, 5}, {3, 6, 2, 10}, {1, 4, 1, 4}, {1, 2, 1, 2}};
/* kick snare hat clap perc, and Perc's Dum and Clap: the three together stay inside 16 */

/* where the leader's hits sit, per step of the follower's bar */
struct ctx {
    int len, nc;
    uint64_t head, D, T, O;              /* first step of a cell; the leader's kick (D), snare and clap (T), other drums (O) */
    uint8_t ci[64];                      /* the cell a step is in */
};

#define BIT(m, s) ((unsigned)(((m) >> (s)) & 1u))

/* the fit of a step to the role as (a, b): a when the GEN is locked to the leader, b when it is free (Independence 100) */
static void rule(int kind, const struct ctx *c, int s, int *a, int *b)
{
    int len = c->len, nx = (s + 1) % len, pv = (s + len - 1) % len;
    unsigned head = BIT(c->head, s), D = BIT(c->D, s), T = BIT(c->T, s), hnx = BIT(c->head, nx);
    unsigned ci = c->ci[s], last = (int)ci == c->nc - 1;
    switch (kind) {
    case K_KICK:
        *a = D ? 255 : head ? 170 : T ? 10 : 25;
        *b = hnx ? 230 : D ? 150 : (!head && !T) ? 170 : 60;
        break;
    case K_SNARE:
        *a = D ? 8 : head ? ((ci & 1u) ? 255 : 120) : T ? 200 : 40;
        *b = D ? 25 : head ? 110 : T ? 130 : (BIT(c->D, pv) || BIT(c->D, nx)) ? 220 : 170;
        break;
    case K_HAT:
        *a = (s & 1) ? 90 : D ? 150 : 255;
        *b = head ? 70 : (s & 1) ? 200 : 255;
        if (BIT(c->O, s) && !D)
            *a /= 2;                                 /* the leader's own hats and percussion: leave those steps free */
        break;
    case K_CLAP:
        *a = head && last ? 255 : head && (ci & 1u) ? 200 : hnx && last ? 90 : D ? 5 : 15;
        *b = D ? 40 : (T || head) ? 120 : 210;
        break;
    default:                             /* K_PERC, K_PERC_DUM, K_PERC_CLAP */
        *a = D ? 5 : T ? 30 : BIT(c->D, pv) ? 120 : 235;
        *b = D ? 90 : T ? 140 : 220;
        if (BIT(c->O, s) && !D)
            *a /= 2;
        break;
    }
}

static int popc(uint64_t m)
{
    int n = 0;
    for (; m; m &= m - 1u)
        n++;
    return n;
}

/* the steps a voice plays: its own hit count (inside the role's range), on the best-scoring steps. Ties: the earlier step.
   taken = steps another voice has already (Perc), never picked */
static uint64_t choose(int kind, const struct ctx *c, uint64_t own, uint64_t taken, const uint8_t *weight, uint32_t seed, uint32_t bar, int ind,
                       uint64_t *soft)
{
    int len = c->len, cnt = popc(own);
    if (!cnt)
        return 0;                                   /* a voice with no hit of its own stays silent */
    const struct rng *r = &RANGE[kind];
    int lo = r->lo0 + ((int)r->lo1 - (int)r->lo0) * ind / 100, hi = r->hi0 + ((int)r->hi1 - (int)r->hi0) * ind / 100;
    int c16 = (cnt * 16 + len / 2) / len;
    c16 = c16 < lo ? lo : c16 > hi ? hi : c16;
    int N = (c16 * len + 8) / 16;
    N = N < 1 ? 1 : N > len ? len : N;
    int32_t score[64];
    for (int s = 0; s < len; s++) {
        int a, b;
        rule(kind, c, s, &a, &b);
        int fit = a + (b - a) * ind / 100;
        fit = 255 - (255 - fit) * (100 - ind * 6 / 10) / 100;
        int own0 = BIT(own, s) ? 255 : 60 + (weight ? weight[s] : 0) / 4;
        int ow = 255 - (255 - own0) * (10 + 45 * ind / 100) / 100;
        uint32_t x = (uint32_t)s + bar * (uint32_t)(ind / 25) * 64u;
        uint32_t h = gen_xor32(seed ^ (x * 0x9e3779b9u)) % (uint32_t)(1 + ind * 400);
        score[s] = ow * fit * 16 + (int32_t)h;
    }
    uint64_t out = 0;
    for (int i = 0; i < N; i++) {
        int best = -1, bi = -1;
        for (int s = 0; s < len; s++)
            if (!BIT(out | taken, s) && score[s] > best) {
                best = score[s];
                bi = s;
            }
        if (bi < 0)
            break;
        out |= (uint64_t)1 << bi;
    }
    if (kind >= K_PERC)                              /* next to or on the kick: softer */
        for (int s = 0; s < len; s++)
            if (BIT(out, s) && (BIT(c->D, s) || BIT(c->D, (s + 1) % len) || BIT(c->D, (s + len - 1) % len)))
                *soft |= (uint64_t)1 << s;
    return out;
}

static void set_lane(struct gen_lane_o *L, int len, uint64_t m)
{
    for (int s = 0; s < len; s++) {
        if (BIT(m, s)) {
            if (!L->hits[s]) {                       /* a moved hit: gate and chance as the engine gives that step, no repeats */
                L->hits[s] = 1;
                if (!L->prob[s])
                    L->prob[s] = 100;
                L->ratchet[s] = 0;
            }
            L->orn[s] = 0;                           /* a ghost hit must not sit on a hit */
        } else {
            L->hits[s] = 0;
        }
    }
}

static void silence_lane(struct gen_lane_o *L, int len)
{
    for (int s = 0; s < len; s++)
        L->hits[s] = L->orn[s] = 0;
}

static uint64_t lane_mask(const struct gen_lane_o *L, int len)
{
    uint64_t m = 0;
    for (int s = 0; s < len; s++)
        if (L->hits[s])
            m |= (uint64_t)1 << s;
    return m;
}

/* ---- time ---- */

static int64_t floor_div(int64_t a, int64_t b)           /* b > 0 */
{
    int64_t q = fw_ldiv(a, b);
    if (q * b > a)
        q--;
    return q;
}

static int64_t grid_t(int64_t k, int64_t unit, unsigned n, unsigned d)
{
    return floor_div(2 * k * unit * (int64_t)d + (int64_t)n, 2 * (int64_t)n);
}

/* the leader's step nearest to time t on its grid (unit, n:d), -1 when none lies within half of `half` ticks x 2 */
static int64_t nearest(int64_t t, int64_t unit, unsigned n, unsigned d, int64_t step)
{
    int64_t k = floor_div(2 * t * (int64_t)n + unit * (int64_t)d, 2 * unit * (int64_t)d), dist = grid_t(k, unit, n, d) - t;
    if (dist < 0)
        dist = -dist;
    return dist * 2 <= step ? k : -1;
}

/* ---- the leader ---- */

struct lead {
    const uint8_t *seq, *pat;
    int no, drum, len, patk, role;       /* role = the follower's */
    int64_t unit, base, pass;
    unsigned n, d;
    uint32_t bar;
    struct gen_knobs *g;
    int cell;
};

static void params_of(struct gen_params *p, const struct gen_knobs *g, int len, unsigned n)
{
    p->dum = (struct gen_lane_p){g->dum.density, g->dum.spread, g->dum.rotation, g->dum.perf, g->dum.seed};
    p->tak = (struct gen_lane_p){g->tak.density, g->tak.spread, g->tak.rotation, g->tak.perf, g->tak.seed};
    p->grid = g->grid;
    p->clap_macro = g->clap_macro;
    p->coupling = g->coupling;
    p->dyn = g->dyn;
    p->meter = (uint8_t)(n >= 2 && n <= 16 ? n : 8);
    p->grouping = g->grouping;
    p->length = (uint8_t)len;
}

/* sequence no (0 .. 15) playing, a drum sequence or one with live GEN data; its grid and bar */
static int find_leader(uint8_t *mem, seqmod_state_t *sm, int no, struct lead *L)
{
    unsigned row = (unsigned)no / 4u, col = (unsigned)no % 4u;
    const uint8_t *seq = 0;
    for (int i = 0; i < LANES && !seq; i++) {
        const uint8_t *q = (const uint8_t *)sm->last[i].seq;
        if (!q)
            continue;
        uint32_t code = *(const uint32_t *)(const void *)(q + SEQ_CODE);
        if (((code >> 16) & 0x1fu) == 1u && ((code >> 8) & 0xfu) == row && (code & 0xfu) == col)
            seq = q;
    }
    if (!seq || !seq[SEQ_ON])
        return 0;
    const uint8_t *pat = *(const uint8_t *const *)(const void *)(seq + SEQ_PLAYING);
    if (!pat)
        return 0;
    L->seq = seq;
    L->pat = pat;
    L->no = no;
    L->patk = (int)seqmod_slot_of(seq);
    L->drum = drum_is(sm, seq);
    L->len = *(const int32_t *)(const void *)(pat + PAT_STEPS);
    if (L->len < 1)
        return 0;
    if (L->len > GEN_MAX_STEPS)
        L->len = GEN_MAX_STEPS;
    seqmod_ratio_in(sm, seq, &L->n, &L->d);
    L->g = 0;
    if (!L->drum) {
        if (L->patk > 3)
            return 0;
        L->cell = L->patk * GEN_CELLS + (int)row * 5 + (int)col;
        L->g = gen_entry(mem, L->cell);
        if (!L->g || !(L->g->used & 1u) || !(L->g->used & GEN_LIVE))
            return 0;                                /* no live GEN data: nothing to follow */
    }
    seqmod_fw_step_ticks(&L->unit, (uint8_t *)seq);
    if (L->unit <= 0 || L->unit > 30720 * 4)
        return 0;
    L->base = *(const int64_t *)(const void *)(pat + PAT_BASE);
    L->pass = grid_t(L->len, L->unit, L->n, L->d);
    L->bar = L->base > 0 && L->pass > 0 ? (uint32_t)floor_div(L->base + L->pass / 2, L->pass) : 0u;
    return 1;
}

/* a drum leader on each step of the follower's bar: D = pad 1 (kick), T = pads 2 and 5 (snare, clap), O = pads 3, 4, 6, 7, 8 (hats, percussion) */
static void drum_masks(const struct lead *L, int len, int64_t unit, unsigned n, unsigned d, int64_t base,
                       uint64_t *D, uint64_t *T, uint64_t *O)
{
    const uint8_t *pat = L->pat;
    int64_t bs;
    seqmod_fw_step_ticks(&bs, (uint8_t *)L->seq);                 /* stock's step, as drum.c's grid */
    *D = *T = *O = 0;
    if (bs <= 0 || bs > 30720)
        return;
    uint32_t u = L->seq[SEQ_STEPMODE] ? 960u : (uint32_t)bs;
    uint32_t code = *(const uint32_t *)(const void *)(L->seq + SEQ_CODE);
    unsigned row = code >> 8 & 0xfu, col = code & 0xfu, slot = (unsigned)L->patk;
    const uint32_t *list = (const uint32_t *)(const void *)(pat + PAT_LIST);
    const uint16_t *h = (const uint16_t *)list[0];
    const struct { uint8_t type, cond; uint16_t chan; uint32_t start, length, id; uint16_t pitch, velocity, ratchet, silayer; }
        *pool = list[4] ? *(const void *const *)list[4] : 0;
    uint32_t count = list[1];
    if (!h || !pool || !count || row > 3 || col > 4 || slot > 3)
        return;
    const void *store = (const void *)(uintptr_t)(SEQ_STORES + row * 0x370u + col * 0xb0u + slot * 0x2cu);
    int steps = L->len, ln[DRUM_LANES];
    uint64_t lm[DRUM_LANES];
    for (unsigned i = 0; i < DRUM_LANES; i++) {
        ln[i] = drum_len(store, i);
        if (!ln[i])
            ln[i] = steps < 1 ? 16 : steps;
        lm[i] = 0;
    }
    for (uint32_t j = 0; j < count; j++) {
        const typeof(*pool) *e = &pool[h[j] & 0x3fffu];
        unsigned lane = (unsigned)e->chan - DRUM_CHAN;
        if (e->type != 1 || lane >= DRUM_LANES || e->cond)
            continue;
        uint32_t st = e->start / u;
        if (st < 64u)
            lm[lane] |= (uint64_t)1 << st;
    }
    for (int j = 0; j < len; j++) {
        int64_t t0 = grid_t(j, unit, n, d), step = grid_t(j + 1, unit, n, d) - t0, t = base + t0;
        int64_t k = nearest(t, bs, L->n, L->d, step);
        if (k < 0)
            continue;
        for (int lane = 0; lane < DRUM_LANES; lane++) {
            int64_t pass = floor_div(k, ln[lane]);
            if (BIT(lm[lane], (unsigned)(k - pass * ln[lane])))
                *(lane == 0 ? D : (lane == 1 || lane == 4) ? T : O) |= (uint64_t)1 << j;
        }
    }
}

/* ---- the slots ---- */

static struct follow_slot *slot_for(struct follow_block *f, int no, int patk)
{
    struct follow_slot *use = 0;
    for (int i = 0; i < FOLLOW_SLOTS && !use; i++)
        if (f->slot[i].seq1 == (uint8_t)(no + 1))
            use = &f->slot[i];
    if (!use)
        for (int i = 0; i < FOLLOW_SLOTS && !use; i++)
            if (!f->slot[i].seq1)
                use = &f->slot[i];
    for (int i = 0; i < FOLLOW_SLOTS && !use; i++) {       /* all taken: one whose leader nobody links to now */
        int linked = 0;
        for (int c = 0; c < GEN_ALL; c++)
            linked |= f->link[c] == f->slot[i].seq1;
        if (!linked)
            use = &f->slot[i];
    }
    if (!use)
        return 0;                                          /* a ninth leader: its followers play as today */
    if (use->seq1 != (uint8_t)(no + 1) || use->pat != (uint8_t)patk) {
        use->seq1 = (uint8_t)(no + 1);
        use->pat = (uint8_t)patk;
        for (int b = 0; b < 2; b++) {
            use->b[b].bar1 = 0;
            for (int l = 0; l < 3; l++)
                use->b[b].hit[l][0] = use->b[b].hit[l][1] = 0;
        }
    }
    return use;
}

static struct follow_bar *entry_of(struct follow_slot *sl, uint32_t bar, int create)
{
    for (int b = 0; b < 2; b++)
        if (sl->b[b].bar1 == bar + 1u)
            return &sl->b[b];
    if (!create)
        return 0;
    struct follow_bar *e = sl->b[0].bar1 <= sl->b[1].bar1 ? &sl->b[0] : &sl->b[1];    /* the older one */
    e->bar1 = bar + 1u;
    return e;
}

static void put_hits(struct follow_bar *e, const uint64_t *h)
{
    for (int l = 0; l < 3; l++) {
        e->hit[l][0] = (uint32_t)h[l];
        e->hit[l][1] = (uint32_t)(h[l] >> 32);
    }
}

static uint64_t get_hits(const struct follow_bar *e, int l)
{
    return (uint64_t)e->hit[l][0] | (uint64_t)e->hit[l][1] << 32;
}

void followplay_record(uint8_t *mem, const uint8_t *seq, uint32_t bar, int len, const uint64_t *hits)
{
    struct follow_block *f = follow_get(mem);
    if (!f)
        return;
    uint32_t code = *(const uint32_t *)(const void *)(seq + SEQ_CODE);
    unsigned no = (code >> 8 & 0xfu) * 4u + (code & 0xfu);
    if ((code & 0xfu) > 3u)
        return;
    unsigned patk = seqmod_slot_of(seq);
    for (int i = 0; i < FOLLOW_SLOTS; i++) {
        struct follow_slot *sl = &f->slot[i];
        if (sl->seq1 != (uint8_t)(no + 1))
            continue;
        if (sl->pat != (uint8_t)patk)
            sl = slot_for(f, (int)no, (int)patk);        /* another pattern plays: start again */
        if (!sl)
            return;
        sl->len = (uint8_t)len;
        put_hits(entry_of(sl, bar, 1), hits);
        return;
    }
}

/* ---- a leader's bar, worked out ---- */

static void bar_hits(uint8_t *mem, seqmod_state_t *sm, const uint8_t *seq, int cell, const struct gen_knobs *g, uint32_t bar, int len,
                     int64_t unit, unsigned n, unsigned d, int64_t base, struct gen_out *o, int follow, uint64_t *h)
{
    struct gen_params p;
    params_of(&p, g, len, n);
    gen_eval(&p, bar, o);
    const struct gen_pset *ps = gen_pset(mem, cell);
    if (follow) {
        uint64_t soft = 0;
        followplay_apply(mem, sm, seq, cell, g, ps && (ps->flags & GEN_PSET_ON), bar, len, unit, n, d, base, o, 0, &soft, 0);
    }
    for (int l = 0; l < 3; l++)
        h[l] = genlive_lane_hits(o, o->clap_prob, ps, l == 1 ? g->tak.seed : g->dum.seed, bar, l, len);
}

/* a GEN leader on each step of the follower's bar, from its stored hits: D = Dum, T = Tak or Clap, O = none. 0 = this bar of the
   leader is not stored yet (the first step after a start or a pattern change): the follower plays unlinked and its idle call
   works the leader's bar out, one gen_eval in a call of its own (an expensive one is up to 900 k instructions) */
static int gen_masks(struct follow_block *f, const struct lead *L, int len, int64_t unit, unsigned n, unsigned d, int64_t base,
                     uint64_t *D, uint64_t *T)
{
    struct follow_slot *sl = slot_for(f, L->no, L->patk);
    if (!sl)
        return 0;
    struct follow_bar *cur = entry_of(sl, L->bar, 0), *nxt = entry_of(sl, L->bar + 1u, 0);
    if (!cur)
        return 0;
    *D = *T = 0;
    for (int j = 0; j < len; j++) {
        int64_t t0 = grid_t(j, unit, n, d), step = grid_t(j + 1, unit, n, d) - t0, off = base + t0 - L->base;
        int64_t m = floor_div(off, L->pass), o2 = off - m * L->pass;
        int64_t k = nearest(o2, L->unit, L->n, L->d, step);
        if (k < 0)
            continue;
        if (k >= L->len) {
            k -= L->len;
            m++;
        }
        const struct follow_bar *e = m <= 0 || !nxt ? cur : nxt;
        if (BIT(get_hits(e, 0), k))
            *D |= (uint64_t)1 << j;
        if (BIT(get_hits(e, 1), k) || BIT(get_hits(e, 2), k))
            *T |= (uint64_t)1 << j;
    }
    return 1;
}

/* ---- the follower ---- */

/* does this cell follow a leader now? 1 = yes: kd[] = what each lane does (a rule, K_KEEP, K_OFF), L = the leader */
static int resolve(uint8_t *mem, seqmod_state_t *sm, struct follow_block *f, int cell, int pitched, int *kd, struct lead *L)
{
    if (cell < 0 || cell >= GEN_ALL)
        return 0;
    unsigned link = f->link[cell];
    int rc = cell % GEN_CELLS, row = rc / 5, col = rc % 5, pat = cell / GEN_CELLS;
    if (link < 1u || link > 16u || col > 3 || (int)link - 1 == row * 4 + col)
        return 0;
    int role = f->role[cell];
    if (role < FOLLOW_ROLE_MIN)
        role = fw_setting((const void *)(uintptr_t)(SEQ_STORES + (unsigned)row * 0x370u + (unsigned)col * 0xb0u + (unsigned)pat * 0x2cu), P_ROLE);
    L->role = role;
    switch (role) {
    case FOLLOW_ROLE_DRUMS: kd[0] = K_KICK; kd[1] = K_SNARE; kd[2] = K_CLAP; break;
    case R_KICK:  kd[0] = K_KICK; kd[1] = kd[2] = K_OFF; break;
    case R_SNARE: kd[0] = kd[2] = K_OFF; kd[1] = K_SNARE; break;
    case R_HIHAT: kd[0] = kd[2] = K_OFF; kd[1] = K_HAT; break;
    case R_GLITCH:                                     /* Perc's places; its ratchets are its own (genrep.c) */
    case R_PERC:  kd[0] = K_PERC_DUM; kd[1] = K_PERC; kd[2] = K_PERC_CLAP; break;
    case R_CLAP:  kd[0] = kd[1] = K_OFF; kd[2] = K_CLAP; break;
    default: return 0;
    }
    if (pitched && kd[1] != K_OFF)
        kd[1] = K_KEEP;                                /* the melody stays as it is */
    return find_leader(mem, sm, (int)link - 1, L);
}

static int step_of(seqmod_state_t *sm, const uint8_t *seq, int64_t *unit, unsigned *n, unsigned *d)
{
    seqmod_fw_step_ticks(unit, (uint8_t *)seq);
    seqmod_ratio_in(sm, seq, n, d);
    return *unit > 0 && *unit <= 30720;
}

int32_t followplay_step(seqmod_state_t *sm, const uint8_t *seq)
{
    int64_t unit;
    unsigned n, d;
    return step_of(sm, seq, &unit, &n, &d) ? (int32_t)grid_t(1, unit, n, d) : 0;
}

int followplay_linked(uint8_t *mem, const uint8_t *seq)
{
    struct follow_block *f = follow_get(mem);
    uint32_t code = *(const uint32_t *)(const void *)(seq + SEQ_CODE);
    unsigned row = code >> 8 & 0xfu, col = code & 0xfu, k = seqmod_slot_of(seq);
    if (!f || (code >> 16 & 0x1fu) != 1u || row > 3u || col > 3u || k > 3u)
        return -1;
    int cell = (int)(k * GEN_CELLS + row * 5u + col);
    return f->link[cell] ? cell : -1;
}

unsigned followplay_glitch(uint8_t *mem, seqmod_state_t *sm, const uint8_t *seq, int64_t t, int room, unsigned salt, int32_t *span)
{
    struct follow_block *f = follow_get(mem);
    int kd[3], cell = followplay_linked(mem, seq), steps;
    struct lead L;
    if (cell < 0 || t < 0 || !resolve(mem, sm, f, cell, 0, kd, &L) || L.role != R_GLITCH)
        return 0;
    int64_t unit;
    unsigned n, d;
    if (!step_of(sm, seq, &unit, &n, &d))
        return 0;
    uint64_t D = 0, T = 0, O = 0;                      /* the leader's hits on this step and the 4 after it */
    if (L.drum)
        drum_masks(&L, 5, unit, n, d, t, &D, &T, &O);
    else if (!gen_masks(f, &L, 5, unit, n, d, t, &D, &T))
        return 0;
    D |= T;
    if (BIT(D, 0))
        return 0;
    if (room > 4)
        room = 4;
    for (int j = 1; j < room; j++)
        if (BIT(D, j))
            room = j;
    unsigned ind = f->indep[cell] > FOLLOW_INDEP_MAX ? FOLLOW_INDEP_MAX : f->indep[cell];
    uint32_t bar = (uint32_t)floor_div(t, 3840), at = (uint32_t)t - bar * 3840u;      /* the loop is one 4/4 bar long */
    uint32_t h = gen_loop_draw(0x474c5443u ^ ((uint32_t)cell * 8u + salt + 1u) * 0x9e3779b9u ^ (at + 1u) * 0x27d4eb2fu, bar);
    unsigned r = gen_glitch(h, ind, room < 1 ? 1 : room, &steps);
    if (r)
        *span = (int32_t)grid_t(steps, unit, n, d);
    return r;
}

int followplay_apply(uint8_t *mem, seqmod_state_t *sm, const uint8_t *seq, int cell, const struct gen_knobs *g, int pitched,
                     uint32_t bar, int len, int64_t unit, unsigned n, unsigned d, int64_t base, struct gen_out *o,
                     uint8_t *clap_prob2, uint64_t *soft, struct gen_follow *how)
{
    (void)seq;
    struct follow_block *f = follow_get(mem);
    if (!f || len < 1 || len > GEN_MAX_STEPS)
        return 0;
    int kd[3];
    struct lead L;
    if (!resolve(mem, sm, f, cell, pitched, kd, &L))
        return 0;
    struct ctx c;
    c.len = len;
    c.nc = o->ncells;
    c.head = 0;
    int pos = 0;
    for (int s = 0; s < len; s++)
        c.ci[s] = (uint8_t)(c.nc > 0 ? c.nc - 1 : 0);
    for (int i = 0; i < c.nc; i++) {
        if (pos < len)
            c.head |= (uint64_t)1 << pos;
        for (int s = pos; s < pos + o->cells[i] && s < len; s++)
            c.ci[s] = (uint8_t)i;
        pos += o->cells[i];
    }
    c.D = c.T = c.O = 0;
    if (L.drum)
        drum_masks(&L, len, unit, n, d, base, &c.D, &c.T, &c.O);
    else if (!gen_masks(f, &L, len, unit, n, d, base, &c.D, &c.T))
        return 0;
    int ind = f->indep[cell] > FOLLOW_INDEP_MAX ? FOLLOW_INDEP_MAX : f->indep[cell];
    int perc = kd[2] == K_PERC_CLAP;
    if (perc && how) {
        how->role = L.role == R_GLITCH ? GEN_AS_GLITCH : GEN_AS_PERC;
        how->ind = (uint8_t)ind;
        how->keep_tak = pitched != 0;
        how->lead = c.D | c.T;
    }
    uint32_t vary = perc ? 0u : bar;                   /* Perc and Glitch are loops: the same steps in every bar (Roi, 2026-12-31) */
    uint64_t taken = 0;                                /* Perc: the steps the voices before this one play */
    for (int i = 0; i < 3; i++) {
        int lane = i < 2 ? 1 - i : 2;                  /* Tak, Dum, Clap */
        if (kd[lane] == K_KEEP) {
            if (perc)
                taken = lane_mask(&o->tak, len);
            continue;
        }
        if (lane == 2) {
            if (kd[2] == K_OFF) {
                for (int s = 0; s < len; s++)
                    o->clap[s] = 0;
                continue;
            }
            uint64_t own = 0;
            for (int s = 0; s < len; s++)
                if (o->clap[s])
                    own |= (uint64_t)1 << s;
            uint64_t m = choose(kd[2], &c, own, taken, 0, g->dum.seed ^ 0xc1a90000u, vary, ind, soft);
            for (int s = 0; s < len; s++) {
                if (BIT(m, s) && !o->clap[s]) {
                    o->clap[s] = 1;
                    o->clap_prob[s] = 100;
                    if (clap_prob2)
                        clap_prob2[s] = 100;
                } else if (!BIT(m, s)) {
                    o->clap[s] = 0;
                }
            }
            continue;
        }
        struct gen_lane_o *L2 = lane == 0 ? &o->dum : &o->tak;
        if (kd[lane] == K_OFF) {
            silence_lane(L2, len);
            continue;
        }
        uint64_t m = choose(kd[lane], &c, lane_mask(L2, len), taken, L2->weight, lane == 1 ? g->tak.seed : g->dum.seed, vary, ind, soft);
        if (perc)
            taken |= m;
        set_lane(L2, len, m);
    }
    if (perc)                                          /* a ghost hit of one voice is not to sit on a hit of another */
        for (int s = 0; s < len; s++)
            if (o->dum.hits[s] || o->clap[s] || o->tak.hits[s]) {
                o->dum.orn[s] = 0;
                if (kd[1] != K_KEEP)
                    o->tak.orn[s] = 0;
            }
    return 1;
}

/* a call with no step due. One gen_eval at most, never two:
 *  1. a follower whose GEN leader's bar is not stored yet works that bar out (the first bar after a start or a pattern change);
 *  2. in the second half of its bar a followed GEN works out its next bar, but only once the next bar of its own leader is stored
 *     (a chain 3 -> 2 -> 1 is worked out 1, 2, 3, so what 2 stores is what 2 plays). A loop would wait for ever: after 8 calls
 *     it goes on with the last bar stored. */
void followplay_idle(uint8_t *mem, seqmod_state_t *sm, const uint8_t *seq, int cell, const struct gen_knobs *g, int len,
                     int64_t unit, unsigned n, unsigned d, int64_t base, int64_t k, struct gen_out *o)
{
    struct follow_block *f = follow_get(mem);
    if (!f || cell < 0 || cell >= GEN_ALL || len < 1)
        return;
    int kd[3];
    struct lead L;
    int fol = resolve(mem, sm, f, cell, 0, kd, &L) && !L.drum;
    if (fol) {
        struct follow_slot *ls = slot_for(f, L.no, L.patk);
        if (ls && !entry_of(ls, L.bar, 0)) {
            uint64_t h[3];
            bar_hits(mem, sm, L.seq, L.cell, L.g, L.bar, L.len, L.unit, L.n, L.d, L.base, o, 1, h);
            put_hits(entry_of(ls, L.bar, 1), h);
            ls->len = (uint8_t)L.len;
            return;
        }
    }
    if (k < len / 2)
        return;
    int rc = cell % GEN_CELLS, row = rc / 5, col = rc % 5, patk = cell / GEN_CELLS;
    if (col > 3)
        return;
    struct follow_slot *sl = 0;
    for (int i = 0; i < FOLLOW_SLOTS; i++)
        if (f->slot[i].seq1 == (uint8_t)(row * 4 + col + 1) && f->slot[i].pat == (uint8_t)patk)
            sl = &f->slot[i];
    if (!sl)
        return;                                        /* nobody follows this sequence */
    int64_t pass = grid_t(len, unit, n, d);
    uint32_t bar = base > 0 && pass > 0 ? (uint32_t)floor_div(base + pass / 2, pass) : 0u;
    if (entry_of(sl, bar + 1u, 0))
        return;                                        /* done for this bar */
    if (fol) {
        struct follow_slot *ls = slot_for(f, L.no, L.patk);
        if (ls && !entry_of(ls, L.bar + 1u, 0) && sl->_r < 8) {
            sl->_r++;                                  /* my leader's next bar first */
            return;
        }
    }
    sl->_r = 0;
    uint64_t h[3];
    bar_hits(mem, sm, seq, cell, g, bar + 1u, len, unit, n, d, base + pass, o, 1, h);
    put_hits(entry_of(sl, bar + 1u, 1), h);
}
