/* GEN rhythm engine, line-for-line port of emulator v28 JS (integer math). */
#include "gen_engine.h"
/* bank 2: no libc (memset / memcpy would link to the cave's); the loops below must stay loops */
#pragma GCC optimize("Os", "no-tree-loop-distribute-patterns")
static void fill(uint8_t *d, uint8_t v, int n) { for (int i = 0; i < n; i++) d[i] = v; }
static void copy(uint8_t *d, const uint8_t *s, int n) { for (int i = 0; i < n; i++) d[i] = s[i]; }

#define MINI(a,b) ((a)<(b)?(a):(b))
#define MAXI(a,b) ((a)>(b)?(a):(b))

static const uint8_t PART[15][5] = { /* meter 2..16, 0-terminated */
 {2},{3},{2,2},{2,3},{3,3},{3,4},{4,4},{2,2,2,3},{2,3,2,3},{3,4,4},{4,4,4},
 {3,4,3,3},{4,4,3,3},{4,4,4,3},{4,4,4,4}};
static const uint8_t TRI[15][6] = {
 {2},{3},{3,1},{3,2},{2,2,2},{3,2,2},{3,3,2},{3,3,3},{3,3,2,2},{3,3,3,2},{3,3,3,3},
 {3,3,3,2,2},{3,3,3,3,2},{3,3,3,3,3},{3,3,3,3,2,2}};
/* grouping options 1 and 2 per meter (option 0 = PART) */
static const uint8_t GRP[15][2][7] = {
 {{0},{0}}, {{0},{0}}, {{3,1},{0}}, {{3,2},{0}},
 {{2,2,2},{4,2}}, {{2,2,3},{4,3}}, {{3,3,2},{2,3,3}},
 {{3,3,3},{2,3,2,2}}, {{3,3,2,2},{4,3,3}}, {{2,3,3,3},{4,3,4}},
 {{3,3,3,3},{2,3,4,3}}, {{4,3,3,3},{3,3,4,3}}, {{3,4,4,3},{4,3,4,3}},
 {{3,4,4,4},{3,3,3,3,3}}, {{3,3,2,3,3,2},{2,3,3,2,3,3}}};

uint32_t gen_xor32(uint32_t s) { s ^= s << 13; s ^= s >> 17; s ^= s << 5; return s; }
static uint32_t step_hash(uint32_t seed, uint32_t step) { return gen_xor32(seed ^ (step * 2654435761u)); }

static int base_cells(uint8_t meter, int grp, int tri, uint8_t *c)
{
    const uint8_t *src = 0; int n = 0, max = 0;
    if (meter >= 2 && meter <= 16) {
        if (tri) { src = TRI[meter-2]; max = 6; }
        else if (grp > 0 && grp <= 2 && GRP[meter-2][grp-1][0]) { src = GRP[meter-2][grp-1]; max = 7; }
        else { src = PART[meter-2]; max = 5; }
        while (n < max && src[n]) { c[n] = src[n]; n++; }
        return n;
    }
    if (tri) { c[0] = meter; return 1; }
    { int left = meter; while (left > 0 && n < 16) { int s = MINI(4, left); c[n++] = s; left -= s; } }
    return n;
}

/* the page's Grouping list: option grp's cells for one bar (0 = none for this meter) */
int gen_group_cells(uint8_t meter, int grp, uint8_t *c)
{
    if (grp > 0 && (meter < 2 || meter > 16 || grp > 2 || !GRP[meter-2][grp-1][0]))
        return 0;
    return base_cells(meter, grp, 0, c);
}

static int extend_cells(const uint8_t *b, int nb, int len, uint8_t *out)
{
    int pos = 0, ci = 0, n = 0;
    while (pos < len) { int c = b[ci % nb]; out[n++] = MINI(c, len - pos); pos += c; ci++; }
    return n;
}

static void weight_bed(uint8_t *w, int len, const uint8_t *cells, int nc)
{
    int pos = 0;
    for (int i = 0; i < nc; i++) { int clen = cells[i]; if (!clen) continue;
        for (int s = 0; s < clen && pos < len; s++, pos++) {
            if (s == 0) w[pos] = 255;
            else { int v = 192; if (clen > 2) v = 192 - (128*(s-1) + clen-2) / (clen-1); if (v < 64) v = 64; w[pos] = v; }
        }
    }
    while (pos < len) w[pos++] = 32;
}

static void grid_bed(uint8_t *w, int len, const uint8_t *cs, int ns, const uint8_t *ct, int nt, int grid)
{
    if (grid == 0) { weight_bed(w, len, cs, ns); return; }
    if (grid >= 1000) { weight_bed(w, len, ct, nt); return; }
    uint8_t ws[GEN_MAX_STEPS], wt[GEN_MAX_STEPS];
    weight_bed(ws, len, cs, ns); weight_bed(wt, len, ct, nt);
    for (int s = 0; s < len; s++) w[s] = MINI(255, ((1000-grid)*ws[s] + grid*wt[s]) / 1000);
}

static int g_straight(int step, int len, int n, const uint8_t *w)
{
    if (!n || !len)
        return 0;
    int r = 0;
    for (int i = 0; i < len; i++) if (w[i] > w[step] || (w[i] == w[step] && i < step)) r++;
    return r < n;
}
static int g_euclid(int step, int len, int n) { if (!n || !len) return 0; if (n >= len) return 1; return (step*n) % len < n; }
static int g_tm(int v) { v ^= v>>4; v ^= v>>2; v ^= v>>1; return v & 1; }
static int g_rs(int v) { int p = 0; while (v >= 2) { if ((v&3) == 3) p++; v >>= 1; } return p & 1; }
static int g_cantor(int s, int n)
{
    if (n <= 3) return 1;
    while (n >= 3) { int t = n/3; if (!t) break; if (s/t == 1) return 0; s %= t; n = t; }
    return 1;
}
static int g_ca(int step, int len, uint32_t seed)
{
    uint8_t row[GEN_MAX_STEPS], tmp[GEN_MAX_STEPS];
    if (!len) return 0;
    fill(row, 0, len); row[seed % len] = 1;
    for (int g = 0; g < (step & 7); g++) {
        for (int i = 0; i < len; i++) tmp[i] = row[(i+len-1)%len] ^ row[(i+1)%len];
        copy(row, tmp, len);
    }
    return row[step % len];
}
static int spread_fn(int g, int s, int len, int n, uint32_t seed, const uint8_t *w)
{
    switch (g) {
    case 0: return g_straight(s, len, n, w);
    case 1: return g_euclid(s, len, n);
    case 2: return g_tm(s);
    case 3: return g_rs(s);
    case 4: return g_cantor(s, len);
    default: return g_ca(s, len, seed);
    }
}

/* hits from an existing weight bed: density cut, spread morph, trim, rotation */
static void lane_hits(uint8_t *hits, const uint8_t *w, int len, int density, int spread, int rot, uint32_t seed)
{
    int n = (density*len + 500) / 1000; if (n > len) n = len;
    int ci = spread / 200; if (ci >= 5) ci = 4;
    int f1k = (spread - ci*200) * 5;
    int gA = ci, gB = MINI(ci+1, 5), act = 0;
    for (int s = 0; s < len; s++) {
        uint32_t h = step_hash(seed, s);
        int g = (int)(h % 1000) < f1k ? gB : gA;
        hits[s] = (spread_fn(g, s, len, n, seed, w) && n > 0) ? 100 : 0;
        if (hits[s]) act++;
    }
    while (act > n) {
        int worst = 256, wi = 0;
        for (int s = 0; s < len; s++) if (hits[s] && w[s] < worst) { worst = w[s]; wi = s; }
        hits[wi] = 0; act--;
    }
    if (rot) {
        uint8_t tmp[GEN_MAX_STEPS]; int r = rot % len; if (r < 0) r += len;
        for (int s = 0; s < len; s++) tmp[(s+r)%len] = hits[s];
        copy(hits, tmp, len);
    }
}

static void lane_init(struct gen_lane_o *L, int len)
{
    fill(L->orn, 0, len); fill(L->gate, 1, len); fill(L->prob, 100, len); fill(L->ratchet, 0, len);
}

/* cell index walk shared by gate/ghost-reply loops */
#define CELL_WALK(s) while (ci < nc && cpos + cells[ci] <= (s) && ci + 1 < nc) { cpos += cells[ci]; ci++; }

static void bias_response(const uint8_t *dh, const uint8_t *dw, uint8_t *tw, int len, int mode,
                          const int16_t *cells, int nc, int meter)
{
    if (mode == GEN_CPL_GHOST_REPLY) {
        int cpos = 0, ci = 0;
        for (int s = 0; s < len; s++) {
            CELL_WALK(s)
            if (!dh[s]) continue;
            int clen = ci < nc ? cells[ci] : 4;
            int boost = 40 + (dw[s] ? dw[s] : 128) * 50 / 255;
            int half = (clen >> 1) ? (clen >> 1) : 1;
            int r1 = (s + half) % len, r2 = (s + 1) % len;
            tw[r1] = MINI(255, tw[r1] + boost);
            if (r2 != r1) tw[r2] = MINI(255, tw[r2] + (boost >> 1));
        }
    } else if (mode == GEN_CPL_GAP_FILL) {
        for (int s = 0; s < len; s++) if (!dh[s]) tw[s] = MINI(255, tw[s] + 60);
    } else if (mode == GEN_CPL_UNISON_CADENCE) {
        int cpos = 0;
        for (int i = 0; i < nc; i++) { int hd = cpos % len; tw[hd] = MINI(255, tw[hd] + 100); cpos += cells[i]; }
    } else if (mode == GEN_CPL_CADENCE) {
        int bl = MINI(meter, len); if (!bl) bl = len;
        uint8_t head[GEN_MAX_STEPS]; fill(head, 0, len);
        int cp = 0; for (int i = 0; i < nc; i++) { if (cp < len) head[cp] = 1; cp += cells[i]; }
        for (int bs = 0; bs < len; bs += bl) {
            int be = MINI(bs + bl, len);
            for (int s = bs; s < be; s++) {
                int cad = 2*(s-bs) > bl ? 2*(s-bs) - bl : 0;
                if (head[s]) tw[s] = MINI(255, tw[s] + cad*80/bl);
                else tw[s] = MAXI(16, tw[s] - cad*30/bl);
            }
        }
    }
}

static void couple(const uint8_t *dh, uint8_t *th, uint8_t *torn, int len, int mode, const int16_t *cells, int nc)
{
    if (mode == GEN_CPL_INTERLOCK || mode == GEN_CPL_CADENCE) {
        for (int s = 0; s < len; s++) { if (dh[s] && th[s]) th[s] = 0; if (dh[s] && torn[s]) torn[s] = 0; }
    } else if (mode == GEN_CPL_UNISON_CADENCE) {
        uint8_t head[GEN_MAX_STEPS]; fill(head, 0, len);
        int cpos = 0; for (int i = 0; i < nc; i++) { head[((cpos % len) + len) % len] = 1; cpos += cells[i]; }
        for (int s = 0; s < len; s++) {
            if (head[s]) { if (dh[s] && !th[s]) th[s] = 70; }
            else { if (dh[s] && th[s]) th[s] = 0; if (dh[s] && torn[s]) torn[s] = 0; }
        }
    }
}

static void eval_drive(struct gen_lane_o *L, int len, int drive, uint32_t seed, const int16_t *cells, int nc, int bp)
{
    fill(L->ratchet, 0, len);
    int cpos = 0, ci = 0;
    for (int s = 0; s < len; s++) { CELL_WALK(s) int clen = ci < nc ? cells[ci] : 4; L->gate[s] = MAXI(1, clen*3/4); }
    fill(L->orn, 0, len);
    for (int s = 0; s < len; s++)
        if (L->hits[s] && L->hits[(s+len-1)%len])
            L->hits[s] = MAXI(70, (int)L->hits[s] - 5 - (int)(step_hash(seed, s) % 11));
    if (!drive) { fill(L->prob, 100, len); return; }
    int dd = MINI(drive, 333);
    for (int s = 0; s < len; s++) if (L->hits[s]) {
        int drop = (255 - L->weight[s]) * 25 * dd / (255*333);
        L->hits[s] = MAXI(60, (int)L->hits[s] - drop);
    }
    if (drive > 333) {
        int pd = MINI(drive - 333, 333);
        for (int s = 0; s < len; s++) {
            if (L->weight[s] < 192) {
                uint32_t h = step_hash(seed ^ 0x44525642u, s + bp*97);
                int drop = pd * 40 * (255 - L->weight[s]) / (333*255);
                L->prob[s] = MAXI(50, 100 - drop + (int)(h % 15));
            } else L->prob[s] = 100;
        }
    } else fill(L->prob, 100, len);
    if (drive > 666) {
        int rd = drive - 666;
        for (int s = 0; s < len; s++) if (L->hits[s] && L->weight[s] > 160) {
            uint32_t h = step_hash(seed ^ 0x52415443u, s + bp*53);
            int m = h % 100;
            if (m*334 < rd*60) L->ratchet[s] = (m*334 < rd*20) ? 2 : 1;
        }
    }
}

static void eval_life(struct gen_lane_o *L, int len, int life, int spread, uint32_t seed,
                      const int16_t *cells, int nc, int bp)
{
    int cpos = 0, ci = 0;
    for (int s = 0; s < len; s++) {
        CELL_WALK(s) int clen = ci < nc ? cells[ci] : 4;
        int g = (life*clen + 500) / 1000;
        if (g == 0 && L->hits[s])
            g = 1;
        if (g > 255)
            g = 255;
        L->gate[s] = g;
    }
    fill(L->orn, 0, len);
    int dist = life - 500, gp = 0;
    if (dist > -500 && dist < 500) gp = 100 - dist*dist/2500;
    if (gp > 0) {
        int ng = (gp*len + 50) / 100; if (ng > len) ng = len;
        uint8_t gaps[GEN_MAX_STEPS], sc[GEN_MAX_STEPS], placed[GEN_MAX_STEPS]; int ngp = 0;
        for (int s = 0; s < len; s++) if (!L->hits[s]) gaps[ngp++] = s;
        if (ng > ngp) ng = ngp;
        for (int i = 0; i < ngp; i++) { int s = gaps[i], v = 0;
            if (L->hits[(s+len-1)%len])
                v += 2;
            if (L->hits[(s+1)%len])
                v += 2;
            v += L->weight[s] >> 6; sc[i] = v; placed[i] = 0; }
        for (int p = 0; p < ng; p++) {
            int best = 0, bi = 0;
            for (int i = 0; i < ngp; i++) if (!placed[i] && sc[i] > best) { best = sc[i]; bi = i; }
            if (!best && p) break;
            placed[bi] = 1;
            L->orn[gaps[bi]] = 40 + step_hash(seed, gaps[bi]) % 41;
        }
    }
    for (int s = 0; s < len; s++) {
        int w = L->weight[s];
        if (life <= 50 || life >= 950) L->prob[s] = 100;
        else if (life < 350) {
            if (life - 50 < 150) L->prob[s] = (bp & 3) == 3 ? 50 + (s & 1)*25 : 100;
            else L->prob[s] = ((bp & 1) == 1 && w < 192) ? 70 : 100;
        } else {
            uint32_t h = step_hash(seed ^ 0x50524F42u, s);
            int org = 60 + w*35/255 - 10 + (int)(h % 20); if (org > 100) org = 100;
            if (life < 650) L->prob[s] = org;
            else { int r = (life-650)*100/300; if (r > 100) r = 100; L->prob[s] = org + (100-org)*r/100; }
        }
    }
    if (spread > 700) {
        int chance = 20 + (spread - 700)*20/300;
        for (int s = 0; s < len; s++) if (L->hits[s] && L->weight[s] > 128) {
            int m = step_hash(seed ^ 0x42555253u, s + bp*71) % 100;
            if (m < chance) L->ratchet[s] = (m*10 < chance*3) ? 2 : 1;
        }
    }
}

static void eval_clap(uint8_t *clap, int len, int macro, const int16_t *cells, int nc, int meter,
                      const struct gen_lane_o *D, const struct gen_lane_o *T, int cpl, uint32_t seed)
{
    fill(clap, 0, len);
    if (!macro) return;
    int bl = meter; uint32_t sd = seed ? seed : 0xC1A9;
    if (macro <= 99) {
        int rot = (macro-1)*bl/98;
        if (macro < 50) { for (int s = rot % bl; s < len; s += bl*2) clap[s] = 90; }
        else { int half = bl/2;
            for (int bs = 0; bs < len; bs += bl) {
                int s1 = bs + rot % bl; if (s1 < len) clap[s1] = 90;
                int s2 = bs + (rot + half) % bl; if (s2 < len) clap[s2] = 82; } }
    } else if (macro <= 299) {
        int rot = (macro-100)*bl/199, q = bl/4 ? bl/4 : 1;
        for (int bs = 0; bs < len; bs += bl)
            for (int p = 0; p < 4; p++) { int s = bs + (rot + p*q) % bl; if (s < len) clap[s] = p ? 85 : 90; }
    } else if (macro <= 799) {
        int32_t in[GEN_MAX_STEPS];
        int nd = 2 + (macro-300)*4/499;
        for (int s = 0; s < len; s++) {
            int dh = D->hits[s], th = T->hits[s];
            in[s] = (dh && th) ? 3*512 : (dh || th) ? 512 : 2*512;
            in[s] += D->weight[s] + T->weight[s];
            if ((cpl == GEN_CPL_GHOST_REPLY || cpl == GEN_CPL_CADENCE) && !dh && !th) in[s] += 512;
        }
        for (int bs = 0; bs < len; bs += bl) {
            int be = MINI(bs + bl, len), n = MINI(nd, be - bs);
            uint8_t used[GEN_MAX_STEPS]; fill(used, 0, GEN_MAX_STEPS);
            for (int i = 0; i < n; i++) {   /* stable descending pick == JS stable sort */
                int bi = -1;
                for (int s = bs; s < be; s++) if (!used[s] && (bi < 0 || in[s] > in[bi])) bi = s;
                if (bi < 0) break;
                used[bi] = 1;
                clap[bi] = i ? 80 + step_hash(sd, bi) % 10 : 90;
            }
        }
    } else {
        int jn = macro - 800;
        for (int bs = 0; bs < len; bs += bl) {
            int cpos = 0, placed = 0;
            for (int ci = 0; ci < nc && placed < 3; ci++) {
                int s = bs + cpos; if (s >= len) break;
                int m = step_hash(sd, s + bs) % 17;
                int base = placed == 0 ? 95 : placed == 1 ? 88 : 82;
                int v = (base*200 + (m - 8)*jn) / 200;
                clap[s] = MAXI(70, MINI(100, v));
                cpos += cells[ci % nc]; placed++;
            }
        }
    }
}

/* v51 Call & Answer: Dum calls, Tak answers in the gaps; hit positions stay, only the chances move */
static void call_answer_prob(const struct gen_lane_o *D, struct gen_lane_o *T, int len)
{
    for (int s = 0; s < len; s++) {
        if (!T->hits[s] && !T->orn[s]) continue;
        int p = T->prob[s];
        if (D->hits[s]) p = MAXI(5, p * 10 / 100);
        else if (D->hits[(s + len - 1) % len]) p = p * 40 / 100;
        else p = MAXI(p, 90);
        T->prob[s] = (uint8_t)p;
    }
}

/* v51: the clap yields to the call and the answer; free steps and the last clap stay at 100 */
static void clap_answer_prob(const struct gen_lane_o *D, const struct gen_lane_o *T, const uint8_t *clap, uint8_t *pr, int len)
{
    int n = 0, last = -1;
    for (int s = 0; s < len; s++) if (clap[s]) { n++; last = s; }
    int load = n * 100 / len, occ = MAXI(20, 80 - 2 * load);
    for (int s = 0; s < len; s++) {
        pr[s] = 100;
        if (!clap[s] || s == last) continue;
        if (D->hits[s]) pr[s] = (uint8_t)(occ * 70 / 100);
        else if (T->hits[s]) pr[s] = (uint8_t)occ;
    }
}

void gen_eval(const struct gen_params *p, uint32_t bar, struct gen_out *o)
{
    int len = p->length, bp = bar & 3;
    uint8_t bs[16], bt[16], cs[GEN_MAX_CELLS], ct[GEN_MAX_CELLS];
    int nbs = base_cells(p->meter, p->grouping, 0, bs), nbt = base_cells(p->meter, 0, 1, bt);
    int ns = extend_cells(bs, nbs, len, cs), nt = extend_cells(bt, nbt, len, ct);
    int nc = MAXI(ns, nt), sum = 0;
    for (int i = 0; i < nc; i++) {
        int sv = i < ns ? cs[i] : cs[ns-1], tv = i < nt ? ct[i] : ct[nt-1];
        int v = ((1000 - p->grid)*sv + p->grid*tv + 500) / 1000; if (v < 1) v = 1;
        o->cells[i] = v; sum += v;
    }
    if (sum != len && nc) o->cells[nc-1] += len - sum;
    o->ncells = nc;

    /* Dyn spread drift */
    int dyn = p->dyn, amp = dyn*2;
    int db = dyn > 0 ? MAXI(1, (850 - 7*dyn)/100) : 0, tb = dyn > 0 ? MAXI(1, (db+1) >> 1) : 0;
    int ddr = 0, tdr = 0;
    if (dyn && db) ddr = (int)(gen_xor32(p->dum.seed ^ ((bar/db) * 0x9E3779B9u)) % (uint32_t)(amp*2+1)) - amp;
    if (dyn && tb) tdr = (int)(gen_xor32(p->tak.seed ^ ((bar/tb) * 0x9E3779B9u)) % (uint32_t)(amp*2+1)) - amp;
    int dse = MAXI(0, MINI(1000, p->dum.spread + ddr)), tse = MAXI(0, MINI(1000, p->tak.spread + tdr));

    struct gen_lane_o *D = &o->dum, *T = &o->tak;
    grid_bed(D->weight, len, cs, ns, ct, nt, p->grid);
    lane_hits(D->hits, D->weight, len, p->dum.density, dse, p->dum.rotation, p->dum.seed); lane_init(D, len);
    grid_bed(T->weight, len, cs, ns, ct, nt, MINI(1000, p->grid + 50));
    lane_hits(T->hits, T->weight, len, p->tak.density, tse, p->tak.rotation, p->tak.seed); lane_init(T, len);

    if (p->coupling >= GEN_CPL_GHOST_REPLY && p->coupling <= GEN_CPL_CADENCE) {
        bias_response(D->hits, D->weight, T->weight, len, p->coupling, o->cells, nc, p->meter);
        lane_hits(T->hits, T->weight, len, p->tak.density, tse, p->tak.rotation, p->tak.seed);
    }
    couple(D->hits, T->hits, T->orn, len, p->coupling, o->cells, nc);
    eval_drive(D, len, p->dum.perf, p->dum.seed, o->cells, nc, bp);
    eval_life(T, len, p->tak.perf, p->tak.spread, p->tak.seed, o->cells, nc, bp);
    if (p->coupling == GEN_CPL_CALL_ANSWER) call_answer_prob(D, T, len);
    eval_clap(o->clap, len, p->clap_macro, o->cells, nc, p->meter, D, T, p->coupling, p->dum.seed ^ 0xC1A90000u);
    if (p->coupling == GEN_CPL_CALL_ANSWER) clap_answer_prob(D, T, o->clap, o->clap_prob, len);
    else fill(o->clap_prob, 100, GEN_MAX_STEPS);
}
