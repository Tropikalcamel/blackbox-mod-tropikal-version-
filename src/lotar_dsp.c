/*
 * Lotar DSP (lotar.h), Bank 2, audio task, 48 kHz.
 * Faithful C port of lotar-v10.html (renderPlay, bodyModes, softFold, FM, Hertz contact hand,
 * metal rings/bell rattle, antiderivative drive, notch, high cut) + Option A live Strum.
 * Zero libm, zero .data/.bss, no calls to Bank 1.
 */
#include "lotar.h"
#include "pm.h"
#include "goat_math.h"

#pragma GCC optimize("O2", "no-tree-loop-distribute-patterns", "no-math-errno", "no-trapping-math")

static inline float l_fast_sin(float x)
{
    float u = x * (1024.0f / G_2PI);
    int i = (int)g_floor(u);
    float f = u - (float)i;
    unsigned k = (unsigned)i & 1023u;
    return pm_sin_tab[k] + (pm_sin_tab[k + 1u] - pm_sin_tab[k]) * f;
}

#define SR  48000.0f
#define ISR (1.0f / 48000.0f)

static const float l_modes[LOTAR_MODES] = {
    1.0000000f, 1.5933392f, 2.1355439f, 2.2954138f, 2.6530607f, 2.9172915f,
    3.1554579f, 3.5001393f, 3.5984789f, 3.6474429f, 4.0589231f, 4.1317307f
};
static const float l_modes_g[LOTAR_MODES] = {
    1.0f, 0.571781515f, 0.402336835f, 0.368949405f, 0.31010115f, 0.276709588f,
    0.251840244f, 0.222380962f, 0.215108339f, 0.211647819f, 0.186168848f, 0.182239112f
};
static const float l_modes_t[LOTAR_MODES] = {
    1.0f, 0.721745744f, 0.587954945f, 0.558981337f, 0.505099536f, 0.472622204f,
    0.447359152f, 0.416044964f, 0.408053143f, 0.404210926f, 0.375070082f, 0.370431231f
};
#define L_MODES_ES 2.06947674f

static const float l_bodym[3][3][LOTAR_MODES] = {
    {{306.2434f, 426.3816f, 523.6266f, 637.8137f, 855.5764f, 992.2005f, 1098.8633f, 1226.9228f, 1545.9505f, 1704.7763f, 1839.1631f, 1983.8325f},
     {1.0f, .2926f, .5547f, .3596f, .0412f, .2832f, .1821f, .0787f, .8982f, .105f, .0372f, .1285f},
     {.2361f, .179f, .0844f, .1652f, .0838f, .0555f, .067f, .0545f, .0462f, .0554f, .0528f, .079f}},
    {{316.5115f, 548.5984f, 682.9276f, 764.0882f, 1145.7952f, 1280.069f, 1524.563f, 1677.1466f, 2083.9008f, 2285.7838f, 2452.2267f, 2779.2741f},
     {.9996f, .7982f, .2001f, .2805f, .0428f, .08f, .2867f, .1627f, 1.0f, .3099f, .0975f, .024f},
     {.2107f, .0623f, .0975f, .1368f, .0778f, .0259f, .0546f, .0605f, .0616f, .0614f, .0606f, .0309f}},
    {{380.9107f, 615.8628f, 933.8557f, 1128.7698f, 1231.3535f, 1404.9481f, 1764.6412f, 2095.5865f, 2451.2205f, 2566.4356f, 2781.4671f, 2946.7574f},
     {1.0f, .4375f, .1106f, .0259f, .0108f, .0224f, .2452f, .188f, .0296f, .0582f, .007f, .0132f},
     {.1937f, .0761f, .1975f, .0195f, .0431f, .0638f, .0743f, .0598f, .0826f, .0819f, .0429f, .0361f}}
};

static const float l_bellf[LOTAR_BELL] = {
    490.25f, 493.646f, 924.838f, 927.779f, 1181.21f, 1186.94f,
    1348.84f, 1349.5f, 1560.33f, 1635.97f, 1706.73f, 1712.89f
};
static const float l_bellg[LOTAR_BELL] = {
    .691911f, .622333f, .548651f, .463306f, .826946f, .749513f,
    .2242f, .642678f, .760442f, .326054f, .276463f, .359344f
};

static const float l_fp[4] = {.33f, .72f, -.33f, -.72f};
/* {m, tc, a, e} for Palm, Fingertip, Hard stick, Soft mallet, Knuckle */
static const float l_hands[5][4] = {
    {1.0f, 1.0f, 1.5f, .6f}, {.25f, .6f, 1.5f, .5f}, {.15f, .25f, 1.5f, .85f},
    {.6f, 1.8f, 2.5f, .4f}, {.4f, .4f, 1.5f, .7f}
};
static const uint8_t l_tun[2][4] = {{45, 50, 55, 60}, {48, 53, 58, 63}};

static inline float l_noise(uint32_t *r)
{
    uint32_t x = *r;
    if (!x)
        x = 1u;
    x ^= x << 13;
    x ^= x >> 17;
    x ^= x << 5;
    *r = x;
    return (float)(int32_t)x * (1.0f / 2147483648.0f);
}

static inline float l_u01(uint32_t *r) { return l_noise(r) * 0.5f + 0.5f; }
static inline float l_ss(float x) { x = g_lim(x, 0.0f, 1.0f); return x * x * (3.0f - 2.0f * x); }

static float str_freq(const struct lotar_params *p, int i)
{
    int t = p->tun >= 0.5f ? 1 : 0;
    float m = (float)l_tun[t][i & 3] + p->off[i & 3] * p->ear * 0.01f;
    return 440.0f * g_exp2((m - 69.0f) * (1.0f / 12.0f));
}

static void fold_pts(float sfold, float fpath, const float v[4], float out[8], float c0[4])
{
    for (int i = 0; i < 4; i++) {
        float p = l_fp[i] * (1.0f + 0.32f * fpath * v[i]);
        out[i * 2] = p;
        out[i * 2 + 1] = 6.0f * sfold * g_max(0.0f, 1.0f - fpath * (0.5f - 0.5f * v[(i + 2) & 3]));
        float z0 = -p * 5.0f, n0 = 1.0f + z0 * z0;
        c0[i] = z0 / (n0 * n0);
    }
}

static inline float soft_fold(float u, const float pf[8], const float pf0[4])
{
    float q = 0.0f;
    for (int i = 0; i < 4; i++) {
        float p = pf[i * 2], a = pf[i * 2 + 1];
        float z = (u - p) * 5.0f, n = 1.0f + z * z;
        q -= a * 0.2f * (z / (n * n) - pf0[i]);
    }
    return q;
}

static float bend_max(float f, float r)
{
    return g_lim((2500.0f - f) / (r * f + 1e-6f) - 1.0f, 0.0f, 5.0f);
}

static float lc_fn(float x)
{
    x = g_abs(x);
    return x + g_log(1.0f + g_exp(-2.0f * x)) - 0.6931471806f;
}

/* Compute body modal ratios, gains, and decay ratios (Skin or Measured) */
static void body_modes(const struct lotar_params *p, float z[LOTAR_MODES], float g[LOTAR_MODES], float t[LOTAR_MODES])
{
    float h = 1.0f + 0.25f * p->bh;
    if (p->bt < 0.5f) {
        if (h == 1.0f) {
            for (int i = 0; i < LOTAR_MODES; i++) {
                z[i] = l_modes[i];
                g[i] = l_modes_g[i];
                t[i] = l_modes_t[i];
            }
            return;
        }
        for (int i = 0; i < LOTAR_MODES; i++) {
            z[i] = g_pow(l_modes[i], h);
            g[i] = g_pow(z[i], -1.2f);
            t[i] = g_pow(z[i], -0.7f);
        }
        return;
    }
    float x = g_lim(p->bsh, 0.0f, 2.0f);
    int a = x < 1.0f ? 0 : 1;
    float u = x - (float)a;
    float f0 = l_bodym[a][0][0] + (l_bodym[a + 1][0][0] - l_bodym[a][0][0]) * u;
    float t0 = l_bodym[a][2][0] + (l_bodym[a + 1][2][0] - l_bodym[a][2][0]) * u;
    float em = 0.0f;
    for (int i = 0; i < LOTAR_MODES; i++) {
        float fi = l_bodym[a][0][i] + (l_bodym[a + 1][0][i] - l_bodym[a][0][i]) * u;
        float gi = l_bodym[a][1][i] + (l_bodym[a + 1][1][i] - l_bodym[a][1][i]) * u;
        float ti = l_bodym[a][2][i] + (l_bodym[a + 1][2][i] - l_bodym[a][2][i]) * u;
        z[i] = h == 1.0f ? (fi / f0) : g_pow(fi / f0, h);
        g[i] = gi;
        t[i] = ti / t0;
        em += gi * gi;
    }
    float k = 1.6f * g_sqrt(L_MODES_ES / (em + 1e-9f));
    for (int i = 0; i < LOTAR_MODES; i++)
        g[i] *= k;
}

static void str_init(struct lotar_str *T, const struct lotar_params *p, float f, float t60, float damp)
{
    f = g_lim(f, 45.0f, 2400.0f);
    float N = SR / f;
    float a = g_lim(0.12f + 0.62f * (1.0f - p->bright) + damp, 0.05f, 0.85f);
    float w0 = G_2PI * f * ISR;
    float Z = g_max(2.0f, N - g_atan2(a * g_sin(w0), 1.0f - a * g_cos(w0)) / w0);
    float sh = g_lim(p->sh, 0.0f, 1.0f);
    float cs = 0.0f;
    if (sh > 0.0f) {
        cs = g_lim(-(1.0f - 3.0f * g_pow(16.0f / 3.0f, 1.0f - sh) * w0), -0.999f, -0.05f);
        float s, c;
        g_sincos(w0, &s, &c);
        float ph = g_atan2(-s, cs + c) - g_atan2(-cs * s, 1.0f + cs * c);
        Z = g_max(2.0f, Z - 4.0f * (-ph / w0));
    }
    int L = (int)g_ceil(Z * 1.05f) + 3;
    if (L > LOTAR_DL)
        L = LOTAR_DL;
    T->f = f;
    T->N = N;
    T->a = a;
    T->Z = Z;
    T->zi = (int)g_ceil(Z);
    T->zf = (float)T->zi - Z;
    T->L = L;
    T->g = g_exp(-6.91f / (t60 * f));
    T->w0 = w0;
    T->cs = cs;
    T->wp = 0;
    T->hit = 0;
    T->n = 0;
    T->d = 0;
    T->dn = 1;
    T->sv = T->sp = T->ph = T->pm = T->en = T->dp = T->v = T->nzA = T->en_sq = 0.0f;
    T->pk = 1e-6f;
    float fm = p->ca * g_min(1.0f, 2.0f * p->cb);
    T->I = fm * bend_max(f, p->fmr);
    for (int j = 0; j < 4; j++)
        T->ax[j] = T->ay[j] = 0.0f;
    T->ex_i = T->ex_len = T->ex_total = 0;
    for (int i = 0; i < L; i++)
        T->dl[i] = 0.0f;
}

static float str_ex_step(struct lotar_str *T, const struct lotar_params *p);

/* Arm sample-by-sample exciter on string T (exact RMS energy match to lotar-v10.html) */
static void str_excite(struct lotar_str *T, const struct lotar_params *p, float vel, uint32_t seed, float pick, float hard, const struct goat_pulse *pu)
{
    int kind = (int)g_lim(g_round(p->exc), 0.0f, 5.0f);
    int N = (int)g_ceil(T->N);
    int pk = (int)g_round(T->N * pick);
    if (pk < 1) pk = 1;
    if (pk >= LOTAR_EXCB) pk = LOTAR_EXCB - 1;
    uint32_t rng0 = seed ? seed : 1u;
    T->ex_kind = kind;
    T->ex_i = 0;
    T->ex_pk = pk;
    T->ex_cbw = 0;
    T->ex_rng = rng0;
    T->ex_lp = T->ex_q = T->ex_p1 = T->ex_p2 = T->ex_p3 = 0.0f;
    T->ex_pcm = (pu && pu->d && pu->n > 8) ? pu->d : 0;
    T->ex_pcm_n = T->ex_pcm ? pu->n : 0;
    T->ex_pcm_rate = (T->ex_pcm && pu->rate > 1000.0f) ? (pu->rate * ISR) : 1.0f;
    for (int i = 0; i < pk; i++)
        T->ex_cb[i] = 0.0f;

    float exl = g_lim(p->exl, 0.0f, 1.0f);
    if (kind == 0) { /* Plectrum */
        float fc = 900.0f + 9000.0f * hard * vel;
        T->ex_lpc = g_exp(-G_2PI * fc * ISR);
        T->ex_len = N;
        T->ex_gain = 2.4f * vel * exl;
    } else {
        if (kind == 1) { /* Finger */
            float fc = 250.0f + 1800.0f * hard * vel;
            T->ex_lpc = g_exp(-G_2PI * fc * ISR);
            T->ex_len = N;
        } else if (kind == 4) { /* Particles */
            int len = (int)g_round(SR * (0.05f + 0.35f * (1.0f - hard)));
            T->ex_len = len > 16 ? len : 16;
            T->ex_lpc = g_exp(-G_2PI * (1500.0f + 6000.0f * hard) * ISR);
        } else if (kind == 5) { /* Sample (Own WAV if smp==3 & loaded, else built-in Tap / Click / Breath) */
            float mult = g_exp2(g_lim(p->sspeed, -24.0f, 24.0f) * (1.0f / 12.0f));
            if (p->skey >= 0.5f) {
                float fr = str_freq(p, 0);
                if (fr > 20.0f) mult *= (SR / T->N) / fr;
            }
            int use_own = ((int)g_round(p->smp) >= 3) && T->ex_pcm && T->ex_pcm_n > 8;
            if (use_own) {
                int src_n = T->ex_pcm_n;
                int sS = (int)g_lim(g_floor(g_lim(p->sstart, 0.0f, 0.95f) * (float)src_n), 0.0f, (float)(src_n - 2));
                float br = (pu && pu->rate > 1000.0f) ? pu->rate : SR;
                int sN = (int)g_round(g_lim(p->slen, 2.0f, 4000.0f) * 0.001f * br);
                if (sN > src_n - 1 - sS) sN = src_n - 1 - sS;
                if (sN < 8) sN = 8;
                T->ex_pcm = pu->d + sS;
                T->ex_pcm_n = sN;
                T->ex_pcm_rate = (br * ISR) * mult;
                int len = (int)g_ceil((float)(sN - 1) / g_max(T->ex_pcm_rate, 0.05f));
                if (len > 19200) len = 19200;
                T->ex_len = len > 8 ? len : 8;
            } else {
                T->ex_pcm = 0;
                T->ex_pcm_n = 0;
                T->ex_pcm_rate = mult;
                int len = (int)g_round(g_lim(p->slen, 2.0f, 4000.0f) * 0.001f * SR / g_max(mult, 0.25f));
                if (len > 19200) len = 19200;
                T->ex_len = len > 8 ? len : 8;
            }
            float fc = g_min(200.0f * g_pow(60.0f, hard), 0.45f * SR);
            T->ex_lpc = 1.0f - g_exp(-G_2PI * fc * ISR);
        } else { /* 2=Thumb slap, 3=Hammer */
            float base = (kind == 3) ? 0.0045f : 0.007f;
            int len = (int)g_round(SR * base * g_pow(0.1f, hard * (0.6f + 0.4f * vel)));
            T->ex_len = len < 3 ? 3 : len;
        }
        /* Precompute zero-drift LUT phase step for Finger (1), Thumb (2), Hammer (3) Hann window */
        float ex_u0 = 256.0f;
        if (kind == 1 || kind == 2 || kind == 3) {
            float step = 1024.0f / (float)T->ex_len;
            ex_u0 = 256.0f + 0.5f * step; /* +256 = +pi/2 so sin(u) == cos(2*pi*(i+0.5)/len) */
            T->ex_cw = step;
            T->ex_c0 = ex_u0;
            T->ex_c1 = 0.0f;
        }
        /* Exact RMS energy normalization matching lotar-v10.html exciter() (bounded scan for CPU safety) */
        T->ex_gain = 1.0f;
        int total = T->ex_len + pk;
        int scan = (kind == 4 && total > 2048) ? 2048 : (kind == 5 && total > 4800 ? 4800 : total);
        float s = 0.0f;
        for (int i = 0; i < scan; i++) {
            float y = str_ex_step(T, p);
            s += y * y;
        }
        if (scan < total && kind == 4) {
            /* Particles density decays as (1 - i/T)^2: integral from 0..u is 1 - (1 - u)^3 */
            float rem = 1.0f - (float)scan / (float)total;
            float frac = 1.0f - rem * rem * rem;
            s /= (frac > 0.05f ? frac : 0.05f);
        }
        T->ex_i = 0;
        T->ex_cbw = 0;
        T->ex_rng = rng0;
        T->ex_lp = T->ex_q = T->ex_p1 = T->ex_p2 = T->ex_p3 = 0.0f;
        T->ex_c0 = ex_u0;
        for (int i = 0; i < pk; i++)
            T->ex_cb[i] = 0.0f;
        if (kind == 5 && p->splay >= 0.5f) {
            T->ex_gain = vel * exl * g_sqrt(0.0025f * (float)scan / (s + 1e-9f));
        } else {
            float target = (kind == 4) ? 0.35f : 0.16f;
            T->ex_gain = vel * exl * g_sqrt(target * T->N / (s + 1e-9f));
        }
    }

    if (p->nzl > 0.0f)
        T->nzA = vel * p->nzl * 0.2f;
    T->ex_total = (kind == 5 && p->splay >= 0.5f && T->ex_len > 8) ? 0x7fffffff : (kind == 0 ? T->ex_len : (T->ex_len + pk));
    T->n = 0;
    T->v = vel;
    if (T->hit++) {
        T->dn = (int)g_ceil(T->Z);
        T->d = T->dn;
    }
}

static float str_ex_step(struct lotar_str *T, const struct lotar_params *p)
{
    int loop = (T->ex_kind == 5 && p->splay >= 0.5f && T->ex_len > 8);
    int i = T->ex_i;
    int total = (T->ex_kind == 0) ? T->ex_len : (T->ex_len + T->ex_pk);
    if (!loop && i >= total)
        return 0.0f;
    T->ex_i = loop ? ((i + 1 >= T->ex_len) ? 0 : i + 1) : (i + 1);
    float e = 0.0f;
    if (i < T->ex_len) {
        if (T->ex_kind == 0) {
            T->ex_lp = T->ex_lpc * T->ex_lp + (1.0f - T->ex_lpc) * l_noise(&T->ex_rng);
            e = T->ex_lp;
        } else if (T->ex_kind == 1) {
            T->ex_lp = T->ex_lpc * T->ex_lp + (1.0f - T->ex_lpc) * l_noise(&T->ex_rng);
            float u = T->ex_c0;
            T->ex_c0 = u + T->ex_cw;
            int ui = (int)u;
            unsigned k = (unsigned)ui & 1023u;
            float c = pm_sin_tab[k] + (pm_sin_tab[k + 1u] - pm_sin_tab[k]) * (u - (float)ui);
            e = T->ex_lp * (0.5f - 0.5f * c);
        } else if (T->ex_kind == 4) {
            float k = 1.0f - (float)i / (float)T->ex_len;
            if (l_u01(&T->ex_rng) < k * k * (900.0f * ISR) || i == 0) {
                float u = l_noise(&T->ex_rng);
                T->ex_q += (u < 0.0f ? -1.0f : 1.0f) * (0.4f + 0.6f * g_abs(l_noise(&T->ex_rng)));
            }
            e = T->ex_q * (1.0f - T->ex_lpc);
            T->ex_q *= T->ex_lpc;
        } else if (T->ex_kind == 5) {
            float raw;
            if (T->ex_pcm && T->ex_pcm_n > 1) {
                float q = (float)i * T->ex_pcm_rate;
                int qi = (int)q;
                if (qi < T->ex_pcm_n - 1) {
                    float u = q - (float)qi;
                    raw = ((float)T->ex_pcm[qi] * (1.0f - u) + (float)T->ex_pcm[qi + 1] * u) * (1.0f / 32768.0f);
                } else {
                    raw = 0.0f;
                }
            } else {
                int smp = (int)g_lim(g_round(p->smp), 0.0f, 2.0f);
                float t0 = g_lim(p->sstart, 0.0f, 0.95f) * (smp == 2 ? 2.5f : 0.12f);
                float t = t0 + (float)i * T->ex_pcm_rate * ISR, u = l_noise(&T->ex_rng);
                if (smp == 0) { /* Tap */
                    T->ex_p1 += (u - T->ex_p1) * 0.12f;
                    raw = T->ex_p1 * 3.0f * g_exp(-t * (1.0f / 0.006f)) + 0.7f * g_sin(G_2PI * 190.0f * t) * g_exp(-t * (1.0f / 0.018f));
                } else if (smp == 1) { /* Click */
                    raw = (g_sin(G_2PI * (1500.0f - 6000.0f * t) * t) * g_exp(-t * (1.0f / 0.007f)) + 0.5f * u * g_exp(-t * (1.0f / 0.0012f)))
                          * g_min(1.0f, t * (1.0f / 0.0003f));
                } else { /* Breath */
                    T->ex_p1 += (u - T->ex_p1) * 0.35f;
                    T->ex_p2 += (T->ex_p1 - T->ex_p2) * 0.04f;
                    T->ex_p3 += (l_noise(&T->ex_rng) - T->ex_p3) * 0.0006f;
                    raw = (T->ex_p1 - T->ex_p2) * (1.0f + 18.0f * T->ex_p3);
                }
            }
            /* Smooth 0.5 ms fade-in / 3 ms fade-out prevents clicks on sliced or looped edges */
            float fi_g = g_min(1.0f, (float)i * (1.0f / (0.0005f * SR)));
            float fo_g = g_min(1.0f, (float)(T->ex_len - i) * (1.0f / (0.003f * SR)));
            raw *= fi_g * fo_g;
            T->ex_lp += (raw - T->ex_lp) * T->ex_lpc;
            T->ex_q += (T->ex_lp - T->ex_q) * T->ex_lpc;
            e = T->ex_q;
        } else {
            float u = T->ex_c0;
            T->ex_c0 = u + T->ex_cw;
            int ui = (int)u;
            unsigned k = (unsigned)ui & 1023u;
            float c = pm_sin_tab[k] + (pm_sin_tab[k + 1u] - pm_sin_tab[k]) * (u - (float)ui);
            e = 0.5f - 0.5f * c;
        }
    }
    int w = T->ex_cbw;
    float delayed = T->ex_cb[w];
    T->ex_cb[w] = e;
    w++;
    if (w >= T->ex_pk)
        w = 0;
    T->ex_cbw = w;
    return (e - delayed) * T->ex_gain;
}

static float hann_spec(float x)
{
    if (g_abs(x - 1.0f) < 1e-3f) return 0.5f;
    if (x < 1e-6f) return 1.0f;
    float px = G_PI * x;
    return g_sin(px) / (px * (1.0f - x * x));
}

static void trigger_knock(struct lotar_voice *v, float vel, int odd)
{
    if (v->p.knock <= 0.0f)
        return;
    float u = l_u01(&v->kr);
    v->kn = 0;
    v->kv = g_pow(v->p.knock, 1.6f) * vel * (0.35f + 0.65f * u * u) * (odd ? 0.4f : 1.0f);
    if (v->p.ht >= 0.5f) {
        int ht = (int)g_lim(g_round(v->p.ht) - 1.0f, 0.0f, 4.0f);
        float tn = (float)v->kT, tc = tn * l_hands[ht][1], wg = v->p.kw, e0 = l_hands[ht][3];
        float G2 = 0.0f, tn0 = 0.0f, tc0 = 0.0f;
        for (int k = 0; k <= LOTAR_MODES; k++) {
            float gg = v->bgg[k];
            G2 += gg * gg;
            float fr = g_atan2(v->bsn[k], v->bc[k]) * (1.0f / G_2PI);
            if (fr < 0.0f) fr = -fr;
            float h1 = gg * hann_spec(fr * tn), h2 = gg * hann_spec(fr * tc);
            tn0 += h1 * h1;
            tc0 += h2 * h2;
        }
        float J = v->kv * 0.016f * tn * g_lim(g_sqrt(tn0 / (tc0 + 1e-12f)), 0.3f, 2.0f);
        v->ctA = l_hands[ht][2];
        v->ctM = tn / (3.0f * G2 + 1e-9f) * g_pow(10.0f, 2.0f * (wg - 0.5f)) * l_hands[ht][0];
        float v0 = J / (v->ctM * (1.0f + e0) * (1.0f + 0.4f * v->p.kb));
        float ht_c = (v->ctA > 2.0f) ? 2.701448f : 2.9432741f;
        float cm = g_max(tc * v0 / ht_c, 1e-4f);
        v->ctV = v0;
        v->ctX = 0.0f;
        v->ctK = (v->ctA + 1.0f) * 0.5f * v->ctM * v0 * v0 / g_pow(cm, v->ctA + 1.0f);
        v->ctMu = 0.75f * (1.0f - e0 * e0) / (v0 + 1e-6f);
        float denom = g_max(0.008f * SR, 4.0f * tc);
        v->ctW2 = v->p.kb * (G_PI / denom) * (G_PI / denom);
        int cn = (int)g_ceil(30.0f / (tc + 1e-6f));
        v->ctN = cn < 8 ? 8 : cn > 40 ? 40 : cn;
        v->ctOn = 1;
        v->ct0 = v->sample_i;
        v->kn = 1000000;
    }
    if (v->p.sn > 0.0f)
        v->cr = v->kv * v->p.sn * 4.4f;
}

/* Schedule next Option A live Strum stroke (zero lookahead) */
static void strum_schedule_next(struct lotar_voice *v)
{
    float B = v->p.rub;
    float t = v->st_t;
    float c = 0.0f, rel_scale = 1.0f;
    if (v->released && t >= v->st_rel_t) {
        if (B <= 0.05f || v->strum_lift) {
            v->is_strum = 0;
            return;
        }
        float ur = (t - v->st_rel_t) / (v->st_trel + 1e-6f);
        if (ur < 0.72f) {
            c = v->st_crel + (0.85f - v->st_crel) * l_ss(ur / 0.72f);
            rel_scale = 1.0f - 0.25f * (ur / 0.72f);
        } else {
            c = 0.85f - 0.55f * l_ss(g_min(1.0f, (ur - 0.72f) / 0.28f));
            rel_scale = 0.65f;
            v->strum_lift = 1;
        }
    } else if (t < v->st_tup) {
        c = 1.0f - l_ss(t / (v->st_tup + 1e-6f));
    } else {
        c = 0.07f * (1.0f - g_cos(G_2PI * (t - v->st_tup) * (1.0f / 1.35f)));
    }

    float rate = v->p.rate * g_exp2(-2.2f * B * c);
    float T = 1.0f / g_max(1.0f, rate);
    int k = v->st_k++;
    v->strum_up = (uint8_t)(k > 0 && !v->strum_up && rate >= 5.5f * B);
    float sw = (1.0f - v->p.swell * 0.65f * (0.3f + 0.7f * c)) * rel_scale;
    float op = v->p.open * (1.0f - B * g_min(1.0f, 1.4f * c));
    float gap = g_min(v->p.sweep * 0.001f * (1.0f + 1.5f * B * c), 0.35f * T);
    float jitter = k ? T * (0.07f + 0.06f * B) * l_noise(&v->st_rng) : 0.0f;
    float t0 = t + jitter;
    float h = v->vel * sw * (v->strum_up ? 0.78f : 1.0f) * (1.0f + 0.12f * l_noise(&v->st_rng));

    v->st_pend_n = 0;
    for (int i = 0; i < (int)v->nstr; i++) {
        float lv = (i == (int)v->held_idx) ? 1.0f : op * (v->strum_up ? 0.75f : 1.0f);
        if (lv > 0.02f) {
            int ord = v->strum_up ? ((int)v->nstr - 1 - i) : i;
            int st = (int)g_round((t0 + (float)ord * gap) * SR);
            if (st < v->sample_i)
                st = v->sample_i;
            int idx = v->st_pend_n++;
            v->st_pend_t[idx] = st;
            v->st_pend_s[idx] = i;
            v->st_pend_v[idx] = g_lim(h * lv, 0.05f, 1.0f);
            v->st_pend_sd[idx] = v->st_seed * 131u + (uint32_t)k * 17u + (uint32_t)i * 5u + 1u;
        }
    }
    v->st_t = t + T;
    if (v->strum_lift)
        v->is_strum = 0;
}

void lotar_voice_start(struct lotar_voice *v, const struct lotar_params *p, float freq, int is_strum,
                       int held_str, float vel, uint32_t seed, const float *hv, const float *mod, const struct goat_pulse *pu)
{
    /* Copy params cleanly (volatile loop avoids Bank 1 memcpy) */
    for (unsigned i = 0; i < LOTAR_PN; i++)
        ((volatile float *)&v->p)[i] = ((const float *)p)[i];
    if (pu) {
        v->pu = *pu;
    } else {
        v->pu.d = 0;
        v->pu.n = 0;
        v->pu.rate = 0.0f;
        v->pu.e = 0.0f;
    }

    /* Sanitize critical params against 0 / out-of-range / NaN */
    if (!(v->p.t60 >= 0.1f && v->p.t60 <= 4.0f))       v->p.t60    = 1.022f;
    if (!(v->p.ring >= 0.05f && v->p.ring <= 0.8f))    v->p.ring   = 0.447f;
    if (!(v->p.body >= 50.0f && v->p.body <= 320.0f))  v->p.body   = 204.08f;
    if (!(v->p.air >= 40.0f && v->p.air <= 300.0f))    v->p.air    = 125.04f;
    if (!(v->p.olv >= 0.1f && v->p.olv <= 2.0f))       v->p.olv    = 1.0f;
    if (!(v->p.exl >= 0.0f && v->p.exl <= 2.0f))       v->p.exl    = 1.0f;
    if (!(v->p.mix >= 0.0f && v->p.mix <= 1.0f))       v->p.mix    = 0.591f;
    if (!(v->p.fmr >= 0.5f && v->p.fmr <= 4.0f))       v->p.fmr    = 3.0f;
    if (!(v->p.nf >= 150.0f && v->p.nf <= 6000.0f))    v->p.nf     = 1312.51f;
    if (!(v->p.hc >= 500.0f && v->p.hc <= 16000.0f))   v->p.hc     = 16000.0f;
    if (!(v->p.rate >= 4.0f && v->p.rate <= 18.0f))    v->p.rate   = 10.762f;
    if (!(v->p.spread >= 0.3f && v->p.spread <= 1.0f)) v->p.spread = 0.838f;
    if (!(v->p.pick >= 0.05f && v->p.pick <= 0.5f))    v->p.pick   = 0.392f;
    if (!(v->p.bright >= 0.0f && v->p.bright <= 1.0f)) v->p.bright = 0.565f;

    /* Apply per-note mod targets (matches lotar_target: body, mix, drv, ca, t60, bright, pick, ring) */
    if (mod) {
        v->p.body = g_lim(v->p.body * g_exp2(mod[LM_TUNE]), 50.0f, 320.0f);
        v->p.t60 = g_lim(v->p.t60 * g_exp2(mod[LM_DECAY] * 2.0f), 0.1f, 4.0f);
        v->p.bright = g_lim(v->p.bright + mod[LM_BRIGHT], 0.0f, 1.0f);
        v->p.pick = g_lim(v->p.pick + mod[LM_PICK] * 0.45f, 0.05f, 0.5f);
        v->p.ring = g_lim(v->p.ring * g_exp2(mod[LM_NOTCH] * 2.0f), 0.05f, 0.8f);
        for (int i = 0; i < LM_LIVE; i++)
            v->mod[i] = mod[i];
    } else {
        for (int i = 0; i < LM_LIVE; i++)
            v->mod[i] = 0.0f;
    }

    v->rng = seed * 15485863u + 11u;
    for (int i = 0; i < 4; i++)
        l_noise(&v->rng);
    float H = v->p.hand;
    float damp = 0.1f * H * hv[2] + 0.04f * H * l_noise(&v->rng);
    float ringH = g_exp2(0.45f * H * l_noise(&v->rng));
    if (H > 0.0f)
        freq *= g_exp2(7.0f * H * l_noise(&v->rng) * (1.0f / 1200.0f));

    float q = g_exp2((v->p.neck - 0.5f) * 1.2f);
    float t60 = v->p.t60 * g_pow(q, 0.8f) * ringH;

    /* Set up 1 string (pluck) or 4 strings sorted by freq (strum) */
    if (!is_strum) {
        v->nstr = 1;
        v->held_idx = 0;
        str_init(&v->s[0], &v->p, freq, t60, damp);
    } else {
        float fs[4];
        int is_h[4];
        int n = 0;
        for (int i = 0; i < 4; i++) {
            if (i != (held_str & 3)) {
                fs[n] = str_freq(&v->p, i);
                is_h[n] = 0;
                n++;
            }
        }
        fs[3] = freq;
        is_h[3] = 1;
        /* Sort 4 strings ascending */
        for (int i = 0; i < 4; i++)
            for (int j = i + 1; j < 4; j++)
                if (fs[j] < fs[i]) {
                    float tf = fs[i]; fs[i] = fs[j]; fs[j] = tf;
                    int th = is_h[i]; is_h[i] = is_h[j]; is_h[j] = th;
                }
        v->nstr = 4;
        v->held_idx = 0;
        for (int i = 0; i < 4; i++) {
            if (is_h[i])
                v->held_idx = (uint8_t)i;
            str_init(&v->s[i], &v->p, fs[i], t60, damp);
        }
    }

    /* Colour (soft fold + FM): exact stepPath seeded like lotar-v10.html */
    v->sfold = v->p.ca * g_min(1.0f, 2.0f * (1.0f - v->p.cb));
    v->fm = v->p.ca * g_min(1.0f, 2.0f * v->p.cb);
    v->colour = g_min(1.0f, 3.0f * g_max(v->sfold, v->fm));
    v->ea = 1.0f / (0.002f * SR);
    v->ed = 1.0f / (0.03f * SR);
    {
        uint32_t pf = seed * 104729u + 5u;
        uint8_t preg = (uint8_t)(l_u01(&pf) * 256.0f);
        float pv[4] = {0.0f, 0.0f, 0.0f, 0.0f};
        for (int step = 0; step < 6; step++) {
            unsigned bit = (unsigned)(preg >> 7) ^ (l_u01(&pf) < 0.25f ? 1u : 0u);
            preg = (uint8_t)((preg << 1) | bit);
            for (int j = 0; j < 4; j++) {
                unsigned nn = ((unsigned)preg >> (2u * (unsigned)j) | (unsigned)preg << (8u - 2u * (unsigned)j)) & 15u;
                pv[j] += ((float)nn * (1.0f / 7.5f) - 1.0f - pv[j]) * 0.75f;
            }
        }
        for (int i = 0; i < 4; i++)
            v->f0[i] = v->f1[i] = pv[i];
    }
    fold_pts(v->sfold, v->p.fpath, v->f0, v->pf, v->pf0);
    if (v->sfold > 0.0f) {
        for (int k = 0; k <= 128; k++)
            v->fold_tab[k] = soft_fold(-1.0f + (float)k * (1.0f / 64.0f), v->pf, v->pf0);
    }
    v->ft = 0;

    /* Body modal bank (12 modes + air) */
    float mz[LOTAR_MODES], mg[LOTAR_MODES], mt[LOTAR_MODES];
    body_modes(&v->p, mz, mg, mt);
    float q_hi = g_pow(q, -0.8f), q_lo = g_pow(q, 1.4f);
    for (int k = 0; k <= LOTAR_MODES; k++) {
        float fr = g_min(k < LOTAR_MODES ? v->p.body * mz[k] : v->p.air, 0.45f * SR);
        float tau = v->p.ring * (k < LOTAR_MODES ? mt[k] : 1.6f);
        float r = g_exp(-6.91f / (tau * SR));
        float s, c;
        g_sincos(G_2PI * fr * ISR, &s, &c);
        v->bc[k] = r * c;
        v->bsn[k] = r * s;
        v->bgg[k] = (k < LOTAR_MODES ? mg[k] : 0.9f) * ((k && k < LOTAR_MODES) ? q_hi : q_lo);
        v->re[k] = v->im[k] = 0.0f;
    }

    /* Hand knock & contact */
    v->kr = seed * 6151u + 3u;
    for (int i = 0; i < 4; i++)
        l_noise(&v->kr);
    v->kT = (int)g_round(0.0035f * SR);
    v->kn = 1000000;
    v->kv = v->cr = v->cl = 0.0f;
    v->cd = g_exp(-1.0f / (0.003f * SR));
    v->ctOn = 0;

    /* Metal rattle (3 rings or 12 bell modes; skip trig/exp when rattle is off) */
    v->rg_n = v->p.rattle > 0.0f ? 3 : 0;
    v->mt_n = 0;
    if (v->rg_n) {
        for (int h = 0; h < 3; h++)
            v->rz[h] = v->rv[h] = v->rl[h] = 0.0f;
        v->mv = 0.0f;
        v->mk = 1.0f - g_exp(-G_2PI * 900.0f * ISR);
        if (v->p.rt >= 0.5f) {
            v->mt_n = LOTAR_BELL;
            float f1 = v->p.rf > 100.0f ? v->p.rf : 1200.0f;
            float d0 = g_pow(1.0f - l_bellf[0] * (1.0f / 4191.95f), 2.5f);
            for (int j = 0; j < LOTAR_BELL; j++) {
                float f = g_min(0.45f * SR, f1 * l_bellf[j] / l_bellf[0]);
                float tl = 0.25f * g_pow(1.0f - l_bellf[j] * (1.0f / 4191.95f), 2.5f) / d0;
                float r = g_exp(-6.91f / (tl * SR)), s, c;
                g_sincos(G_2PI * f * ISR, &s, &c);
                v->mt_c[j] = r * c;
                v->mt_s[j] = r * s;
                v->mt_re[j] = v->mt_im[j] = 0.0f;
                v->mt_g[j] = l_bellg[j] * 0.355f;
            }
        } else {
            static const float rf[3] = {2350.0f, 3890.0f, 5730.0f};
            v->mt_n = 3;
            for (int j = 0; j < 3; j++) {
                float r = g_exp(-6.91f / ((0.09f - 0.02f * (float)j) * SR)), s, c;
                g_sincos(G_2PI * rf[j] * ISR, &s, &c);
                v->mt_c[j] = r * c;
                v->mt_s[j] = r * s;
                v->mt_re[j] = v->mt_im[j] = 0.0f;
                v->mt_g[j] = 1.0f;
            }
        }
    }

    /* Drive, Notch (NP=0, NQ=0.4 * 12^(1-nw)), LP, High cut, Noise, Attack */
    if (v->p.drv > 0.0f) {
        v->dg = 1.0f + 15.0f * v->p.drv * v->p.drv;
        v->dk = 1.0f / g_pow(v->dg, 0.62f);
    } else {
        v->dg = 1.0f;
        v->dk = 1.0f;
    }
    v->u0 = v->L0 = 0.0f;
    v->no_on = v->p.nd > 0.0f;
    if (v->no_on) {
        float nq = 0.4f * g_pow(12.0f, 1.0f - v->p.nw);
        float nw = G_2PI * g_min(v->p.nf, 0.45f * SR) * ISR;
        float ns_, nc_;
        g_sincos(nw, &ns_, &nc_);
        float al = ns_ / (2.0f * nq);
        v->nb = 1.0f / (1.0f + al);
        v->n1 = -2.0f * nc_ * v->nb;
        v->n2 = (1.0f - al) * v->nb;
    }
    v->z1 = v->z2 = 0.0f;

    v->nk = 1.0f - g_exp(-G_2PI * 320.0f * ISR);
    v->ns = g_pow(q, 1.3f) - 1.0f;
    v->nl = v->dc = v->tl = 0.0f;
    v->lf = 1.0f - g_exp(-G_2PI * (1500.0f + 7000.0f * v->p.bright) * ISR);
    v->hc_k = (v->p.hc < 15900.0f) ? (1.0f - g_exp(-G_2PI * g_min(v->p.hc, 0.45f * SR) * ISR)) : 0.0f;
    v->hc1 = v->hc2 = 0.0f;
    v->nzk = 1.0f - g_exp(-G_2PI * g_min(v->p.nzc, 0.45f * SR) * ISR);
    v->nzd = g_exp(-1.0f / (0.015f * SR));
    v->nzr = seed * 3301u + 29u;
    v->nz1 = v->nz2 = 0.0f;
    v->ata = (int)g_round(v->p.sat * SR);
    v->atb = (int)g_round(v->p.bat * SR);

    v->vel = vel * v->p.spread;
    v->gain = is_strum ? 0.8f : 1.0f;
    v->level = 1.0f;
    v->choke_g = 1.0f;
    v->choke_k = 1.0f;
    v->sample_i = 0;
    v->last_hit = 0;
    v->rel_at = -1;
    v->released = 0;
    v->strum_lift = 0;
    v->strum_up = 0;
    v->q0 = v->qb = 0.0f;
    v->is_strum = (uint8_t)(is_strum ? 1 : 0);
    v->st_pend_n = 0;

    if (!is_strum) {
        float pk = g_lim(v->p.pick * g_exp2(H * (0.4f * hv[0] + 0.15f * l_noise(&v->rng))), 0.03f, 0.5f);
        float hd = g_lim(v->p.hard + H * (0.3f * hv[1] + 0.12f * l_noise(&v->rng)), 0.0f, 1.0f);
        float vv = g_lim(v->vel * (1.0f + H * (0.16f * hv[3] + 0.08f * l_noise(&v->rng))), 0.03f, 1.0f);
        str_excite(&v->s[0], &v->p, vv, seed, pk, hd, &v->pu);
        trigger_knock(v, vv, 0);
    } else {
        v->st_rng = seed * 31u + 7u;
        for (int i = 0; i < 4; i++)
            l_noise(&v->st_rng);
        v->st_seed = seed;
        v->st_t = 0.0f;
        v->st_tup = 0.85f + 0.30f * l_u01(&v->st_rng);
        v->st_trel = 0.50f * v->p.rub + 0.08f;
        v->st_crel = 0.0f;
        v->st_rel_t = 1e9f;
        v->st_k = 0;
        strum_schedule_next(v);
    }
    v->on = 1;
}

void lotar_voice_release(struct lotar_voice *v)
{
    if (!v->on || v->released)
        return;
    v->released = 1;
    if (v->is_strum) {
        float now = (float)v->sample_i * ISR;
        /* Hold-or-tap: quick tap still plays ~0.90 s strum before slow-down + lift */
        float rel_t = now < 0.90f ? 0.90f : now;
        v->st_rel_t = rel_t;
        if (rel_t < v->st_tup)
            v->st_crel = 1.0f - l_ss(rel_t / (v->st_tup + 1e-6f));
        else
            v->st_crel = 0.07f * (1.0f - g_cos(G_2PI * (rel_t - v->st_tup) * (1.0f / 1.35f)));
    }
    if (v->p.splay >= 0.5f) {
        for (int i = 0; i < (int)v->nstr; i++) {
            v->s[i].ex_len = 0; /* stop looped Sample exciter on Note-Off */
            v->s[i].ex_total = 0;
        }
    }
    if (v->p.rel < 3.9f && !v->is_strum) {
        for (int i = 0; i < (int)v->nstr; i++) {
            float g_rel = g_exp(-6.91f / (v->p.rel * v->s[i].f));
            if (g_rel < v->s[i].g)
                v->s[i].g = g_rel;
        }
    }
}

void lotar_voice_choke(struct lotar_voice *v)
{
    if (!v->on)
        return;
    v->choke_k = g_exp(-1.0f / (0.03f * SR)); /* 30 ms decay toward CH=0.25 */
}

void lotar_voice_move(struct lotar_voice *v, const float *mod)
{
    if (!v->on || !mod)
        return;
    for (int i = 0; i < LM_LIVE; i++)
        v->mod[i] = mod[i];
}

void lotar_voice_run(struct lotar_voice *v, float *out, int n)
{
    static const float rs[3] = {1.0f, 0.8f, 0.65f};
    static const float rg[3] = {9.285e-5f, 1.2535e-4f, 7.428e-5f}; /* 1.1e-4 * (44100/48000)^2 */
    int plec = (int)g_round(v->p.exc) == 0;
    int slap = (int)g_round(v->p.exc) == 2 ? (int)g_round(0.004f * SR) : 0;
    float mix = g_lim(v->p.mix + v->mod[LM_MIX], 0.0f, 1.0f);
    float couple = g_lim(v->p.couple + v->mod[LM_DRIVE], 0.0f, 1.0f);
    float drv = v->p.drv, dg = v->dg, dk = v->dk;
    float colour = g_lim(v->colour + v->mod[LM_COLOUR], 0.0f, 1.0f);
    float inv_ata = v->ata > 0 ? G_PI / (float)v->ata : 0.0f;
    float inv_atb = v->atb > 0 ? G_PI / (float)v->atb : 0.0f;
    float inv_slap = slap > 0 ? G_2PI / (float)slap : 0.0f;
    float inv_kT = v->kT > 0 ? G_2PI / (float)v->kT : 0.0f;

    /* Stage the 13-mode body resonator in internal stack RAM (260 B) for the block */
    float re[LOTAR_MODES + 1], im[LOTAR_MODES + 1];
    float bc[LOTAR_MODES + 1], bsn[LOTAR_MODES + 1], bgg[LOTAR_MODES + 1];
    for (int k = 0; k <= LOTAR_MODES; k++) {
        re[k] = v->re[k];
        im[k] = v->im[k];
        bc[k] = v->bc[k];
        bsn[k] = v->bsn[k];
        bgg[k] = v->bgg[k];
    }

    for (int i = 0; i < n; i++) {
        int si = v->sample_i++;

        /* Fire pending Option A strum strokes */
        if (v->st_pend_n > 0) {
            int rem = 0;
            for (int j = 0; j < v->st_pend_n; j++) {
                if (v->st_pend_t[j] <= si) {
                    int st_i = v->st_pend_s[j];
                    str_excite(&v->s[st_i], &v->p, v->st_pend_v[j], v->st_pend_sd[j], v->p.pick, v->p.hard, &v->pu);
                    if (st_i == (int)v->held_idx)
                        trigger_knock(v, v->st_pend_v[j], v->strum_up);
                    v->last_hit = si;
                } else {
                    if (rem != j) {
                        v->st_pend_t[rem] = v->st_pend_t[j];
                        v->st_pend_s[rem] = v->st_pend_s[j];
                        v->st_pend_v[rem] = v->st_pend_v[j];
                        v->st_pend_sd[rem] = v->st_pend_sd[j];
                    }
                    rem++;
                }
            }
            v->st_pend_n = rem;
        }
        if (v->is_strum && v->st_pend_n == 0 && (float)si * ISR >= v->st_t)
            strum_schedule_next(v);

        float atA = v->ata > 0 ? (si >= v->ata ? 1.0f : 0.5f - 0.5f * g_cos((float)si * inv_ata)) : 1.0f;
        float atB = v->atb > 0 ? (si >= v->atb ? 1.0f : 0.5f - 0.5f * g_cos((float)si * inv_atb)) : 1.0f;

        float nzv = 0.0f;
        if (v->p.nzl > 0.0f) {
            v->nz1 += (l_noise(&v->nzr) - v->nz1) * v->nzk;
            v->nz2 += (v->nz1 - v->nz2) * v->nzk;
            nzv = v->nz2 * 2.2f;
        }

        float ys = 0.0f, x = 0.0f;
        for (int s = 0; s < (int)v->nstr; s++) {
            struct lotar_str *T = &v->s[s];
            if (!T->hit)
                continue;
            int L = T->L;
            int i0 = T->wp - T->zi;
            if (i0 < 0) i0 += L;
            int i1 = i0 + 1;
            if (i1 >= L) i1 = 0;
            int sn = T->n++;
            float ex = (T->ex_i < T->ex_total) ? str_ex_step(T, &v->p) : 0.0f;
            float vv = T->dl[i0] + (T->dl[i1] - T->dl[i0]) * T->zf + ex;
            if (T->nzA > 0.0f) {
                vv += T->nzA * nzv;
                x += 0.5f * T->nzA * nzv;
                T->nzA *= v->nzd;
                if (T->nzA < 1e-5f) T->nzA = 0.0f;
            }
            if (T->cs != 0.0f) {
                for (int j = 0; j < 4; j++) {
                    float yv = T->cs * vv + T->ax[j] - T->cs * T->ay[j];
                    T->ax[j] = vv;
                    T->ay[j] = yv;
                    vv = yv;
                }
            }
            T->sv = vv + (T->sv - vv) * T->a;
            float y = T->sv * T->g;
            if (T->d > 0) {
                float u = (float)(T->d--) / (float)T->dn;
                y *= 1.0f - 0.5f * g_min(1.0f, 8.0f * g_min(u, 1.0f - u));
            }
            T->dl[T->wp] = y;
            if (++T->wp >= L) T->wp = 0;
            x += (y - T->sp) * couple * 0.7f + (plec && sn < 24 ? (1.0f - (float)sn * (1.0f / 24.0f)) * T->v * 0.35f * v->p.hard : 0.0f);
            T->sp = y;
            if (sn < slap)
                x += T->v * 0.05f * (1.0f - g_cos((float)sn * inv_slap));
            ys += y;

            if (colour > 0.0f) {
                float ab = g_abs(y);
                T->en += (ab - T->en) * (ab > T->en ? v->ea : v->ed);
                if (T->en > T->pk) T->pk = T->en;
                T->ph += T->w0;
                if (T->ph > G_2PI) T->ph -= G_2PI;
                T->pm += v->p.fmr * T->w0;
                if (T->pm > G_2PI) T->pm -= G_2PI;
                if (T->I > 0.0f && ((sn & 7) == 0))
                    T->en_sq = g_sqrt(T->en / T->pk);
                float w = T->I > 0.0f ? l_fast_sin(T->ph + T->I * T->en_sq * l_fast_sin(T->pm)) : l_fast_sin(T->ph);
                if (v->sfold > 0.0f) {
                    float fu = (w + 1.0f) * 64.0f;
                    int fi = (int)fu;
                    if (fi < 0) fi = 0; else if (fi > 127) fi = 127;
                    w += v->fold_tab[fi] + (v->fold_tab[fi + 1] - v->fold_tab[fi]) * (fu - (float)fi);
                }
                float dl = T->en * w * 0.75f * colour;
                ys += dl;
                x += (dl - T->dp) * couple * 0.7f;
                T->dp = dl;
            }
        }

        x *= v->gain;
        ys *= v->gain * atA;
        if (v->kn < v->kT) {
            x += v->kv * 0.016f * (1.0f - g_cos((float)v->kn * inv_kT)) * (1.0f + 0.5f * l_noise(&v->kr));
            v->kn++;
        }
        if (v->ctOn) {
            if (si - v->ct0 > (int)(0.06f * SR)) {
                v->ctOn = 0;
            } else {
                float sk0 = 0.0f, F = 0.0f;
                for (int k = 0; k <= LOTAR_MODES; k++)
                    sk0 += bgg[k] * re[k];
                float invN = 1.0f / (float)v->ctN;
                int is_25 = v->ctA > 2.0f;
                for (int q = 0; q < v->ctN; q++) {
                    float c_ = v->ctX - sk0, f_ = 0.0f;
                    if (c_ > 0.0f) {
                        float sc = g_sqrt(c_);
                        float cp = is_25 ? (c_ * c_ * sc) : (c_ * sc);
                        f_ = g_lim(v->ctK * cp * (1.0f + v->ctMu * v->ctV), 0.0f, 50.0f);
                    }
                    v->ctV += (-f_ / v->ctM - v->ctW2 * v->ctX) * invN;
                    v->ctX += v->ctV * invN;
                    F += f_ * invN;
                }
                x += F;
            }
        }

        /* 12 skin/measured modes + air (running in internal stack RAM) */
        float b = 0.0f;
        for (int k = 0; k <= LOTAR_MODES; k++) {
            float rk = re[k], ik = im[k];
            float u = bc[k] * rk - bsn[k] * ik + x * bgg[k];
            im[k] = bsn[k] * rk + bc[k] * ik;
            re[k] = u;
            b += u;
        }
        /* Passive GOAT-style modal energy border (k = 0.015 * 44100/48000): compresses skin peaks organically */
        {
            float bl = 1.0f / (1.0f + (0.015f * 44100.0f * ISR) * b * b);
            for (int k = 0; k <= LOTAR_MODES; k++) {
                re[k] *= bl;
                im[k] *= bl;
            }
        }

        float s_out = ys * (1.0f - mix) * 0.2f + b * mix * 0.3f * atB;
        if (v->cr > 1e-6f) {
            float nz = l_noise(&v->kr);
            s_out += (nz - v->cl) * v->cr;
            v->cl = nz;
            v->cr *= v->cd;
        }
        v->nl += (s_out - v->nl) * v->nk;
        s_out += v->nl * v->ns;
        v->dc += (s_out - v->dc) * 0.002f;
        float o1 = s_out - v->dc;

        if (drv > 0.0f) {
            float u = o1 * dg, L = lc_fn(u), d = u - v->u0;
            o1 = (g_abs(d) > 1e-4f ? (L - v->L0) / d : g_tanh((u + v->u0) * 0.5f)) * dk;
            v->u0 = u;
            v->L0 = L;
        }
        if (v->no_on) {
            float w = v->nb * o1 + v->z1;
            v->z1 = v->n1 * o1 - v->n1 * w + v->z2;
            v->z2 = v->nb * o1 - v->n2 * w;
            o1 += (w - o1) * v->p.nd;
        }
        if (v->rg_n) {
            v->mv += (ys - v->mv) * v->mk;
            float tk = 0.0f;
            for (int h = 0; h < 3; h++) {
                float m = v->mv * rs[h], vs = m - v->rl[h];
                v->rl[h] = m;
                v->rv[h] -= rg[h];
                v->rz[h] += v->rv[h];
                if (v->rz[h] < m) {
                    float rel = vs - v->rv[h];
                    v->rz[h] = m;
                    if (rel > 0.0f) {
                        v->rv[h] = vs + 0.35f * rel;
                        if (rel > rg[h] * 20.0f)
                            tk += g_min(0.08f, rel) * ((h & 1) ? -1.0f : 1.0f);
                    }
                }
            }
            float r_sum = 0.0f;
            for (int j = 0; j < v->mt_n; j++) {
                float u = v->mt_c[j] * v->mt_re[j] - v->mt_s[j] * v->mt_im[j] + tk * v->mt_g[j];
                v->mt_im[j] = v->mt_s[j] * v->mt_re[j] + v->mt_c[j] * v->mt_im[j];
                v->mt_re[j] = u;
                r_sum += u;
            }
            o1 += r_sum * v->p.rattle * v->p.rattle * 3.0f;
        }

        v->tl += (o1 - v->tl) * v->lf;
        float ot = v->tl;
        if (v->hc_k > 0.0f) {
            v->hc1 += (ot - v->hc1) * v->hc_k;
            v->hc2 += (v->hc1 - v->hc2) * v->hc_k;
            ot = v->hc2;
        }
        ot *= v->p.olv;
        float o = ot / g_sqrt(1.0f + ot * ot);

        /* Smooth choke toward 25% when a new note plays */
        if (v->choke_k < 0.9999f) {
            v->choke_g = 0.25f + (v->choke_g - 0.25f) * v->choke_k;
            o *= v->choke_g;
        }
        /* NaN guard: never poison resonators or defeat silence detector */
        if (!(o == o)) {
            v->on = 0;
            for (int k = i; k < n; k++)
                out[k] = 0.0f;
            goto writeback;
        }
        out[i] = o;

        float ao = g_abs(o);
        if (ao > v->q0) v->q0 = ao;
        if (v->q0 > v->qb) v->qb = v->q0;
        if ((si & 2047) == 2047) {
            if (!v->is_strum && v->st_pend_n == 0 && v->q0 < v->qb * 3e-4f && si > v->last_hit + (int)(0.45f * SR)) {
                v->on = 0;
                for (int k = i + 1; k < n; k++)
                    out[k] = 0.0f;
                goto writeback;
            }
            v->q0 = 0.0f;
        }
    }
writeback:
    for (int k = 0; k <= LOTAR_MODES; k++) {
        v->re[k] = re[k];
        v->im[k] = im[k];
    }
}

int lotar_tones(const struct lotar_params *p, struct lotar_mark *out)
{
    int n = 0;
    float f0 = str_freq(p, 0);
    for (int k = 1; k <= 16; k++) {
        float f = f0 * (float)k;
        if (f > 8000.0f)
            break;
        out[n].hz = f;
        out[n].level = g_pow((float)k, -0.6f);
        out[n].kind = 0;
        n++;
    }
    float mz[LOTAR_MODES], mg[LOTAR_MODES], mt[LOTAR_MODES];
    body_modes(p, mz, mg, mt);
    float gm = 1e-9f;
    for (int k = 0; k < LOTAR_MODES; k++)
        if (mg[k] > gm) gm = mg[k];
    for (int k = 0; k < LOTAR_MODES; k++) {
        float f = p->body * mz[k];
        if (f > 8000.0f)
            continue;
        out[n].hz = f;
        out[n].level = g_sqrt(mg[k] / gm);
        out[n].kind = 1;
        n++;
    }
    out[n].hz = p->air;
    out[n].level = 1.0f;
    out[n].kind = 2;
    n++;
    return n;
}
