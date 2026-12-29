/* GEN pitch engine, port of emulator v51 JS (integer math). See gen_pitch.h.
 * Randomness is hashed from seed, step and epoch = bar / per (Evolve). The chord ring and the Evolve genome are replayed
 * from bar 0 on every call, so there is no persistent state. */
#include "gen_pitch.h"
/* bank 2: no libc (memset / memcpy would link to the cave's); the loops below must stay loops */
#pragma GCC optimize("Os", "no-tree-loop-distribute-patterns")
static void fill8(void *d, int v, int n) { uint8_t *p = d; for (int i = 0; i < n; i++) p[i] = (uint8_t)v; }
static void copy8(void *d, const void *s, int n) { uint8_t *p = d; const uint8_t *q = s; for (int i = 0; i < n; i++) p[i] = q[i]; }

#define MINI(a,b) ((a)<(b)?(a):(b))
#define MAXI(a,b) ((a)>(b)?(a):(b))
#define ABSI(a)   ((a)<0?-(a):(a))
#define PN GEN_DEG_NONE

static uint32_t sh(uint32_t seed, uint32_t step) { return gen_xor32(seed ^ (step * 2654435761u)); }
static int fdiv(int a, int b) { int q = a / b; return (a % b != 0 && ((a < 0) != (b < 0))) ? q - 1 : q; }
static int fmod_(int a, int b) { return a - b * fdiv(a, b); }

/* ---- scale helpers (SC() of the emulator is precomputed in GEN_KEYS) ---- */
static int ladder(const int8_t *a8, const int16_t *a16, int alen, int n1, int per, int d)
{
    int o = 0;
    while (d >= alen) { d -= n1; o += per; }
    while (d < 0) { d += n1; o -= per; }
    return (a8 ? a8[d] : a16[d]) + o;
}
int gen_home_tonic(int scale, int root) { return root * 100 - (GEN_KEYS[scale].qt ? 50 : 0); }
static int tuned(int sc, int abs_t)
{
    const struct gen_scale *S = &GEN_KEYS[sc];
    if (!S->maqam) return 0;
    int kr = fdiv(abs_t + 50, 100), key = fmod_(kr, 12), qt = ABSI(abs_t - kr * 100) >= 25;
    return ((S->rootmask >> key) & 1) && S->qt == qt;
}
int gen_pitch_cents(int sc, int deg, int desc, int abs_t)
{
    const struct gen_scale *S = &GEN_KEYS[sc];
    if (tuned(sc, abs_t))
        return abs_t + (desc ? ladder(0, S->descC, S->dlen, S->n1, 1200, deg) : ladder(0, S->ascC, S->alen, S->n1, 1200, deg));
    return fdiv(abs_t + 50, 100) * 100 + 100 * (desc ? ladder(S->descK, 0, S->dlen, S->n1, 12, deg) : ladder(S->ascK, 0, S->alen, S->n1, 12, deg));
}

/* ---- Intiqal (Al-Shawwa 1946 rules after DiArMaqAr modulate.ts); targets = every maqam in the Keys table ---- */
static const char SHAWWA24[25] = "nqhqnqhnqhnqhqnqhnqhnqhq";
static char cls24(int a) { return SHAWWA24[fmod_(a - 14, 24)]; }
static int rnd50(int c) { return fdiv(c + 25, 50); }
struct tonic { int16_t T; int8_t deg, rule, desc; };
static int intiqal_tonics(const struct gen_pitch_params *P, struct tonic *tn)
{
    const struct gen_scale *S = &GEN_KEYS[P->scale];
    int nt = 0, steps[GEN_KMAXA];
    if (!S->maqam || S->n1 < 6) return 0;
    for (int i = 0; i < S->alen; i++) steps[i] = rnd50(S->ascC[i]);
    int base = gen_home_tonic(P->scale, P->root) / 50;
#define TON(D,T_,R,DS) do { tn[nt].deg = (D); tn[nt].T = (T_); tn[nt].rule = (R); tn[nt].desc = (DS); nt++; } while (0)
    if (cls24(base + steps[0]) != 'q') TON(1, 0, 1, 0);
    for (int i = 3; i <= 4; i++) if (cls24(base + steps[i]) != 'q') TON(i + 1, S->ascC[i], 4, 0);
    int third_ok = cls24(base + steps[2]) == 'n', nisf_ok = 0;
    if (third_ok) TON(3, S->ascC[2], 2, 0);
    else for (int p = steps[2]; p >= steps[0]; p--) if (cls24(base + p) == 'h') {
        if (p - steps[0] == 6 && p - steps[1] == 2) { nisf_ok = 1; TON(3, p * 50, 3, 0); }
        break;
    }
    if (!third_ok && !nisf_ok && cls24(base + steps[5]) == 'n' && (steps[5] == 16 || steps[5] == 17)) TON(6, S->ascC[5], 5, 0);
    if (cls24(base + steps[5]) == 'h') TON(6, S->ascC[5], 6, 0);
    {
        int d5 = S->descC[5], seen = 0;
        if (d5 != S->ascC[5] && cls24(base + rnd50(d5)) == 'h') {
            for (int i = 0; i < nt; i++) if (tn[i].rule == 6 && tn[i].T == d5) seen = 1;
            if (!seen) TON(6, d5, 6, 1);
        }
    }
#undef TON
    return nt;
}
int gen_intiqal_count(const struct gen_pitch_params *P)
{
    struct tonic tn[8]; int nt = intiqal_tonics(P, tn), n = 0;
    for (int i = 0; i < nt; i++) n += GEN_NMAQAM - (tn[i].T == 0 ? 1 : 0);   /* the home maqam on its own tonic is skipped */
    return n;
}
static int intiqal_pick(const struct gen_pitch_params *P, int idx, int *sc, int *T)
{
    struct tonic tn[8]; int nt = intiqal_tonics(P, tn), n = 0;
    for (int i = 0; i < nt; i++) for (int j = 0; j < GEN_NMAQAM; j++) {
        int s = GEN_MAQAM_SLOTS[j];
        if (tn[i].T == 0 && s == P->scale) continue;
        if (n++ == idx) { *sc = s; *T = tn[i].T; return 1; }
    }
    return 0;
}

/* the idx-th move whose bit is set */
static int fit_nth(const uint8_t *fit, int idx)
{
    for (int i = 0; ; i++)
        if ((fit[2 + (i >> 3)] >> (i & 7) & 1) && idx-- == 0)
            return i;
}

/* ---- note helpers ---- */
static int p_slot(uint32_t seed, int i, uint32_t bar, int per)
{
    uint32_t ep = per ? (bar + (uint32_t)i * 3) / (uint32_t)per : 0;
    return gen_xor32(seed ^ ((uint32_t)(i + 1) * 0x9E3779B9u) ^ ((ep + 1) * 0x85EBCA6Bu)) & 255;
}
static int p_reflect(int d, int lo, int hi)
{
    int span = hi - lo + 1, x = d - lo;
    if (x < 0) x = -x;
    if (x >= span) x = 2 * (span - 1) - x;
    return MAXI(0, MINI(span - 1, x)) + lo;
}
static int p_snap_chord(int d, int lo, int hi, int N, int th, int fi)
{
    for (int k = 0; k <= 3; k++) for (int q = 0; q < 2; q++) {
        int c = q ? d + k : d - k, m = fmod_(c, N);
        if (c >= lo && c <= hi && (m == 0 || m == th || m == fi)) return c;
    }
    return p_reflect(d, lo, hi);
}
static int p_snap_anchor(int d, int lo, int hi, int N, int fi)
{
    for (int k = 0; k <= N; k++) for (int q = 0; q < 2; q++) {
        int c = q ? d + k : d - k, m = fmod_(c, N);
        if (c >= lo && c <= hi && (m == 0 || m == fi)) return c;
    }
    return 0;
}
struct cset { int n; int v[5]; };    /* chord degrees in insertion order, no duplicates */
static void cs_add(struct cset *c, int d) { for (int i = 0; i < c->n; i++) if (c->v[i] == d) return; c->v[c->n++] = d; }
static int cs_has(const struct cset *c, int d) { for (int i = 0; i < c->n; i++) if (c->v[i] == d) return 1; return 0; }
static int p_snap_set(int d, int lo, int hi, int N, const struct cset *set)
{
    for (int k = 0; k <= N; k++) for (int q = 0; q < 2; q++) {
        int c = q ? d + k : d - k;
        if (c >= lo && c <= hi && cs_has(set, fmod_(c, N))) return c;
    }
    return p_reflect(d, lo, hi);
}
static int prog_root(uint32_t seed, int N, int idx)
{
    static const uint8_t pool[10] = {0, 3, 3, 4, 4, 5, 5, 1, 2, 6};
    if (idx <= 0) return 0;
    return pool[sh(seed ^ 0xC40Du, (uint32_t)idx) % 10] % N;
}
static int pick_root(uint32_t seed, int N, int idx, const int *dim, int ndim, int gdim)
{
    int r = prog_root(seed, N, idx);
    if (idx > 0 && ndim && (int)(sh(seed ^ 0xD111u, (uint32_t)idx) % 1000) < gdim) r = dim[sh(seed ^ 0xD112u, (uint32_t)idx) % (uint32_t)ndim];
    return r;
}
static int p_pull(int d, int g, int w, int lo, int hi)
{
    if (!g) return d;
    int tgt = g > 0 ? hi : lo;
    return d + (tgt - d) * ABSI(g) * w / 255000;     /* C division truncates toward zero, like Math.trunc */
}

/* ---- Evolve genome ---- */
struct genome { int8_t tak[GEN_MAX_STEPS], dum[GEN_MAX_STEPS]; };
struct evo_ctx { uint32_t seed; int len, lo, hi, N, TH, FI, stab, evolve; };
static void mutate(const struct evo_ctx *E, const struct genome *g0, uint32_t salt, uint32_t gen, int k, struct genome *out)
{
    int prev = PN;
    copy8(out, g0, sizeof *out);
    for (int s = 0; s < E->len; s++) {
        if (out->tak[s] != PN) {
            uint32_t h = sh(E->seed ^ salt ^ ((uint32_t)(k + 1) * 0x9E37u), s + 64 * gen);
            if ((int)(h % 1000) < (E->evolve >> 1)) {
                int inst = 1000 - E->stab;
                int st = ((h >> 10) % 10) < 7 ? 1 : (((h >> 10) % 10) < 9 ? 2 : 3);
                if (inst > 600 && ((h >> 22) & 1)) st += 1;
                if ((h >> 20) & 1) st = -st;
                int ref = prev != PN ? prev : out->tak[s];
                int nd = ((h >> 24) & 3) == 0 ? ref + st : out->tak[s] + st;
                out->tak[s] = (E->stab > 600 && (int)((h >> 26) % 1000) < E->stab) ? p_snap_chord(nd, E->lo, E->hi, E->N, E->TH, E->FI)
                                                                                   : p_reflect(nd, E->lo, E->hi);
            }
            prev = out->tak[s];
        }
        if (out->dum[s] != PN) {
            uint32_t h = sh(E->seed ^ salt ^ 0xD0u ^ ((uint32_t)(k + 1) * 0x9E37u), s + 64 * gen);
            if ((int)(h % 1000) < (E->evolve >> 2))
                out->dum[s] = p_snap_anchor(out->dum[s] + (((h >> 12) & 1) ? 1 : -1) * (1 + (int)((h >> 16) % 3)), E->lo, E->hi, E->N, E->FI);
        }
    }
}
static int fit(const struct evo_ctx *E, const struct genome *gn, const struct genome *ref)
{
    int f = 0, p = PN;
    for (int s = 0; s < E->len; s++) if (gn->tak[s] != PN) {
        if (p != PN) { int j = ABSI(gn->tak[s] - p); f -= j > 2 ? 6 * j : 2 * j; }
        int m = fmod_(gn->tak[s], E->N); if (m == 0 || m == E->TH || m == E->FI) f += 2;
        if (ref->tak[s] != PN) f -= ABSI(gn->tak[s] - ref->tak[s]);
        p = gn->tak[s];
    }
    return f;
}

/* ---- evalPitch ---- */
static void eval_pitch(const struct gen_pitch_params *P, int dyn, const struct gen_out *o, const uint8_t *heads,
                       int len, uint32_t bar, struct gen_pitch_out *po, struct gen_evo_state *es)
{
    const uint32_t seed = P->seed;
    const struct gen_scale *SCI = &GEN_KEYS[P->scale];
    const int N = SCI->n1, FI = SCI->fi, TH = SCI->th;
    const int span = 1 + (P->range * 2 * N / 1000);
    const int lo = -(span >> 1), hi = lo + span - 1;
    const int rm = P->rangemode;
    const int dumLo = lo, dumHi = rm == 1 ? 0 : hi, takLo = rm == 1 ? 0 : lo, takHi = hi;
    const int maxW = rm == 2 ? MAXI(1, 1 + (P->range * 6 / 1000)) : 3;
    const int g = P->grav, dir = P->gravdir, gmag = ABSI(g), denom = 2000 * (len - 1 ? len - 1 : 1);
    int per = 0;
    if (P->motif == 2 && dyn > 0) per = MAXI(1, 8 - dyn * 7 / 100);
    const uint32_t evoEp = per ? bar / (uint32_t)per : 0;
    int motif[8];
    for (int i = 0; i < 8; i++) motif[i] = i == 0 ? 0 : p_reflect(lo + ((i - 1) * (span - 1) / 6) + ((p_slot(seed, i, bar, per) % 5) - 2), lo, hi);
    int8_t *tak = po->tak, *dum = po->dum;
    uint8_t takIsChord[GEN_MAX_STEPS];
    fill8(tak, PN, len); fill8(dum, PN, len); fill8(takIsChord, 0, len);
#define CONTOUR(d, s) p_reflect((d) + dir * gmag * span * (2 * (s) - (len - 1)) / denom, lo, hi)

    /* ---- Western chord layer ---- */
    const int westCh = P->chord_on && !SCI->maqam && N >= 5;
    const int bluesCh = westCh && SCI->blues;
    const int NSEG = westCh ? MAXI(1, MINI(4, len >> 2)) : 1;
    const int ext7 = P->evolve > 300, ext9 = P->evolve > 650;
    int dimDegs[12], ndim = 0;
    if (westCh) for (int r = 0; r < N; r++) {
        int f5 = SCI->ascK[(r + 4) % N] + 12 * ((r + 4) / N) - SCI->ascK[r];
        if (f5 == 6) dimDegs[ndim++] = r;
    }
    const int gDim = gmag;
    int ring[8];
    if (westCh) {          /* replay the Turing-machine ring from bar 0 */
        const int changeP = 100 - MAXI(0, MINI(100, (int)P->lock));
        for (int i = 0; i < 8; i++) ring[i] = i == 0 ? 0 : pick_root(seed, N, i, dimDegs, ndim, gDim);
        for (uint32_t b = 0; b <= bar; b++)
            for (int q = 0; q < NSEG; q++) {
                uint32_t pos = b * (uint32_t)NSEG + (uint32_t)q;
                if (pos > 0 && (int)(sh(seed ^ 0x7017u, pos) % 100) < changeP) ring[pos % 8] = pick_root(seed ^ 0xB1u, N, (int)pos, dimDegs, ndim, gDim);
            }
    }
    int segRoot[GEN_MAX_SEG]; struct cset segSet[GEN_MAX_SEG]; int segDim[GEN_MAX_SEG];
    for (int q = 0; q < NSEG; q++) {
        uint32_t pos = bar * (uint32_t)NSEG + (uint32_t)q;
        int r = westCh ? ring[pos % 8] : 0;
        segSet[q].n = 0; cs_add(&segSet[q], r); cs_add(&segSet[q], (r + 2) % N); cs_add(&segSet[q], (r + 4) % N);
        if (ext7) cs_add(&segSet[q], (r + 6) % N);
        if (ext9) cs_add(&segSet[q], (r + 8) % N);
        segRoot[q] = r; segDim[q] = 0; for (int i = 0; i < ndim; i++) if (dimDegs[i] == r) segDim[q] = 1;
    }
#define SEGOF(s) (westCh ? MINI(NSEG - 1, (int)((s) * NSEG / len)) : 0)

    int prevT = motif[0], prevD = 0, n = 0;
    for (int s = 0; s < len; s++) {
        const int strong = heads[s];
        const int inst = 1000 - P->stab, stabCv = P->stab * P->stab / 1000, chordT = 1000 - (inst * inst / 1000);
        const int mp = MINI(1000, stabCv * 6 / 10 + (strong ? 150 : 0));
        if (o->dum.hits[s]) {
            uint32_t h = sh(seed ^ 0xD00Du, s + 64 * evoEp);
            int d, root = segRoot[SEGOF(s)];
            if (strong || (int)(h % 1000) < mp) d = westCh ? root : 0;
            else d = (int)((h >> 10) % 1000) < P->stab ? prevD : (westCh ? root : (prevD == 0 ? FI : 0));
            prevD = d;
            int dd = dir ? CONTOUR(d, s) : p_pull(d, g, o->dum.weight[s], dumLo, dumHi);
            if (westCh) { struct cset one; one.n = 0; cs_add(&one, root); dum[s] = p_snap_set(dd, dumLo, dumHi, N, &one); }
            else dum[s] = p_snap_anchor(dd, dumLo, dumHi, N, FI);
        }
        if (o->tak.hits[s]) {
            uint32_t h = sh(seed ^ 0x7A4Bu, s + 64 * evoEp);
            int d, seg = SEGOF(s), croot = segRoot[seg];
            const struct cset *cset = &segSet[seg];
            if ((int)(h % 1000) < mp) {
                takIsChord[s] = 1;
                d = westCh ? (strong ? croot : cset->v[(h >> 18) % (uint32_t)cset->n])
                           : (P->motif == 1 ? (strong ? 0 : ((n & 1) ? FI : 0)) : motif[n & 7]);
                d = p_reflect(d, takLo, takHi);
            } else if ((int)((h >> 10) % 1000) < chordT) {
                takIsChord[s] = 1;
                int nb = prevT + (int)((h >> 15) % 3) - 1;
                d = westCh ? p_snap_set(nb, takLo, takHi, N, cset) : p_snap_chord(nb, takLo, takHi, N, TH, FI);
            } else {
                int step = (int)((h >> 20) % (2 * maxW + 1)) - maxW; if (step == 0) step = 1;
                if (inst > 600 && ((h >> 5) & 3) == 0) step *= 2;
                if (inst > 850 && ((h >> 7) & 3) == 0) step *= 2;
                d = p_reflect(prevT + step, lo, hi);
            }
            prevT = d; n++;
            tak[s] = p_reflect(dir ? CONTOUR(d, s) : p_pull(d, g, o->tak.weight[s], takLo, takHi), takLo, takHi);
        }
    }
    /* ---- Evolve ---- */
    if (P->evolve > 0 && bar > 0) {
        struct evo_ctx E = {seed, len, lo, hi, N, TH, FI, P->stab, P->evolve};
        const int stepped = es && P->evomode != 2;
        uint32_t gens = (stepped || P->evomode == 2) ? 1 : MINI(bar, 512);
        struct genome cur, cand, best;
        fill8(&cur, PN, sizeof cur);
        for (int s = 0; s < len; s++) { cur.tak[s] = tak[s]; cur.dum[s] = dum[s]; }
        uint32_t key = 0;
        if (stepped) {   /* start from last bar's evolved notes where this bar has a note */
            key = sh(seed ^ ((uint32_t)P->scale << 8) ^ ((uint32_t)P->root << 16) ^ ((uint32_t)P->evomode << 24), (uint32_t)len);
            int same = es->valid && es->key == key;
            if (same && bar == es->bar) {   /* this bar again (several calls per bar): same notes, no new generation */
                for (int s = 0; s < len; s++) {
                    if (tak[s] != PN && es->tak[s] != PN) tak[s] = es->tak[s];
                    if (dum[s] != PN && es->dum[s] != PN) dum[s] = es->dum[s];
                }
                gens = 0;
            } else if (same && bar == es->bar + 1) {
                for (int s = 0; s < len; s++) {
                    if (cur.tak[s] != PN && es->tak[s] != PN) cur.tak[s] = p_reflect(es->tak[s], lo, hi);
                    if (cur.dum[s] != PN && es->dum[s] != PN) cur.dum[s] = p_reflect(es->dum[s], lo, hi);
                }
            } else es->valid = 0;   /* play start, jump or new seed/scale: fresh melody */
        }
        for (uint32_t gen = 1; gen <= gens; gen++) {
            uint32_t gg = (P->evomode == 2 || stepped) ? bar : gen;
            if (P->evomode == 1) {
                int bf = -1000000000, have = 0;
                for (int k = 0; k < 6; k++) {
                    mutate(&E, &cur, 0xE701u, gg, k, &cand);
                    int f = fit(&E, &cand, &cur) + (int)(sh(seed ^ 0xE702u, gg * 6 + k) % 3);
                    if (f > bf) { bf = f; copy8(&best, &cand, sizeof best); have = 1; }
                }
                if (have) copy8(&cur, &best, sizeof cur);
            } else { mutate(&E, &cur, 0xE700u, gg, 0, &cand); copy8(&cur, &cand, sizeof cur); }
        }
        if (gens) {
            if (stepped) {   /* keep the genome; steps without a note this bar keep their old value for later */
                if (!es->valid) { fill8(es->tak, PN, GEN_MAX_STEPS); fill8(es->dum, PN, GEN_MAX_STEPS); }
                for (int s = 0; s < len; s++) { if (cur.tak[s] != PN) es->tak[s] = cur.tak[s]; if (cur.dum[s] != PN) es->dum[s] = cur.dum[s]; }
                es->bar = bar; es->key = key; es->valid = 1;
            }
            for (int s = 0; s < len; s++) { if (tak[s] != PN) tak[s] = cur.tak[s]; if (dum[s] != PN) dum[s] = cur.dum[s]; }
        }
    }
    /* ---- Range modes 3 and 4: the melody really climbs (Roi 2026-12-28) ----
       The walk above starts at the tonic every bar and goes a step at a time: Range only gives it room it never reaches. Here Tak is
       lifted as a whole, after Evolve and before the phrases, so their ends and answers belong to it and come home. Range = how far. */
    if (rm >= 3) {
        const uint32_t cyc = bar >> 2;                               /* an arch lasts 4 bars, each with a top and a height of its own */
        const int reach = P->range * ((3 * N + 1) >> 1) / 1000;       /* at most an octave and a half */
        const int height = 700 + (int)(sh(seed ^ 0x5E71u, cyc) % 301), peak = 450 + (int)(sh(seed ^ 0x5E72u, cyc) % 301);
        for (int s = 0; s < len; s++) if (tak[s] != PN) {
            int off, d;
            if (rm == 3) {
                int x = (int)((bar & 3u) * 250u + (uint32_t)(s * 250 / len));
                off = (x < peak ? x * 1000 / peak : (1000 - x) * 1000 / (1000 - peak)) * reach / 1000 * height / 1000;
            } else {
                off = (int)(sh(seed ^ 0x5E73u, bar * 2u + (uint32_t)(s * 2 / len)) % 1000) < P->range * 6 / 10 ? N : 0;   /* half a bar, an octave up */
            }
            d = tak[s] + off;
            if (rm == 3 && off && (int)(sh(seed ^ 0x5E74u, (uint32_t)s + 64 * bar) % 1000) < P->stab) d = p_snap_chord(d, -N, 2 * N, N, TH, FI);
            tak[s] = (int8_t)d;
        }
    }

    /* ---- phrases ---- */
    uint8_t ts[GEN_MAX_STEPS], pa[GEN_MAX_STEPS + 1], pn[GEN_MAX_STEPS + 1];
    int nts = 0, nph = 0;
    po->nphr = 0;
    if (P->phrase > 0) {
        for (int s = 0; s < len; s++) if (tak[s] != PN) ts[nts++] = s;
        int ti = 0, last_clap = -1;
        for (int s = 0; s < len; s++) if (o->clap[s]) last_clap = s;
        for (int e = 0; e < len; e++) {
            int is_end = o->clap[e] || (e == len - 1 && last_clap < len - 1);
            if (!is_end) continue;
            int a = ti;
            while (ti < nts && ts[ti] <= e) ti++;
            if (ti > a) { pa[nph] = a; pn[nph] = ti - a; nph++; }
        }
        if (P->phrase == 2 && nph == 1 && pn[0] >= 2) { int L = pn[0], h = L >> 1; pa[1] = pa[0] + h; pn[1] = L - h; pn[0] = h; nph = 2; }
        if (P->phrase == 2) {
            for (int k = 0; k + 1 < nph; k += 2) {
                uint32_t h = sh(seed ^ 0xEC40u, k + 64 * evoEp);
                int shift = (int)((h >> 8) % 1000) < ((1000 - P->stab) >> 1) ? (((h >> 20) & 1) ? 1 : -1) : 0;
                int inJin = 1;
                for (int j = 0; j < pn[k]; j++) { int v = tak[ts[pa[k] + j]]; if (v < 0 || v > 3) inJin = 0; }
                int eLo = lo, eHi = hi;
                if (inJin) { eLo = MAXI(lo, 0); eHi = MINI(hi, 3); }
                for (int j = 0; j < pn[k + 1]; j++) {
                    int st = ts[pa[k + 1] + j];
                    int v = p_reflect(tak[ts[pa[k] + j % pn[k]]] + shift, eLo, eHi);
                    if (westCh) v = p_snap_set(v, eLo, eHi, N, &segSet[SEGOF(st)]);
                    tak[st] = v;
                }
            }
        }
        for (int k = 0; k < nph; k++) {
            int last = ts[pa[k] + pn[k] - 1], anc = 0;
            if (k != nph - 1) {
                if (westCh) { tak[last] = p_reflect(segRoot[SEGOF(last)], lo, hi); po->ends[k] = last; continue; }
                int hA = (int)(sh(seed ^ 0xA9C0u, k + 64 * evoEp) % 1000);
                if (dir > 0) anc = FI <= hi ? FI : 0;
                else if (dir < 0) anc = FI - N >= lo ? FI - N : 0;
                else if (g > 0 && hA < g) anc = FI <= hi ? FI : 0;
                else if (g < 0 && hA < -g) anc = FI - N >= lo ? FI - N : 0;
            }
            tak[last] = anc;
            po->ends[k] = last;
        }
        po->nphr = nph;
    }
    /* ---- intiqal ---- */
    for (int s = 0; s < len; s++) { po->tm_sc[s] = po->cm_sc[s] = -1; po->tm_t[s] = po->cm_t[s] = 0; }
    po->nmod = 0;
    if (P->intiqal > 0 && P->phrase > 0 && P->follow == 0 && SCI->maqam && nph >= 2) {
        int nt = P->fit ? P->fit[0] | P->fit[1] << 8 : gen_intiqal_count(P);   /* fit: only moves whose notes the home tuning has (Roi 2026-12-23) */
        if (nt) for (int k = 1; k < nph; k++) {
            uint32_t h = sh(seed ^ 0x1A7Cu, k + 64 * evoEp);
            if ((int)(h % 1000) >= P->intiqal) continue;
            int sc, T;
            int idx = (int)((h >> 10) % (uint32_t)nt);
            if (!intiqal_pick(P, P->fit ? fit_nth(P->fit, idx) : idx, &sc, &T)) continue;
            if (T > 600) T -= 1200;
            for (int j = 0; j < pn[k]; j++) { int st = ts[pa[k] + j]; po->tm_sc[st] = sc; po->tm_t[st] = T; }
            po->nmod++;
        }
        if (nph) { int st = ts[pa[nph - 1] + pn[nph - 1] - 1]; po->tm_sc[st] = -1; po->tm_t[st] = 0; }
    }
    /* ---- clap voice: Tak note one hit behind; final clap = root ---- */
    int8_t *clp = po->clap;
    fill8(clp, PN, len);
    nts = 0; for (int s = 0; s < len; s++) if (tak[s] != PN) ts[nts++] = s;
    int last_clap = -1; for (int s = 0; s < len; s++) if (o->clap[s]) last_clap = s;
    for (int s = 0; s < len; s++) {
        if (!o->clap[s]) continue;
        int idx = 0; while (idx < nts && ts[idx] <= s) idx++;
        if (s == last_clap || idx == 0) { clp[s] = 0; continue; }
        int src = ts[idx >= 2 ? idx - 2 : idx - 1];
        clp[s] = tak[src]; po->cm_sc[s] = po->tm_sc[src]; po->cm_t[s] = po->tm_t[src];
    }
    fill8(po->tfl, 0, len); fill8(po->cfl, 0, len);
    { int pd = PN; for (int s = 0; s < len; s++) if (tak[s] != PN) { if (pd != PN && tak[s] < pd) po->tfl[s] |= GEN_TF_DESC; pd = tak[s]; } }
    for (int s = 0; s < len; s++) if (clp[s] != PN) {
        int b = -1; for (int q = s; q >= 0; q--) if (tak[q] != PN) { b = q; break; }
        if (b >= 0 && (po->tfl[b] & GEN_TF_DESC)) po->cfl[s] = GEN_CF_DESC;
    }
    po->has_cents = bluesCh;
#if GEN_PITCH_CENTS
    /* ---- blues: chromatic dominant-7th chord tones ---- */
    for (int s = 0; s < len; s++) po->takc[s] = po->dumc[s] = po->clapc[s] = GEN_CENTS_NONE;
    if (bluesCh) {
        static const int dom[4] = {0, 400, 700, 1000};
#define DEGC(d) (SCI->ascC[fmod_((d), N)] + 1200 * fdiv((d), N))
        for (int s = 0; s < len; s++) {
            int seg = SEGOF(s);
            for (int v = 0; v < 2; v++) {   /* v0 = Tak, v1 = Clap: nearest dominant-7th tone of the chord */
                int d = v ? clp[s] : tak[s];
                if (d == PN || (v == 0 && !takIsChord[s])) continue;
                int base = DEGC(d), rc = DEGC(segRoot[seg]), best = base, bd = 1000000000;
                for (int oc = -4; oc <= 4; oc++) for (int k = 0; k < 4; k++) {
                    int c = rc + dom[k] + 1200 * oc, dd = ABSI(c - base);
                    if (dd < bd) { bd = dd; best = c; }
                }
                (v ? po->clapc : po->takc)[s] = best;
            }
            if (tak[s] != PN && !takIsChord[s]) po->takc[s] = DEGC(tak[s]);
            if (dum[s] != PN) po->dumc[s] = DEGC(segRoot[seg]);
        }
#undef DEGC
    }
#endif
    po->nseg = westCh ? NSEG : 0; po->chord_n = westCh ? segSet[0].n : 0;
    for (int q = 0; q < GEN_MAX_SEG; q++) { po->prog[q] = q < NSEG ? segRoot[q] : 0; po->prog_dim[q] = q < NSEG ? segDim[q] : 0; }
    po->span = span; po->per = per; po->lo = lo; po->hi = hi;
#undef CONTOUR
#undef SEGOF
}

/* ---- Wire: pitch feeds back into the rhythm (0 = independent) ---- */
static int role(int d, int NN, int FIF, int THI)
{
    int m = fmod_(d, NN);
    return (m == 0 || m == FIF) ? 0 : (m == THI ? 1 : 2);
}
static void shape(uint8_t *hits, const int8_t *degs, uint8_t *gate, int len, int w, int NN, int FIF, int THI)
{
    static const int16_t VB[3] = {250, 50, -300}, GB[3] = {50, 0, -40};
    for (int s = 0; s < len; s++) if (hits[s] && degs[s] != PN) {
        int r = role(degs[s], NN, FIF, THI);
        hits[s] = MAXI(1, MINI(127, hits[s] * (1000 + w * VB[r] / 1000) / 1000));
        gate[s] = 100 + w * GB[r] / 1000;
    }
}
static void apply_wire(const struct gen_pitch_params *P, struct gen_out *o, struct gen_pitch_out *po,
                       const uint8_t *head, int len, uint32_t bar)
{
    const int w = P->wire;
    fill8(po->dgate, 100, len); fill8(po->tgate, 100, len); fill8(po->cgate, 100, len);
    po->wired[0] = po->wired[1] = po->wired[2] = 0;
    if (!w) return;
    const struct gen_scale *S = &GEN_KEYS[P->scale];
    const int NN = S->n1, FIF = S->fi, THI = S->th;
    uint8_t protect[GEN_MAX_STEPS]; fill8(protect, 0, len);
    for (int k = 0; k < po->nphr; k++) protect[po->ends[k]] = 1;
    uint32_t evo = po->per ? bar / po->per : 0;
    int prev = PN, prev2 = PN, leap = 0;
    for (int s = 0; s < len; s++) {
        if (!o->tak.hits[s] || po->tak[s] == PN) continue;
        uint32_t h = sh(P->seed ^ 0x51DEu, s + 64 * evo);
        int d = po->tak[s];
        if (leap && !protect[s] && (int)(h % 1000) < w * 600 / 1000) {
            o->tak.hits[s] = 0; po->tak[s] = PN; po->wired[0]++; leap = 0; prev2 = prev; continue;
        }
        leap = prev != PN && ABSI(d - prev) >= 3;
        if (prev != PN && prev2 != PN && ABSI(d - prev) == 1 && ABSI(prev - prev2) == 1 && (int)((h >> 10) % 1000) < w * 500 / 1000) {
            if (!o->tak.ratchet[s]) { o->tak.ratchet[s] = 1; po->wired[1]++; }
        }
        prev2 = prev; prev = d;
    }
    for (int s = 0; s < len; s++) {
        if (!o->tak.hits[s] || po->tak[s] != 0 || head[s]) continue;
        int hd = -1; for (int k = 1; k <= 2; k++) if (head[(s + k) % len]) { hd = (s + k) % len; break; }
        if (hd < 0 || o->dum.hits[hd]) continue;
        uint32_t h = sh(P->seed ^ 0x9011u, s + 64 * evo);
        if ((int)(h % 1000) < w * 700 / 1000) { o->dum.hits[hd] = 90; o->dum.prob[hd] = 100; po->dum[hd] = 0; po->wired[2]++; }
    }
    shape(o->dum.hits, po->dum, po->dgate, len, w, NN, FIF, THI);
    shape(o->tak.hits, po->tak, po->tgate, len, w, NN, FIF, THI);
    shape(o->clap, po->clap, po->cgate, len, w, NN, FIF, THI);
}

/* ---- Ornament: dynamics, register, slides, trills, graces (0 = plain) ---- */
static void apply_ornament(const struct gen_pitch_params *P, struct gen_out *o, struct gen_pitch_out *po,
                           const uint8_t *head, int len, uint32_t bar)
{
    const int O = P->orn;
    fill8(po->dfl, 0, len);
    for (int s = 0; s < len; s++) po->tfl[s] &= GEN_TF_DESC;
    fill8(po->gdeg, GEN_GRACE_NONE, len);
    fill8(po->orncnt, 0, sizeof po->orncnt);
    if (!O) return;
    uint32_t evo = po->per ? bar / po->per : 0;
#define H(s, salt) sh(P->seed ^ (salt), (s) + 64 * evo)
    uint8_t ts[GEN_MAX_STEPS], is_end[GEN_MAX_STEPS], start[GEN_MAX_STEPS]; int nts = 0;
    for (int s = 0; s < len; s++) if (o->tak.hits[s] && po->tak[s] != PN) ts[nts++] = s;
    fill8(is_end, 0, len); fill8(start, 0, len);
    for (int k = 0; k < po->nphr; k++) is_end[po->ends[k]] = 1;
    { int nx = 1; for (int k = 0; k < nts; k++) { int s = ts[k]; if (nx) { start[s] = 1; nx = 0; } if (is_end[s]) nx = 1; } }
    for (int k = 0; k < nts; k++) {
        int s = ts[k]; uint32_t h = H(s, 0x0E4Au), h2 = H(s, 0x0E4Bu);
        int gap = k + 1 < nts ? ts[k + 1] - s : len - s;
        if (o->dum.hits[s] && po->dum[s] != PN && (int)(h % 1000) < O * 400 / 1000) { po->tak[s] = po->dum[s] + GEN_KEYS[P->scale].n1; po->orncnt[4]++; }
        if (start[s] && (int)((h >> 8) % 1000) < O * 450 / 1000) { po->tfl[s] |= GEN_TF_OCT; po->orncnt[2]++; }
        else if (o->tak.hits[s] >= 105 && !head[s] && (int)((h >> 8) % 1000) < O * 500 / 1000) { po->tfl[s] |= GEN_TF_OCT; po->orncnt[2]++; }
        if (o->tak.ratchet[s] && (int)((h2 >> 4) % 1000) < O * 800 / 1000) { po->tfl[s] |= GEN_TF_TRILL; po->orncnt[1]++; }
        else if (gap >= 3 && (int)((h2 >> 4) % 1000) < O * 600 / 1000) { po->tfl[s] |= GEN_TF_TRILL; po->orncnt[1]++; }
        else if ((int)((h2 >> 14) % 1000) < O * 450 / 1000) { po->tfl[s] |= GEN_TF_SLIDE; po->orncnt[0]++; }
        int d = ((int)((h >> 16) % 401) - 200) * O / 1000;
        o->tak.hits[s] = MAXI(1, MINI(127, o->tak.hits[s] * (1000 + d) / 1000));
        if (is_end[s]) o->tak.hits[s] = MINI(127, o->tak.hits[s] * (1000 + O * 150 / 1000) / 1000);
    }
    for (int s = 0; s < len; s++) if (o->dum.hits[s] && po->dum[s] != PN) {
        uint32_t h = H(s, 0xD0E4u);
        if (o->dum.hits[s] >= 90 && (int)(h % 1000) < O * 400 / 1000) { po->dfl[s] = GEN_DF_SLIDE; po->orncnt[0]++; }
        int d = ((int)((h >> 12) % 301) - 150) * O / 1000;
        o->dum.hits[s] = MAXI(1, MINI(127, o->dum.hits[s] * (1000 + d) / 1000));
    }
    for (int s = 0; s < len; s++) if (o->tak.orn[s]) {
        int nx = -1; for (int k = 0; k < nts; k++) if (ts[k] > s) { nx = ts[k]; break; }
        if (nx >= 0 && (int)(H(s, 0x6AC3u) % 1000) < O * 900 / 1000) { po->gdeg[s] = po->tak[nx] - 1; po->orncnt[3]++; }
    }
#undef H
}

/* ---- Call & Answer clap: yields on occupied steps (coupling 6 only, else 100) ---- */
static void clap_answer_prob(const struct gen_out *o, uint8_t *pr, int len, int on)
{
    fill8(pr, 100, len);
    if (!on) return;
    int n = 0, last = -1;
    for (int s = 0; s < len; s++) if (o->clap[s]) { n++; last = s; }
    int load = n * 100 / len, occ = MAXI(20, 80 - 2 * load);
    for (int s = 0; s < len; s++) {
        if (!o->clap[s] || s == last) continue;
        int d = o->dum.hits[s] != 0, t = o->tak.hits[s] != 0;
        if (d) pr[s] = occ * 70 / 100;
        else if (t) pr[s] = occ;
    }
}

void gen_pitch_eval(const struct gen_pitch_params *pp, const struct gen_params *gp, uint32_t bar,
                    struct gen_out *o, struct gen_pitch_out *po, struct gen_evo_state *es)
{
    int len = gp->length;
    uint8_t head[GEN_MAX_STEPS];
    fill8(head, 0, len);
    { int p = 0; for (int i = 0; i < o->ncells; i++) { if (p >= 0 && p < len) head[p] = 1; p += o->cells[i]; } }
    eval_pitch(pp, gp->dyn, o, head, len, bar, po, es);
    apply_wire(pp, o, po, head, len, bar);
    apply_ornament(pp, o, po, head, len, bar);
    clap_answer_prob(o, po->clap_prob, len, gp->coupling == GEN_CPL_CALL_ANSWER);
}
