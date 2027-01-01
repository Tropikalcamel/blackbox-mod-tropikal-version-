/*
 * GOAT's sound (goat.h), bank 2, audio task: one hit from its numbers, 48 kHz. The emulator v39's hitGen (skinned drums), line by
 * line, with the low pass gate and without the diode filter. The low pass gate follows Mutable Instruments Plaits (MIT).
 * What was changed for speed, not for sound: the Bessel gains come from a table (goat_tab.inc), the tones lie side by side, the
 * delay lines count up instead of taking a remainder, and with Glide at 0 a tone's step is worked out once per hit.
 */
#include "goat.h"
#include "pm.h"
#include "goat_math.h"
#include "goat_tab.inc"

/* no calls to memset / memcpy: bank 2 has none of its own */
#pragma GCC optimize("O2", "no-tree-loop-distribute-patterns", "no-math-errno", "no-trapping-math")

static inline float gm_fast_sin(float x)
{
    float u = x * (1024.0f / G_2PI);
    int i = (int)g_floor(u);
    float f = u - (float)i;
    unsigned k = (unsigned)i & 1023u;
    return pm_sin_tab[k] + (pm_sin_tab[k + 1u] - pm_sin_tab[k]) * f;
}

static inline float gm_fast_cos(float x)
{
    float u = x * (1024.0f / G_2PI) + 256.0f;
    int i = (int)g_floor(u);
    float f = u - (float)i;
    unsigned k = (unsigned)i & 1023u;
    return pm_sin_tab[k] + (pm_sin_tab[k + 1u] - pm_sin_tab[k]) * f;
}

static inline void gm_fast_sincos(float x, float *s, float *c)
{
    float u = x * (1024.0f / G_2PI);
    int i = (int)g_floor(u);
    float f = u - (float)i;
    unsigned ks = (unsigned)i & 1023u;
    unsigned kc = (ks + 256u) & 1023u;
    *s = pm_sin_tab[ks] + (pm_sin_tab[ks + 1u] - pm_sin_tab[ks]) * f;
    *c = pm_sin_tab[kc] + (pm_sin_tab[kc + 1u] - pm_sin_tab[kc]) * f;
}

#define SR    48000.0f
#define ISR   (1.0f / 48000.0f)
#define BLOCK 32
#define N0    G_NORM0

static const float g_clay[3][2] = {{1, 1}, {2.83f, .7f}, {5.42f, .4f}};
static const float g_fp[4] = {.33f, .72f, -.33f, -.72f};
static const float g_hands[5][4] = {{1, 1, 1.5f, .6f}, {.25f, .6f, 1.5f, .5f}, {.15f, .25f, 1.5f, .85f}, {.6f, 1.8f, 2.5f, .4f}, {.4f, .4f, 1.5f, .7f}};

/* mode k at r from the middle: four-point Lagrange in the table */
static float gain_at(int k, float r)
{
    float x = g_lim(r, 0.0f, 1.0f) * G_RSTEPS;
    int i = (int)x;
    if (i > G_RSTEPS - 1)
        i = G_RSTEPS - 1;
    float t = x - (float)i, a = t + 1.0f, b = t - 1.0f, c = t - 2.0f;
    const float *q = &g_bes[k][i];
    return q[0] * t * b * c * (-1.0f / 6.0f) + q[1] * a * b * c * 0.5f - q[2] * a * t * c * 0.5f + q[3] * a * t * b * (1.0f / 6.0f);
}

static inline float noise(uint32_t *r)
{
    uint32_t x = *r;
    x ^= x << 13;
    x ^= x >> 17;
    x ^= x << 5;
    *r = x;
    return (float)(int32_t)x * (1.0f / 2147483648.0f);
}

static uint32_t seedmix(int seed, int mul, int add)
{
    uint32_t r = (uint32_t)seed * (uint32_t)mul + (uint32_t)add;
    return r ? r : 1u;
}

static float b259(float v)
{
    float a = g_abs(v), y = 5.0f * a;
    for (int i = 0; i < 5; i++)
        if (a > g_b259[i][0])
            y += g_b259[i][1] * (a - g_b259[i][0]);
    return v < 0 ? -y : y;
}

static float b259_area(float v)
{
    float a = g_abs(v), y = 2.5f * a * a;
    for (int i = 0; i < 5; i++)
        if (a > g_b259[i][0]) {
            float t = a - g_b259[i][0];
            y += .5f * g_b259[i][1] * t * t;
        }
    return y;
}

/* Size: a bigger pot is lower and rings longer */
static void sized(struct goat_drum *d)
{
    float z = d->size;
    if (z == 1.0f || z <= 0.0f)
        return;
    float q = g_sqrt(z);
    d->size = 1.0f;
    d->tune /= z;
    d->bfreq /= z;
    d->cfreq /= g_pow(z, 1.4f);
    d->decay *= q;
    d->bring *= q;
    d->cring *= q;
}

static float upf(float x, float a, float b, float u) { return g_min(1.0f, x * (1.0f + (u > 0 ? a : b) * u)); }

/* how hard the hit is, on the engine's own settings (Roi: no knobs for it) */
static void force(struct goat_drum *d, float vel)
{
    float u = vel > .8f ? (vel - .8f) * 5.0f : (vel - .8f) / .8f;
    if (u == 0.0f)
        return;
    d->fold = upf(d->fold, 1.6f, .9f, u);
    d->buzz = upf(d->buzz, .2f, .8f, u);
    d->cbuzz = upf(d->cbuzz, .5f, .9f, u);
    d->fbk = upf(d->fbk, .2f, .9f, u);
    d->clay = upf(d->clay, .4f, .5f, u);
    d->fm = upf(d->fm, .3f, .8f, u);
    d->shkt *= 1.0f + (u > 0 ? .4f : .6f) * u;
    d->rise *= 1.0f - (u > 0 ? .5f : 1.0f) * u;
}

/* the skin's lowest mode and the air, coupled: their two pitches (rad / s) and the turn between them */
static void pair(float w0, float bfreq, float couple, float *hi, float *lo, float *C, float *S)
{
    float a = w0 * w0, wb = G_2PI * bfreq, b = wb * wb, cc = couple * w0 * wb, th = .5f * g_atan2(2.0f * cc, a - b), c, s;
    g_sincos(th, &s, &c);
    *hi = g_sqrt(a * c * c + b * s * s + 2.0f * cc * s * c);
    *lo = g_sqrt(g_max(0.0f, a * s * s + b * c * c - 2.0f * cc * s * c));
    *C = c;
    *S = s;
}

static float base_pitch(const struct goat_drum *d)
{
    float hi, lo, C, S;
    pair(G_2PI * d->tune, d->bfreq, d->couple, &hi, &lo, &C, &S);
    float oh = C * C - 1.2f * S * C, ol = S * S + 1.2f * S * C;
    return (g_abs(ol) > g_abs(oh) ? lo : hi) * (1.0f / G_2PI);
}

static float max_bend(float fc, float fm, float top) { return g_min(6.0f, g_max(0.0f, (top - fc) / fm - 1.0f)); }

static float goat(float f) { return 6.91f / 1.2066f + (6.91f / .15042f - 6.91f / 1.2066f) * g_pow(g_min(f / 6000.0f, 4.0f), .72809f); }

static float hann(float x)
{
    return g_abs(x - 1.0f) < 1e-3f ? .5f : x < 1e-6f ? 1.0f : g_sin(G_PI * x) / (G_PI * x) / (1.0f - x * x);
}

/* the gate's two fall rates from the time to -40 dB (Gate decay) */
static void gate_rates(float T, float *fast, float *slow)
{
    float a = -2.0f, b = 2.0f, S = 0, L = 0;
    for (int i = 0; i < 24; i++) {
        float m = (a + b) * .5f;
        S = 200.0f * g_exp2(-8.0f * m);
        L = 20.0f * g_exp2(-6.0f * m);
        float t = g_log((L - (L - S) * 1e-8f) / 1e-8f / S) * .25f / L;
        if (t < T) a = m; else b = m;
    }
    *fast = 200.0f * g_exp2(-8.0f * a);
    *slow = 20.0f * g_exp2(-6.0f * a);
}

/* where the drum's tones lie (w, rad / s), how fast each dies (sg), how the hand reaches it (g) and how loud it is heard (o):
   24 skin modes, the split ones, the air (M - 1), three of the wall. Gives M */
static int tones(const struct goat_drum *d, const struct goat_stroke *s, float hard, struct goat_tone *t, float *w, float *sg)
{
    int PAIR[24], np = 0;
    if (d->rough > 0)
        for (int k = 0; k < 24; k++)
            if (g_mm[k] > 0)
                PAIR[np++] = k;
    int M = 24 + 1 + np, B = M - 1;
    float patch = .13f - .11f * hard;
    float j0 = g_mj[0], f0 = j0 * g_sqrt((1.0f + d->thick * .004f * j0 * j0) / (1.0f + d->air / j0));
    float ln1 = d->gsk > 0 ? 6.91f / d->decay / goat(d->tune) : 0;
    for (int k = 0; k < 24; k++) {
        float j = g_mj[k], f = d->tune * (j * g_sqrt((1.0f + d->thick * .004f * j * j) / (1.0f + d->air / j))) / f0;
        w[k] = G_2PI * f;
        sg[k] = 6.91f / d->decay * g_pow(f / d->tune, d->tilt);
        if (d->gsk > 0)
            sg[k] = g_pow(sg[k], 1.0f - d->gsk) * g_pow(ln1 * goat(f) * (k == 1 ? 8.0f : k == 2 ? 1.65f : 1.0f), d->gsk);
        t[k].g = gain_at(k, s->pos) * g_exp(-((j * patch) * (j * patch)) * .25f);
        t[k].o = 1.0f;
    }
    for (int i = 0; i < np; i++) {                      /* Uneven hide: each turning mode splits in two */
        int k = PAIR[i], q = 24 + i;
        float e = .03f * d->rough * (.5f + (float)((k * 7) % 11) / 11.0f);
        w[q] = w[k] * (1.0f + e);
        w[k] *= 1.0f - e;
        sg[q] = sg[k];
        t[k].g *= .6f;
        t[q].g = t[k].g * .85f;
        t[q].o = 1.0f;
    }
    {
        float hi, lo, C, S, sb = 6.91f / d->bring, s0 = sg[0];
        pair(w[0], d->bfreq, d->couple, &hi, &lo, &C, &S);
        w[0] = hi;
        w[B] = lo;
        sg[0] = C * C * s0 + S * S * sb;
        sg[B] = S * S * s0 + C * C * sb;
        t[B].g = t[0].g;
        t[0].o = C * C - 1.2f * S * C;
        t[B].o = S * S + 1.2f * S * C;
    }
    for (int i = 0; i < 3; i++) {
        int k = M + i;
        float q = g_clay[i][0];
        w[k] = G_2PI * d->cfreq * q;
        sg[k] = 6.91f / d->cring * g_pow(q, .5f + .9f * d->wall);
        float p2 = s->pos * s->pos;
        t[k].g = (.1f + .9f * p2 * p2 * p2) * g_clay[i][1] * (.15f + .85f * hard);
        t[k].o = d->clay * 7.0f;
    }
    return M;
}

/* The hit as the page's hitTable makes it: Burst is noise through a high-pass and a low-pass that Position sets, falling 60 dB in Hit
   length; Sample is a part of a recording with short fades. Worked out twice: once for its energy, then while it sounds. */
static void biquad(float *q, float f, int hp)
{
    float s, c;
    g_sincos(G_2PI * g_min(f, SR * .45f) * ISR, &s, &c);
    float al = s * .70710678f, a0 = 1.0f / (1.0f + al);
    q[0] = (hp ? 1.0f + c : 1.0f - c) * .5f * a0;
    q[1] = 2.0f * c * a0;
    q[2] = (1.0f - al) * a0;
}

static float ex_next(struct goat_ex *e)
{
    float x;
    int i = e->i++;
    if (e->kind == 2) {
        float *y = e->y, u = noise(&e->r), a = e->h[0] * (u - 2.0f * y[0] + y[1]) + e->h[1] * y[2] - e->h[2] * y[3];
        y[1] = y[0];
        y[0] = u;
        float b = e->l[0] * (a + 2.0f * y[2] + y[3]) + e->l[1] * y[4] - e->l[2] * y[5];
        y[3] = y[2];
        y[2] = a;
        y[5] = y[4];
        y[4] = b;
        x = b * g_min(1.0f, (float)(i + 1) * e->up) * e->env;
        e->env *= e->fall;
    } else {
        float q = e->at + (float)i * e->step;
        int k = (int)q;
        if (k + 1 >= e->p.n) {
            e->i = e->n;
            return 0.0f;
        }
        q -= (float)k;
        x = ((float)e->p.d[k] * (1.0f - q) + (float)e->p.d[k + 1] * q) * (1.0f / 32768.0f) * g_min(1.0f, (float)i * (1.0f / (.0005f * SR))) *
            g_min(1.0f, (float)(e->n - i) * (1.0f / (.003f * SR)));
    }
    return x * e->gain;
}

static void ex_back(struct goat_ex *e, int seed)
{
    e->i = 0;
    e->env = 1.0f;
    e->r = seedmix(seed, 11, 5);
    for (int k = 0; k < 6; k++)
        e->y[k] = 0;
}

static void ex_pulse(struct goat_ex *e, const struct goat_stroke *s, const struct goat_pulse *p)
{
    e->p.d = p->d;
    e->p.n = p->n;
    e->at = s->xst * (float)(p->n - 2);
    e->step = p->rate * ISR * g_exp2(s->xsp * (1.0f / 12.0f));
}

static int ex_len(const struct goat_stroke *s) { return (int)g_max(8.0f, g_round(g_min(s->xln, GOAT_PULSE_S) * SR)); }

float goat_pulse_energy(const struct goat_stroke *s, const struct goat_pulse *p)
{
    struct goat_ex e;
    float E = 0;
    e.kind = 3;
    e.n = ex_len(s);
    e.gain = 1.0f;
    ex_pulse(&e, s, p);
    for (e.i = 0; e.i < e.n;) {
        float x = ex_next(&e);
        E += x * x;
    }
    return g_max(E, 1e-12f);
}

static void ex_start(struct goat_ex *e, const struct goat_stroke *s, float force, int seed, const struct goat_pulse *p)
{
    int kind = (int)g_lim(g_round(s->xc), 0.0f, 3.0f);
    e->kind = 0;
    if (kind < 2 || (kind == 3 && (!p || !p->d || p->n < 4)))
        return;
    e->n = ex_len(s);
    e->kind = kind;
    e->gain = 1.0f;
    if (kind == 2) {
        e->up = 1.0f / g_min(.001f * SR, (float)e->n * .25f);
        e->fall = g_exp(-6.91f / (float)e->n);
        biquad(e->h, 40.0f + 500.0f * s->pos, 1);
        biquad(e->l, 500.0f + 15000.0f * s->pos, 0);
    } else {
        ex_pulse(e, s, p);
    }
    ex_back(e, seed);
    /* Its energy, all in this one block: a long one is not run twice in full (100 ms took 370,000 instructions). Burst: the first
     * 1024 samples, the rest of its fall is known. Sample: goat_pulse_energy did it before; if not (a knob
     * was turned a moment ago) all of the first 512, then every 8th or so, never in step with a tone. */
    static const uint8_t skip[4] = {5, 11, 7, 9};
    float E = kind == 3 ? p->e : 0.0f;
    int known = E > 0.0f, n = kind == 2 && e->n > 1024 ? 1024 : e->n;
    for (int k = 0, w = 1; !known && k < n && e->i < e->n; k += w) {
        w = kind == 3 && k >= 512 ? skip[k & 3] : 1;
        if (kind == 3)
            e->i = k;
        float x = ex_next(e);
        E += x * x * (float)w;
    }
    if (n < e->n)
        E /= 1.0f - g_exp(-13.82f * (float)n / (float)e->n);
    if (E < 1e-9f)
        e->n = 0;                                       /* silence: no hit */
    else
        e->gain = (kind == 2 ? .95f : .5f) * force / g_sqrt(E);
    ex_back(e, seed);
}

void goat_hit(struct goat_voice *v, const struct goat_drum *dd, const struct goat_stroke *ss, float vel, int seed, const struct goat_pulse *p)
{
    /* everything up to the delay lines; those only as far as this drum reads them */
    for (uint32_t *w = (uint32_t *)&v->vel, *e = (uint32_t *)v->dl; w < e; w++)
        *w = 0;
    for (unsigned i = 0; i < GOAT_DN; i++)
        ((float *)&v->d)[i] = ((const float *)dd)[i];
    for (unsigned i = 0; i < GOAT_SN; i++)
        ((float *)&v->s)[i] = ((const float *)ss)[i];
    struct goat_drum *d = &v->d;
    const struct goat_stroke *s = &v->s;
    struct goat_tone *t = v->t;
    float *w = v->w, *sg = v->sg;
    v->vel = vel;
    sized(d);
    force(d, vel);
    float fb = base_pitch(d), fs = g_min(3000.0f, g_max(30.0f, fb * d->ratio)), v14 = g_pow(vel, 1.4f);
    v->fb = fb;
    v->fs = fs;
    float hard = g_min(1.0f, g_max(0.0f, s->hard + (vel - .8f) * .35f)), T = .006f * g_pow(.04f, hard), top2 = 0;
    int M = tones(d, s, hard, t, w, sg), N = M + 3, B = M - 1;
    v->M = M;
    v->N = N;
    v->B = B;
    float slow = 1e9f, mute = s->mute * s->mute * 160.0f;
    for (int k = 0; k < M; k++)
        slow = g_min(slow, sg[k] + mute);
    v->hiOn = d->shi > 0;
    v->hT = 6.91f / (d->sht > 0 ? d->sht : .17f);
    if (v->hiOn)
        slow = g_min(slow, v->hT + mute);
    v->suOn = d->sub > 0;
    v->suS = 6.91f / (d->sbd > 0 ? d->sbd : .5f);
    if (v->suOn)
        slow = g_min(slow, v->suS + mute);
    if (d->buzz > 0)
        slow = g_min(slow, 6.91f / d->sring);
    if (d->buzz > 0 && d->fbk > 0)
        slow = g_min(slow, 2.6f / d->shkt);
    v->exM = s->xc > .5f && s->xc < 1.5f;               /* 1 = the hand in contact */
    ex_start(&v->ex, s, v14, seed, p);
    v->len = (int)g_ceil(SR * g_min(4.0f, .03f + (d->buzz > 0 ? 2.0f * d->sdly : 0.0f) + 6.91f / slow + (s->nzt >= .005f ? s->nzt : 0.0f) + (v->ex.kind ? g_min(s->xln, GOAT_PULSE_S) : 0.0f)));
    v->e1 = v->e2 = v->e3 = 1.0f;
    v->mute = mute;
    v->tn = (int)g_max(2.0f, g_round(T * SR));
    v->amp = 2.2f / (float)v->tn * v14;
    v->ntau = g_exp(-1.0f / (SR * (.002f + .006f * (1.0f - hard))));
    v->ne = s->noise * v14;
    v->rng = seedmix(seed, 1, 0);
    v->gt = d->gld > 0 ? g_max(d->gld, .001f) : d->decay * .25f;
    v->gl = d->glide * vel * vel;
    /* strings */
    v->drive = 1.0f + 7.0f * d->fold;
    d->sdly = g_lim(d->sdly, 0.0f, (GOAT_WL - 4) * .5f * ISR);
    v->WL = (int)g_ceil(2.0f * d->sdly * SR) + 3;
    v->sk = .004f * d->sat * d->sat * 44100.0f / SR;
    for (int h = 0; h < 2; h++) {
        float f = fs * g_exp2((h ? .5f : -.5f) * d->sdet * (1.0f / 1200.0f)), L = SR / f - .25f;
        v->dn[h] = L;
        v->Z[h] = (int)g_ceil(L * 1.4f) + 4;
        if (v->Z[h] > GOAT_DL)
            v->Z[h] = GOAT_DL;
        v->lg[h] = g_pow(10.0f, -3.0f / (f * d->sring));
        v->lh[h] = g_pow(10.0f, -3.0f / (fs * (d->sring + d->fbk * d->fbk * 8.0f * d->shkt)));
        for (int i = 0; i < v->Z[h]; i++)
            v->dl[h][i] = 0;
    }
    for (int i = 0; i < v->WL; i++)
        v->W[i] = 0;
    /* operators: the bend stops where its highest tone reaches Ceiling */
    float top = d->ceil * g_exp2(vel - .8f), IS = max_bend(fb, fs, top), IC = max_bend(fb, d->cfreq, top);
    v->i1 = d->fm * IS;
    v->is = IS;
    v->mf0 = d->mfold;
    v->bend = 0;
    for (int i = 0; i < GM_LIVE; i++)
        v->mod[i] = 0;
    v->i3 = d->cfm * IC;
    v->I2 = d->growl * g_min(1.0f, max_bend(fs, fb, top));
    v->opOn = v->i1 > 0 || v->i3 > 0 || d->am > 0;
    float AF = g_lim((top - fb - fs) / (.25f * top), 0.0f, 1.0f);
    v->amD = g_min(1.0f, d->am * 2.0f) * AF;
    v->dry = 1.0f - g_max(0.0f, 2.0f * d->am - 1.0f) * AF;
    v->mg = .4f + 2.6f * d->mfold * g_sqrt(d->mfold);
    v->mn = 2.1f / g_pow(v->mg, .6f);
    v->e1d = g_exp(-6.91f / d->sring * ISR);
    v->e2d = g_exp(-6.91f / d->decay * ISR);
    v->e3d = g_exp(-6.91f / d->cring * ISR);
    v->at = 1.0f / (SR * .002f);
    v->fd = g_exp(-1.0f / (d->shkt * SR));
    v->fc = .003f * d->fbk * 44100.0f / SR;
    v->ft = 1.0f;
    v->jn = (int)g_max(2.0f, g_round(.45f * SR / fs));
    v->jg = v->ex.kind && !v->ex.n ? 0.0f : 1.1f * d->fbk * (1.0f - .75f * s->pos) * v14 * s->exl;
    v->hb = g_min(1.0f, d->hum * 2.0f);
    v->hc = 1.0f - g_exp(-G_2PI * g_min(SR * .2f, fs * (1.5f + 12.0f * (1.0f - d->hum) * (1.0f - d->hum))) * ISR);
    v->hr = g_max(1.0f, d->rise * SR);
    {
        /* Contact's gain. A small skin moves too fast for the strings' weight: they bounce hard and drown it, by up to 17 dB, so
           there the knob grows less from a tenth on. A low skin, or strings that are folded anyway, need no holding back */
        float hi = w[0] * (1.0f / G_2PI), q = g_lim((dd->fold - .2f) * (1.0f / .3f), 0.0f, 1.0f), k = 220.0f / hi;
        k = g_pow(g_lim(k * k, .06f, 1.0f), 1.0f + 2.0f * s->mute * s->mute);      /* a muted skin even less */
        k += (1.0f - k) * q * q * (3.0f - 2.0f * q);
        v->ctg = 30.0f * (d->cont <= .1f ? d->cont : .1f + (d->cont - .1f) * k);
    }
    v->cw = g_min(.9f, G_2PI * 3800.0f * ISR);
    {
        float q0 = w[0] * ISR, a0 = 1.7f * q0, a1 = 2.6f * q0;
        v->RT[0] = .03f * q0 * q0;
        v->RT[1] = .047f * q0 * q0;
        v->RK[0] = a0 * a0;
        v->RK[1] = a1 * a1;
    }
    v->sf = d->sfold > 0;
    if (v->sf)
        v->f0r = 2.2f * .731691f /* .8^1.4 */ * (1e-4f + g_abs(t[0].g * t[0].o * hann(w[0] * (float)v->tn * ISR / G_2PI)) +
                                                g_abs(t[B].g * t[B].o * hann(w[B] * (float)v->tn * ISR / G_2PI)));
    v->exOn = s->exlp < 19000.0f;
    v->nzOn = s->nzlp < 19000.0f;
    v->exk = 1.0f - g_exp(-G_2PI * g_min(s->exlp, SR * .45f) * ISR);
    v->nzk = 1.0f - g_exp(-G_2PI * g_min(s->nzlp, SR * .45f) * ISR);
    v->ntOn = s->nzt >= .005f && s->noise > 0;
    v->nta = 1.0f / (.002f * SR);
    if (v->ntOn) {
        v->nte = g_exp(-6.91f / (s->nzt * SR));
        v->nv = 1.6f * 2.2f * s->noise * v14 * g_sqrt(3.0f * 13.82f / (s->nzt * SR));
    }
    v->nr = seedmix(seed, 7, 3);
    /* mix fold */
    v->m259 = d->mfold > 0 && d->mft >= .5f;
    v->mso = d->msy * .8f;
    v->mk0 = 1.0f - g_exp(-G_2PI * 12.0f * ISR);
    v->mdc = -v->mso;
    if (v->m259) {
        v->mf_off = d->msy * 1.6f;
        v->mf_r = v->mk0;
        float V0 = 6.0f * g_tanh(v->mf_off / 6.0f);
        v->mf_v0 = V0;
        v->mf_F0 = b259_area(V0);
        v->mf_dc = b259(V0);
        v->mf_sg = (b259(V0 + 1e-3f) - v->mf_dc < 0 ? -1.0f : 1.0f) / 3.0f;
    }
    v->suW = G_2PI * g_min(1000.0f, g_max(18.0f, fb * g_exp2(d->sbt / 12.0f))) * ISR;
    v->suA = v->suOn ? 3.0f * d->sub * v14 * s->exl * g_max(0.0f, gain_at(0, s->pos) / N0) : 0.0f;
    v->suK = v->suOn ? v->suA / d->sub : 0.0f;
    v->suE = v->suD = 1.0f;
    v->gfm = 1.0f + g_min(1.0f, d->mfold * 4.0f);
    v->lpg = d->flt >= .5f;
    /* the low pass gate */
    if (v->lpg) {
        float c = d->lpc;
        gate_rates(d->lpd, &v->lS, &v->lL);
        v->ga = g_min(1.0f, 2.0f - 2.0f * c);
        v->lfb = g_min(1.0f, 2.0f * c);
        v->lpk = g_pow(vel, .3f);
        v->lup = v->lpk / (SR * g_min(.003f, g_max(.0005f, .5f / d->tune)));
        v->lk = 2.5f;
        v->lon = 1;
        v->lc303 = g_pow(.303f, 1.0f - v->lfb);
    }
    /* skin highs */
    v->hr0 = seedmix(seed, 13, 7);
    v->hdk = 1.0f;
    for (int k = 0; k < 24; k++)
        top2 = g_max(top2, w[k]);
    if (v->hiOn) {
        float hS, hC, hA;
        g_sincos(g_min(4000.0f * G_2PI, g_max(800.0f * G_2PI, top2)) * ISR, &hS, &hC);
        hA = hS * .70710678f;
        v->hK = (1.0f + hC) * .5f / (1.0f + hA);
        v->hB1 = 2.0f * hC / (1.0f + hA);
        v->hB2 = (1.0f - hA) / (1.0f + hA);
        v->hkr = 1.0f - g_exp(-1.0f / (.001f * SR));
        v->hkl = 1.0f - g_exp(-G_2PI * g_min(SR * .4f, 2500.0f + 7000.0f * hard) * ISR);
        v->hG = 2.0f * d->shi;
    }
    /* the hand in contact: a weight on a hardening spring against the moving skin */
    v->ctOn = v->exM == 1;
    if (v->ctOn) {
        float G2 = 0, tn = (float)v->tn, tn0 = 0, tc0 = 0;
        const float *H = g_hands[(int)g_lim(g_round(s->ht), 0.0f, 4.0f)];
        float e = H[3], tc = tn * H[1];
        for (int k = 0; k < M; k++) {
            float g = t[k].g, fr = w[k] / G_2PI * ISR, a = g * hann(fr * tn), b = g * hann(fr * tc);
            G2 += g * g;
            tn0 += a * a;
            tc0 += b * b;
        }
        float J = v->amp * tn * g_min(2.0f, g_max(.3f, g_sqrt(tn0 / (tc0 + 1e-12f))));
        v->ctA = H[2];
        v->ctN = (int)g_lim(g_ceil(30.0f / tc), 4.0f, 40.0f);
        v->ctM = tn / (3.0f * G2 + 1e-9f) * g_pow(10.0f, 2.0f * (s->wgt - .5f)) * H[0];
        float v0 = J / (v->ctM * (1.0f + e) * (1.0f + .4f * s->bnc)), cm = tc * v0 / (v->ctA < 2.0f ? G_HERTZ15 : G_HERTZ25);
        v->ctV = v0;
        v->ctK = (v->ctA + 1.0f) * .5f * v->ctM * v0 * v0 / g_pow(cm, v->ctA + 1.0f);
        v->ctMu = .75f * (1.0f - e * e) / v0;
        float wr = G_PI / (.008f * SR);
        v->ctW2 = s->bnc * wr * wr;
    }
    for (int k = 0; k < M; k++) {                       /* how far each tone is bent: not at all, half, full */
        float f = w[k] / G_2PI, q = IS > 0 ? max_bend(f, fs, top) / IS : IC > 0 ? max_bend(f, d->cfreq, top) / IC : 0.0f;
        v->bk[k] = (uint8_t)((q >= .75f ? 4 : q >= .25f ? 2 : 0) + (f + fs <= top));
    }
    for (int k = 0; k < N; k++) {
        float om = w[k] * ISR, sn, c;
        if (om < 2.9f) {
            g_sincos(om, &sn, &c);
            v->s0[k] = sn;
            v->c0[k] = c;
            v->rb[k] = g_exp(-sg[k] * ISR);
        }                                               /* else 0: above the audible */
    }
    v->em = -1.0f;
    v->on = 1;
}

/* The mod matrix on a hit that sounds. The strings and the wall keep their pitch, as with the pitch envelope. A step (LFO Square) is
   rounded over a few blocks. goat_note gives a target at 0 a trace of it, so that its part of the voice runs. */
void goat_move(struct goat_voice *v, const float *m, int now)
{
    struct goat_drum *d = &v->d;
    for (int i = 0; i < GM_LIVE; i++) {
        float x = v->mod[i], y = now ? m[i] : x + (m[i] - x) * .3f;
        if (g_abs(m[i] - y) < 1e-4f)
            y = m[i];
        if (y == x)
            continue;
        v->mod[i] = y;
        if (i == GM_TUNE) {
            v->bend = y * 4.5443942f;                   /* 30 .. 700 Hz */
            if (v->bend == 0.0f)
                v->bend = 1e-6f;                        /* the tones have to be set back */
        } else if (i == GM_FM) {
            v->i1 = g_lim(d->fm + y, 0.0f, 1.0f) * v->is;
        } else if (i == GM_MFOLD) {
            d->mfold = g_lim(v->mf0 + y, 0.0f, 1.0f);
            v->mg = .4f + 2.6f * d->mfold * g_sqrt(d->mfold);
            v->mn = 2.1f / g_pow(v->mg, .6f);
            v->gfm = 1.0f + g_min(1.0f, d->mfold * 4.0f);
        } else {
            v->suA = v->suK * g_lim(d->sub + y, 0.0f, 1.0f);
        }
    }
}

/* the pitch envelope at x time constants, 1 .. 0. Slope 0: exponential. To -1: bends into a straight line that is down at 1.58; every
   one of them has 37 % left at x = 1. To 1: more and more of the drop (.8) goes six times as fast, the rest as at 0 */
static float falling(float x, float slope)
{
    if (slope > 0.0f)
        return .8f * slope * g_exp(-6.0f * x) + (1.0f - .8f * slope) * g_exp(-x);
    if (slope > -.01f)
        return g_exp(-x);
    return g_pow(g_max(0.0f, 1.0f + (g_exp(slope) - 1.0f) * x), -1.0f / slope);
}

/* what only changes every 32 samples */
static float control(struct goat_voice *v)
{
    const struct goat_drum *d = &v->d;
    const struct goat_stroke *s = &v->s;
    struct goat_tone *t = v->t;
    const float at = (float)v->p * ISR;
    (void)s;
    if (v->sf) {
        float q = g_min(1.0f, at / .18f), m = q * q * (3.0f - 2.0f * q), x[4];
        for (int i = 0; i < 4; i++)
            x[i] = v->f0[i] + (v->f1[i] - v->f0[i]) * m;
        for (int i = 0; i < 4; i++) {
            float pl = g_fp[i] * (1.0f + .32f * d->fpath * x[i]), z0 = -pl * 5.0f, n0 = 1.0f + z0 * z0;
            v->PFs[i * 3] = pl;
            v->PFs[i * 3 + 1] = 6.0f * d->sfold * g_max(0.0f, 1.0f - d->fpath * (.5f - .5f * x[(i + 2) & 3]));
            v->PFs[i * 3 + 2] = z0 / (n0 * n0);
        }
    }
    if (d->fbk > 0) {
        float q = at / d->shkt, q2 = q * q;
        v->hold = 1.0f / (1.0f + q2 * q2 * q2);
    }
    float mu = v->mute * g_min(1.0f, at / .004f), fm = 1.0f;
    if (v->hiOn)
        v->hdk = g_exp(-2.0f * (v->hT + mu) * ISR);
    if (v->suOn)
        v->suD = g_exp(-(v->suS + mu) * ISR);
    float em = g_exp(-mu * ISR);
    if (v->gl != 0.0f || v->bend != 0.0f) {             /* above four octaves up the operators' phases would run over */
        fm = g_exp2(g_lim(v->gl * falling(at / v->gt, d->gsl) * (1.0f / 12.0f) + v->bend, -5.0f, 4.0f));
        for (int k = 0; k < v->M; k++) {
            float om = v->w[k] * fm * ISR, sn, c, r = v->rb[k] * em;
            if (om < 2.9f) {
                if (r == 0.0f)
                    r = g_exp(-(v->sg[k] + mu) * ISR);  /* it was too high when the hit began */
                g_sincos(om, &sn, &c);
                t[k].c = r * c;
                t[k].s = r * sn;
            } else {
                t[k].c = t[k].s = 0.0f;
            }
        }
    } else if (em != v->em) {
        for (int k = 0; k < v->M; k++) {
            float r = v->rb[k] * em;
            t[k].c = r * v->c0[k];
            t[k].s = r * v->s0[k];
        }
    }
    if (v->em < 0.0f)
        for (int k = v->M; k < v->N; k++) {
            t[k].c = v->rb[k] * v->c0[k];
            t[k].s = v->rb[k] * v->s0[k];
        }
    v->em = em;
    return fm;
}

static void chunk(struct goat_voice *v, float *out, int n)
{
    const struct goat_drum *d = &v->d;
    const float fm = control(v);
    struct goat_tone *const t = v->t;
    const int M = v->M, N = v->N, B = v->B, sf = v->sf, opOn = v->opOn, hiOn = v->hiOn, suOn = v->suOn, ntOn = v->ntOn, ctOn = v->ctOn,
              buzz = d->buzz > 0, tn = v->tn;
    const float exl = v->s.exl, wp1 = G_2PI * v->fs * fm * ISR, wp2 = G_2PI * v->fb * fm * ISR, wp3 = G_2PI * d->cfreq * ISR,
                wsh = G_2PI * d->shkr * ISR, wex = G_2PI / (float)tn, foldn = 1.0f / (1.0f + 2.0f * d->fold), foldx = g_min(1.0f, d->fold * 1.5f),
                mix = g_min(1.0f, d->mfold * 4.0f);
    float lpg_ug = 0.0f, lpg_gg = 0.0f, lpg_a1 = 1.0f;
    for (int j = 0, i = v->p; j < n; j++, i++) {
        const float fi = (float)i;
        float x = 0, dir = 0;
        /* the hit */
        if (ctOn) {
            if (fi < .06f * SR) {
                float y0 = 0, F = 0, in = 1.0f / (float)v->ctN;
                for (int k = 0; k < M; k++)
                    y0 += t[k].g * t[k].re;
                for (int q = 0; q < v->ctN; q++) {
                    float cc = v->ctX - y0, f = 0;
                    if (cc > 0)
                        f = g_max(0.0f, v->ctK * (v->ctA < 2.0f ? cc * g_sqrt(cc) : cc * cc * g_sqrt(cc)) * (1.0f + v->ctMu * v->ctV));
                    v->ctV += (-f / v->ctM - v->ctW2 * v->ctX) * in;
                    v->ctX += v->ctV * in;
                    F += f * in;
                }
                x = F;
            }
        } else if (v->ex.kind) {
            if (v->ex.i < v->ex.n)
                x = ex_next(&v->ex);
        } else if (i < tn) {
            x = v->amp * (1.0f - gm_fast_cos(wex * (fi + .5f)));
        }
        x *= exl;
        if (v->exOn) {
            v->exs += (x - v->exs) * v->exk;
            x = v->exs;
        }
        if (ntOn && v->nv > 1e-7f) {
            float u = noise(&v->nr) * v->nv * g_min(1.0f, fi * v->nta), k2 = v->nzOn ? v->nzk : 1.0f;
            v->nf1 += (u - v->nf1) * k2;
            v->nf2 += (v->nf1 - v->nf2) * k2;
            x += v->nf2;
            v->nv *= v->nte;
        }
        if (v->ne > 1e-5f) {
            float q = noise(&v->rng);
            dir = (q - v->last) * v->ne;
            v->last = q;
            if (v->nzOn) {
                v->nzs += (dir - v->nzs) * v->nzk;
                dir = v->nzs;
            }
            x += dir * .05f;
            v->ne *= v->ntau;
        }
        float hs = 0;
        if (hiOn) {
            v->hPr += (x * x - v->hPr) * v->hkr;
            v->hP = v->hP * v->hdk + v->hPr;
            float u = noise(&v->hr0), q = v->hK * (u - 2.0f * v->hx1 + v->hx2) + v->hB1 * v->hy1 - v->hB2 * v->hy2;
            v->hx2 = v->hx1;
            v->hx1 = u;
            v->hy2 = v->hy1;
            v->hy1 = q;
            v->hl += (q - v->hl) * v->hkl;
            hs = v->hl * g_sqrt(v->hP) * v->hG;
        }
        /* skin, air and wall */
        float y = 0, cl = 0, l0 = 0, l1 = 0;
        const float xf = x + v->fp, bp = v->bp;
        struct goat_tone *a = t, *e = t + M;
        if (!sf && !opOn) {
            for (; a < e; a++) {
                float c = a->c, s = a->s, g = a->g, o = a->o, re = a->re, im = a->im, u = c * re - s * im + xf * g;
                a->im = s * re + c * im;
                a->re = u;
                y += u * o;
            }
        } else {
            for (int k = 0; a < e; a++, k++) {
                float c = a->c, s = a->s, o = a->o, re = a->re, im = a->im, u = c * re - s * im + xf * a->g, ik = s * re + c * im, q = u * o;
                a->im = ik;
                a->re = u;
                y += q;
                if (sf && (k == 0 || k == B)) {
                    l0 += q;
                    l1 += ik * o;
                }
                if (opOn) {
                    v->RR[v->bk[k]] += q;
                    v->II[v->bk[k]] += ik * o;
                }
            }
        }
        for (e = t + N; a < e; a++) {
            float re = a->re, im = a->im, u = a->c * re - a->s * im + x * a->g + bp;
            a->im = a->s * re + a->c * im;
            a->re = u;
            cl += u * a->o;
        }
        if (v->sk > 0) {
            float l = 1.0f / (1.0f + v->sk * y * y);
            for (a = t, e = t + M; a < e; a++) {
                a->re *= l;
                a->im *= l;
            }
            y *= 1.0f + .6f * d->sat;
        }
        float ym = y;
        const float rise = g_min(1.0f, fi * v->at);
        /* operators: strings and wall bend the skin's phase */
        if (opOn) {
            float s1 = gm_fast_sin(v->p1) * v->e1 * rise, f1 = v->i1 * s1, g1 = v->dry + v->amD * s1, sh, ch, s2, c2;
            if (v->i3 > 0)
                f1 += v->i3 * gm_fast_sin(v->p3) * v->e3 * rise;
            gm_fast_sincos(f1 * .5f, &sh, &ch);
            s2 = 2.0f * sh * ch;
            c2 = 1.0f - 2.0f * sh * sh;
            ym = v->RR[0] + v->RR[1] * g1 + (v->RR[2] * ch - v->II[2] * sh) + (v->RR[3] * ch - v->II[3] * sh) * g1 +
                 (v->RR[4] * c2 - v->II[4] * s2) + (v->RR[5] * c2 - v->II[5] * s2) * g1;
            for (int q = 0; q < 6; q++)
                v->RR[q] = v->II[q] = 0;
            if (sf)
                l0 = (l0 * c2 - l1 * s2) * g1;
            if (d->sat > 0)
                ym *= 1.0f + .6f * d->sat;
            v->e1 *= v->e1d;
            v->e3 *= v->e3d;
        }
        if (sf) {                                       /* soft fold: four dents in the lowest tone's wave */
            float A = g_sqrt(l0 * l0 + l1 * l1) + 1e-9f, u = l0 / A, qq = 0;
            for (int q = 0; q < 12; q += 3) {
                float z = (u - v->PFs[q]) * 5.0f, m = 1.0f + z * z;
                qq -= v->PFs[q + 1] * .2f * (z / (m * m) - v->PFs[q + 2]);
            }
            float q = qq * A * g_min(1.4f, g_pow(A / v->f0r, .4f));
            v->hd += (q - v->hd) * .003f;
            ym += q - v->hd;
        }
        if (opOn) {
            v->p1 += wp1;
            v->p3 += wp3;
            if (v->p1 > G_2PI) v->p1 -= G_2PI;
            if (v->p3 > G_2PI) v->p3 -= G_2PI;
        }
        /* the two strings */
        float bz = 0;
        if (buzz) {
            float jo = i < v->jn ? v->jg * (.5f - .5f * gm_fast_cos(G_2PI * fi / (float)v->jn)) : 0.0f;
            const int WL = v->WL;
            v->W[v->wp] = y - v->dp;
            for (int h = 0; h < 2; h++) {
                float *D = v->dl[h], L = v->dn[h];
                int Z = v->Z[h], at = v->wr[h], q = (int)L, ia = at - q, ib;
                if (ia < 0) ia += Z;
                ib = ia ? ia - 1 : Z - 1;
                float aa = D[ia], vv = aa + (D[ib] - aa) * (L - (float)q);
                float uu = (vv + (v->lx[h] - vv) * .25f) * (v->lg[h] + (v->lh[h] - v->lg[h]) * v->hold);
                float wt = (float)(h + 1) * d->sdly * SR;
                int wq = (int)wt, ja = v->wp - wq, jb;
                if (ja < 0) ja += WL;
                jb = ja ? ja - 1 : WL - 1;
                float w0 = v->W[ja], dr = w0 + (v->W[jb] - w0) * (wt - (float)wq);
                v->lx[h] = vv;
                D[at] = uu + dr * .4f + jo;
                if (v->I2 > 0) {
                    float of = L + L * v->I2 / G_2PI * (1.0f + gm_fast_sin(v->p2) * v->e2);
                    int oq = (int)of, oa = at - oq, ob;
                    if (oa < 0) oa += Z;
                    if (oa < 0) oa = 0;
                    ob = oa ? oa - 1 : Z - 1;
                    bz += D[oa] + (D[ob] - D[oa]) * (of - (float)oq);
                } else {
                    bz += vv;
                }
                v->wr[h] = at + 1 == Z ? 0 : at + 1;
            }
            v->wp = v->wp + 1 == WL ? 0 : v->wp + 1;
            if (v->I2 > 0) {
                v->p2 += wp2;
                if (v->p2 > G_2PI) v->p2 -= G_2PI;
                v->e2 *= v->e2d;
            }
            if (v->hb > 0) {
                v->h1 += (bz - v->h1) * v->hc;
                v->h2 += (v->h1 - v->h2) * v->hc;
                float z = g_min(1.0f, fi / v->hr), en = z * z * (3.0f - 2.0f * z);
                if (fi > v->hr)
                    en *= g_exp(-3.0f * (fi - v->hr) / (d->shkt * SR));
                bz += (v->h2 * 1.4f * en - bz) * v->hb;
            }
            if (d->cont > 0) {                          /* Contact: the strings lie on the skin and rattle */
                float F = 0;
                for (int h = 0; h < 2; h++) {
                    float st = v->cw * (1.0f - .27f * (float)h), z = y - v->rh[h],
                          f = z > 0 ? g_max(0.0f, st * st * z - .35f * st * v->rv[h] + .35f * st * (y - v->yo)) : 0.0f;
                    v->rv[h] += f - v->RT[h] - v->RK[h] * v->rh[h];
                    v->rh[h] += v->rv[h];
                    if (v->rh[h] < y - .5f)
                        v->rh[h] = y - .5f;
                    F += f / (st * st);
                }
                v->yo = y;
                v->rl += (F - v->rl) * .03f;
                bz = bz * (1.0f - .7f * d->cont) + (F - v->rl) * v->ctg;
            }
            float q = (bz * v->drive + 1.0f) * .25f, f = 4.0f * g_abs(q - g_floor(q + .5f)) - 1.0f;
            if (d->shake > 0) {
                v->shp += wsh;
                if (v->shp > G_2PI) v->shp -= G_2PI;
                bz *= 1.0f - d->shake * (.5f - .5f * gm_fast_cos(v->shp));
            }
            bz = (bz + (-f * foldn - bz) * foldx) * d->buzz;
        }
        v->dp += (y - v->dp) * .02f;
        if (v->fc > 0) {
            v->ft *= v->fd;
            v->fp = bz / g_sqrt(1.0f + bz * bz) * v->fc * v->ft;
        }
        v->bp = bz * d->cbuzz * .07f;
        float mx = ym + cl + bz;
        if (suOn) {
            mx += v->suA * v->suE * gm_fast_sin(v->suP) * g_min(1.0f, fi * (1.0f / (.0015f * SR)));
            v->suP += v->suW * fm;
            if (v->suP > G_2PI) v->suP -= G_2PI;
            v->suE *= v->suD;
        }
        if (d->mfold > 0) {
            float f;
            if (v->m259) {
                float vv = 6.0f * g_tanh((.6f * v->mg * mx + v->mf_off) / 6.0f), F = b259_area(vv), h = vv - v->mf_v0,
                      yy = g_abs(h) < 1e-3f ? b259((vv + v->mf_v0) * .5f) : (F - v->mf_F0) / h;
                v->mf_v0 = vv;
                v->mf_F0 = F;
                if (v->mf_off > 0) {
                    v->mf_dc += (yy - v->mf_dc) * v->mf_r;
                    f = (yy - v->mf_dc) * v->mf_sg;
                } else {
                    f = yy * v->mf_sg;
                }
            } else {
                float q = (mx * v->mg + v->mso + 1.0f) * .25f;
                f = 1.0f - 4.0f * g_abs(q - g_floor(q + .5f));
                if (v->mso > 0) {
                    v->mdc += (f - v->mdc) * v->mk0;
                    f -= v->mdc;
                }
            }
            mx += (f * v->mn - mx) * mix;
        }
        float xin = (mx * .3f + dir * .1f) * v->gfm + hs, z = xin * .7f;     /* no filter: as with the gate held open */
        if (v->lpg) {
            /* the low pass gate: up in 0.5 to 3 ms, then a fast and a slow fall; level and brightness go together */
            float q2 = v->lv * v->lv;
            if (v->lon) {
                v->lv += v->lup;
                if (v->lv >= v->lpk) {
                    v->lv = v->lpk;
                    v->lon = 0;
                }
            } else {
                v->lv -= v->lv * (v->lS + (1.0f - q2 * q2) * (v->lL - v->lS)) * ISR;
            }
            if (v->lon || (j & 1) == 0) {
                q2 = v->lv * v->lv;
                float open = .003f + .3f * q2 * q2;
                lpg_ug = v->ga < 1.0f ? g_pow(v->lv, v->ga) : v->lv;
                if (v->lfb > 0.0f) {
                    if (v->lfb < 1.0f)
                        open = g_pow(open, v->lfb) * v->lc303;
                    float ang = G_PI * g_min(.45f, open), sn, cs;
                    gm_fast_sincos(ang, &sn, &cs);
                    lpg_gg = sn / cs;
                    lpg_a1 = 1.0f / (1.0f + lpg_gg * (lpg_gg + v->lk));
                }
            }
            float u = xin * lpg_ug;
            if (v->lfb == 0.0f) {
                z = u * .7f;
            } else {
                float v3 = u - v->li2, bb = lpg_a1 * (v->li1 + lpg_gg * v3), l = v->li2 + lpg_gg * bb;
                v->li1 = 2.0f * bb - v->li1;
                v->li2 = 2.0f * l - v->li2;
                z = l * .7f;
            }
        }
        out[j] = z / g_sqrt(1.0f + z * z);
    }
    v->p += n;
}

void goat_run(struct goat_voice *v, float *out, int n)
{
    while (n > 0) {
        int m = v->on ? BLOCK - (v->p & (BLOCK - 1)) : 0;
        if (v->on && m > v->len - v->p)
            m = v->len - v->p;
        if (m <= 0) {
            v->on = 0;
            for (int i = 0; i < n; i++)
                out[i] = 0;
            return;
        }
        if (m > n)
            m = n;
        chunk(v, out, m);
        out += m;
        n -= m;
    }
}

/* the picture: the tones of one stroke at the reference force, hz and level (all on one scale), kind 0 skin and air, 1 wall, 2 strings,
   3 the sine below. Gives how many, at most GOAT_TONES + 6 */
int goat_tones(const struct goat_drum *dd, const struct goat_stroke *ss, struct goat_mark *out)
{
    struct goat_drum dr;
    struct goat_tone t[GOAT_TONES];
    float w[GOAT_TONES], sg[GOAT_TONES], top = 0;
    for (unsigned i = 0; i < GOAT_DN; i++)
        ((volatile float *)&dr)[i] = ((const float *)dd)[i];
    sized(&dr);
    float hard = g_lim(ss->hard, 0.0f, 1.0f), T = .006f * g_pow(.04f, hard), fb = base_pitch(&dr);
    int M = tones(&dr, ss, hard, t, w, sg), n = 0;
    for (int k = 0; k < M + 3; k++, n++) {
        out[n].hz = w[k] * (1.0f / G_2PI);
        out[n].level = g_abs(t[k].g * t[k].o * hann(out[n].hz * T));
        out[n].kind = k >= M;
        top = g_max(top, out[n].level);
    }
    if (dr.buzz > 0)                                    /* how loud the strings are depends on the skin that drives them: drawn by their fader */
        for (int h = 0; h < 2; h++, n++) {
            out[n].hz = g_min(3000.0f, g_max(30.0f, fb * dr.ratio)) * g_exp2((h ? .5f : -.5f) * dr.sdet * (1.0f / 1200.0f));
            out[n].level = top * dr.buzz;
            out[n].kind = 2;
        }
    if (dr.sub > 0) {
        out[n].hz = g_min(1000.0f, g_max(18.0f, fb * g_exp2(dr.sbt / 12.0f)));
        out[n].level = 3.0f / 2.2f * dr.sub * g_max(0.0f, gain_at(0, ss->pos) / N0);
        out[n++].kind = 3;
    }
    return n;
}
