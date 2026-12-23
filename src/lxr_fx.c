/*
 * lxr_fx.c - LXR-02 Drive (Tube / Fold / Clip) and Ring Modulator per-pad insert FX (Bank 2)
 *
 * Copyright (C) 2012-2026 Erica Synths (upstream LXR-02 Distortion.c / Ringmod.c, GPL-3.0-only)
 * Pure Bank 2 leaf module: zero .bss / zero .data, no libm/libc, no Bank 1 calls.
 */
#pragma GCC optimize("O2", "no-tree-loop-distribute-patterns")
#include "lxr_fx.h"

#define LXR_FX_FS   48000.0f
#define LXR_FX_DCR  0.99869f  /* 10 Hz one-pole DC blocker at 48 kHz */

static const float table_1n914[257] = {
    -0.647479f,
    -0.647111f, -0.646743f, -0.646375f, -0.646007f, -0.645639f,
    -0.645271f, -0.644903f, -0.644535f, -0.644167f, -0.643799f,
    -0.643431f, -0.642998f, -0.642508f, -0.642019f, -0.641529f,
    -0.641039f, -0.640550f, -0.640060f, -0.639571f, -0.639081f,
    -0.638591f, -0.638102f, -0.637604f, -0.636993f, -0.636382f,
    -0.635771f, -0.635160f, -0.634549f, -0.633937f, -0.633326f,
    -0.632715f, -0.632104f, -0.631493f, -0.630882f, -0.630198f,
    -0.629465f, -0.628733f, -0.628000f, -0.627267f, -0.626535f,
    -0.625802f, -0.625069f, -0.624337f, -0.623604f, -0.622871f,
    -0.622123f, -0.621268f, -0.620414f, -0.619560f, -0.618706f,
    -0.617852f, -0.616997f, -0.616143f, -0.615289f, -0.614435f,
    -0.613581f, -0.612727f, -0.611791f, -0.610816f, -0.609840f,
    -0.608864f, -0.607889f, -0.606913f, -0.605937f, -0.604961f,
    -0.603986f, -0.603010f, -0.602034f, -0.601035f, -0.599937f,
    -0.598840f, -0.597743f, -0.596646f, -0.595548f, -0.594451f,
    -0.593354f, -0.592256f, -0.591159f, -0.590062f, -0.588965f,
    -0.587735f, -0.586456f, -0.585177f, -0.583740f, -0.582106f,
    -0.580472f, -0.578782f, -0.576793f, -0.574804f, -0.572815f,
    -0.570515f, -0.568172f, -0.565828f, -0.563275f, -0.560576f,
    -0.557877f, -0.555070f, -0.552016f, -0.548962f, -0.545901f,
    -0.542492f, -0.539083f, -0.535674f, -0.531758f, -0.527172f,
    -0.521927f, -0.516021f, -0.509456f, -0.502230f, -0.494344f,
    -0.485269f, -0.474132f, -0.460956f, -0.445352f, -0.426263f,
    -0.403305f, -0.376436f, -0.346270f, -0.313817f, -0.280021f,
    -0.245520f, -0.210672f, -0.175659f, -0.140568f, -0.105442f,
    -0.070300f, -0.035152f, -0.000001f, 0.035152f, 0.070301f,
    0.105442f, 0.140567f, 0.175658f, 0.210671f, 0.245520f,
    0.280021f, 0.313817f, 0.346270f, 0.376436f, 0.403304f,
    0.426263f, 0.445263f, 0.460964f, 0.474058f, 0.484899f,
    0.494282f, 0.502657f, 0.510037f, 0.516238f, 0.521415f,
    0.526164f, 0.530741f, 0.535030f, 0.539196f, 0.543024f,
    0.546779f, 0.550148f, 0.553492f, 0.556400f, 0.559308f,
    0.561781f, 0.564229f, 0.566291f, 0.568278f, 0.570024f,
    0.571681f, 0.573337f, 0.574994f, 0.576651f, 0.578308f,
    0.579964f, 0.581585f, 0.583058f, 0.584532f, 0.586005f,
    0.587478f, 0.588951f, 0.590424f, 0.591898f, 0.593250f,
    0.594539f, 0.595829f, 0.597119f, 0.598408f, 0.599698f,
    0.600988f, 0.602254f, 0.603360f, 0.604467f, 0.605573f,
    0.606679f, 0.607785f, 0.608891f, 0.609997f, 0.610995f,
    0.611918f, 0.612840f, 0.613763f, 0.614685f, 0.615608f,
    0.616530f, 0.617443f, 0.618182f, 0.618921f, 0.619660f,
    0.620399f, 0.621138f, 0.621877f, 0.622616f, 0.623260f,
    0.623816f, 0.624371f, 0.624927f, 0.625482f, 0.626038f,
    0.626593f, 0.627149f, 0.627683f, 0.628217f, 0.628752f,
    0.629286f, 0.629820f, 0.630354f, 0.630888f, 0.631422f,
    0.631957f, 0.632491f, 0.633025f, 0.633559f, 0.634093f,
    0.634627f, 0.635161f, 0.635696f, 0.636230f, 0.636764f,
    0.637298f, 0.637832f, 0.638366f, 0.638901f, 0.639435f,
    0.639969f, 0.640503f, 0.641037f, 0.641571f, 0.642106f,
    0.642640f, 0.643174f, 0.643708f, 0.644242f, 0.644776f,
    0.645288f, 0.645727f, 0.646165f, 0.646604f, 0.647042f,
    0.647042f
};

static const float ecc83Table[129] = {
    -0.9938187f, -0.9937732f, -0.9937277f, -0.9936821f,
    -0.9936366f, -0.9935911f, -0.9935456f, -0.9935001f,
    -0.9934546f, -0.9934091f, -0.9933636f, -0.9932566f,
    -0.9927646f, -0.9918037f, -0.9903327f, -0.9883129f,
    -0.9857087f, -0.9824873f, -0.9786185f, -0.9740752f,
    -0.9688326f, -0.9628693f, -0.9561660f, -0.9487066f,
    -0.9404774f, -0.9314677f, -0.9216690f, -0.9110758f,
    -0.8996850f, -0.8874960f, -0.8745109f, -0.8607340f,
    -0.8461723f, -0.8308350f, -0.8147336f, -0.7978819f,
    -0.7802960f, -0.7619941f, -0.7429965f, -0.7233255f,
    -0.7030054f, -0.6820624f, -0.6605246f, -0.6384218f,
    -0.6157855f, -0.5926488f, -0.5690463f, -0.5450142f,
    -0.5205899f, -0.4958121f, -0.4707208f, -0.4453569f,
    -0.4197625f, -0.3939805f, -0.3680545f, -0.3420290f,
    -0.3159490f, -0.2898599f, -0.2638075f, -0.2378380f,
    -0.2119976f, -0.1863326f, -0.1608891f, -0.1357130f,
    -0.1108500f, -0.0863451f, -0.0622429f, -0.0385872f,
    -0.0154207f,  0.0072146f,  0.0292781f,  0.0507303f,
     0.0715333f,  0.0916507f,  0.1110480f,  0.1296925f,
     0.1475535f,  0.1646027f,  0.1808141f,  0.1961641f,
     0.2106321f,  0.2242001f,  0.2368535f,  0.2485806f,
     0.2593734f,  0.2692271f,  0.2781412f,  0.2861187f,
     0.2931671f,  0.2992979f,  0.3045274f,  0.3088765f,
     0.3123712f,  0.3150423f,  0.3169263f,  0.3180649f,
     0.3188461f,  0.3196274f,  0.3204086f,  0.3211899f,
     0.3219711f,  0.3227524f,  0.3235336f,  0.3243149f,
     0.3250961f,  0.3258774f,  0.3266586f,  0.3274399f,
     0.3282211f,  0.3290024f,  0.3297836f,  0.3305649f,
     0.3313461f,  0.3321274f,  0.3329086f,  0.3336899f,
     0.3344711f,  0.3352524f,  0.3360336f,  0.3368149f,
     0.3375961f,  0.3383774f,  0.3391586f,  0.3399399f,
     0.3407211f,  0.3415024f,  0.3422836f,  0.3430649f,
     0.3438461f
};

static inline float clampf(float x, float lo, float hi)
{
    return x < lo ? lo : x > hi ? hi : x;
}

static inline float absf(float x)
{
    return x < 0.0f ? -x : x;
}

static inline float diode_lut(float in)
{
    in = clampf(in, -1.0f, 1.0f);
    float index = (in + 1.0f) * 128.0f;
    unsigned itg = (unsigned)index;
    if (itg > 255u)
        itg = 255u;
    float frac = index - (float)itg;
    return table_1n914[itg] + frac * (table_1n914[itg + 1u] - table_1n914[itg]);
}

static inline float foldback_f(float in)
{
    if (in > 1.0f || in < -1.0f) {
        float x = in - 1.0f;
        int q = (int)(x * 0.25f);
        float m = x - (float)q * 4.0f;
        in = absf(absf(m) - 2.0f) - 1.0f;
    }
    return in;
}

static float fx_exp2(float x)
{
    if (x < -30.0f)
        return 0.0f;
    int i = (int)x - (x < 0.0f);
    float f = x - (float)i;
    float p = 1.0f + f * (0.6565f + f * 0.3435f);
    union { float f; uint32_t u; } v;
    v.u = (uint32_t)(i + 127) << 23;
    return v.f * p;
}

void lxr_drv_block(struct lxr_drv_state *s, unsigned model, float drive, float color, float tone, float out, float mix,
                   float *l, float *r, int n)
{
    if (!s || !l || n <= 0)
        return;
    drive = clampf(drive, 0.0f, 1.0f);
    color = clampf(color, 0.0f, 1.0f);
    tone  = clampf(tone,  0.0f, 1.0f);
    out   = clampf(out,   0.0f, 1.0f);
    mix   = clampf(mix,   0.0f, 1.0f);

    const double coff = 0.06537948995454451662 + (double)tone * 0.92410701734426630737;
    float *ch[2] = {l, r};

    if (model == LXR_DRV_TUBE) {
        const float out_mod = (1.0f + 1.1f * color) * out;
        const float pre = 1.0f + drive * 4.0f;
        for (int c = 0; c < 2; c++) {
            float *x = ch[c];
            if (!x)
                continue;
            double lp3 = s->lp3[c];
            float dcx = s->dc_x[c], dcy = s->dc_y[c];
            for (int i = 0; i < n; i++) {
                float dry = x[i];
                float sc = clampf(dry * pre, -1.0f, 1.0f);
                float idx = (sc + 1.0f) * 64.0f;
                unsigned itg = (unsigned)idx;
                if (itg > 127u)
                    itg = 127u;
                float frac = idx - (float)itg;
                double val = (double)ecc83Table[itg] + (double)(ecc83Table[itg + 1u] - ecc83Table[itg]) * (double)frac;
                lp3 += coff * (val - lp3);
                float y = (float)lp3 * out_mod;
                /* 10 Hz DC blocker removes ECC83 asymmetric bias (-0.111 at 0) */
                float dc = y - dcx + LXR_FX_DCR * dcy;
                dcx = y;
                dcy = dc;
                float wet = clampf(dc, -1.0f, 1.0f);
                x[i] = dry + (wet - dry) * mix;
            }
            s->lp3[c] = lp3;
            s->dc_x[c] = dcx;
            s->dc_y[c] = dcy;
        }
    } else if (model == LXR_DRV_FOLD) {
        const float pre = 1.0f + drive * 4.0f;
        for (int c = 0; c < 2; c++) {
            float *x = ch[c];
            if (!x)
                continue;
            double lp3 = s->lp3[c];
            float dcx = s->dc_x[c], dcy = s->dc_y[c];
            for (int i = 0; i < n; i++) {
                float dry = x[i];
                double val = (double)(dry * pre + color);
                lp3 += coff * (val - lp3);
                float y = foldback_f((float)lp3) * out;
                /* 10 Hz DC blocker removes wavefolder Colour DC offset */
                float dc = y - dcx + LXR_FX_DCR * dcy;
                dcx = y;
                dcy = dc;
                float wet = clampf(dc, -1.0f, 1.0f);
                x[i] = dry + (wet - dry) * mix;
            }
            s->lp3[c] = lp3;
            s->dc_x[c] = dcx;
            s->dc_y[c] = dcy;
        }
    } else {
        /* LXR_DRV_CLIP (LXR-02 RAT: op-amp slew + 1N914 diode clipper) */
        const double gain = 1.0 + (double)drive * 2304.0;
        /* Colour feeds the output back in front of a gain of up to 2305. The loop's peak gain is 0.1664 * gain * fb_k (at
         * 2 kHz, Tone and Output up), 6.6 at the default knobs: it whistled for good after the hit, as the insert sits
         * behind the voice's envelope. Held at 0.9 x Colour (LXR 0m, Roi's choice by ear). */
        double fb_max = 5.407 / gain;
        const double fb_k = (double)color * (fb_max < 0.125 ? fb_max : 0.125);
        for (int c = 0; c < 2; c++) {
            float *x = ch[c];
            if (!x)
                continue;
            double hp1 = s->hp1[c], hp3 = s->hp3[c];
            double lp1 = s->lp1[c], lp2 = s->lp2[c], lp3 = s->lp3[c];
            double slew = s->slew[c], last = s->last[c];
            for (int i = 0; i < n; i++) {
                float dry = x[i];
                double sig = (double)dry + last * fb_k;
                hp1 += 0.64116641920131193922 * (sig - hp1);
                sig -= hp1;
                lp1 += (1.0 - 0.1025353241628911807) * (sig - lp1);
                sig = lp1;
                hp3 += (1.0 - 0.99149556438154282898) * (sig - hp3);
                sig -= hp3;
                lp2 += (1.0 - 0.93130041642945205043) * (sig - lp2);
                sig = lp2 * gain;
                double diff = sig - slew;
                if (diff > 6.79655641141821477118)
                    diff = 6.79655641141821477118;
                else if (diff < -6.79655641141821477118)
                    diff = -6.79655641141821477118;
                slew += diff;
                if (slew > 4.2) slew = 4.2;
                else if (slew < -4.2) slew = -4.2;
                sig = (double)diode_lut((float)slew);
                lp3 += coff * (sig - lp3);
                last = lp3 * (double)out;
                float wet = clampf((float)last, -1.0f, 1.0f);
                x[i] = dry + (wet - dry) * mix;
            }
            s->hp1[c] = hp1;
            s->hp3[c] = hp3;
            s->lp1[c] = lp1;
            s->lp2[c] = lp2;
            s->lp3[c] = lp3;
            s->slew[c] = slew;
            s->last[c] = last;
        }
    }
}

void lxr_rm_block(struct lxr_rm_state *s, unsigned wave, float freq, float mix, float *l, float *r, int n)
{
    if (!s || !l || n <= 0)
        return;
    freq = clampf(freq, 0.0f, 1.0f);
    mix  = clampf(mix,  0.0f, 1.0f);
    if (s->rng == 0u)
        s->rng = 0x1f0c0de5u;

    /* Musical exponential sweep: 20 Hz .. 4000 Hz at 48 kHz */
    float hz = 20.0f * fx_exp2(7.643856f * freq);
    uint32_t inc = (uint32_t)(hz * (4294967296.0f / LXR_FX_FS));
    uint32_t ph = s->phase, rng = s->rng;

    for (int i = 0; i < n; i++) {
        float m;
        if (wave == LXR_RM_SINE) {
            float y = (float)(int32_t)ph * (1.0f / 2147483648.0f);
            m = 4.0f * y * (1.0f - (y < 0.0f ? -y : y));
        } else if (wave == LXR_RM_TRI) {
            float u = (float)ph * (1.0f / 4294967296.0f);
            m = u < 0.5f ? 4.0f * u - 1.0f : 3.0f - 4.0f * u;
        } else if (wave == LXR_RM_SAW) {
            m = (float)(int32_t)ph * (1.0f / 2147483648.0f);
        } else if (wave == LXR_RM_RECT) {
            m = (ph & 0x80000000u) ? -1.0f : 1.0f;
        } else {
            rng = rng * 1664525u + 1013904223u;
            m = (float)(int32_t)rng * (1.0f / 2147483648.0f);
        }
        ph += inc;
        float dl = l[i];
        l[i] = dl + (dl * m - dl) * mix;
        if (r) {
            float dr = r[i];
            r[i] = dr + (dr * m - dr) * mix;
        }
    }
    s->phase = ph;
    s->rng = rng;
}

#ifdef __arm__
#define FN(addr) ((addr) | 1u)
typedef void (*fx_reg_list_fn)(void *table, int param, const char *label, const char *const *names, int count,
                               const char *xml);
typedef void (*fx_reg_num_fn)(void *table, int param, int type, const char *label, int min, int max, const char *xml);
typedef void (*fx_store_add_fn)(void *store, int param, int value);
#define fw_fx_reg_list  ((fx_reg_list_fn)FN(0x0808c0d8))
#define fw_fx_reg_num   ((fx_reg_num_fn)FN(0x0808c12c))
#define fw_fx_store_add ((fx_store_add_fn)FN(0x08093ef6))
#define FX_TYPE_PCT     8

void lxr_fx_register_b2(void *table)
{
    static const char *const drv_models[LXR_DRV_MODELS] = {"Tube", "Fold", "Clip"};
    static const char *const rm_waves[LXR_RM_WAVES]     = {"Sine", "Tri", "Saw", "Rect", "Noise"};
    fw_fx_reg_list(table, P_INS_LD_MODEL, "Model:",  drv_models, LXR_DRV_MODELS, "insldmodel");
    fw_fx_reg_num(table,  P_INS_LD_DRIVE, FX_TYPE_PCT, "Drive:",  0, 1000, "inslddrive");
    fw_fx_reg_num(table,  P_INS_LD_COLOR, FX_TYPE_PCT, "Colour:", 0, 1000, "insldcolor");
    fw_fx_reg_num(table,  P_INS_LD_TONE,  FX_TYPE_PCT, "Tone:",   0, 1000, "insldtone");
    fw_fx_reg_num(table,  P_INS_LD_OUT,   FX_TYPE_PCT, "Output:", 0, 1000, "insldout");
    fw_fx_reg_list(table, P_INS_RM_WAVE,  "Wave:",   rm_waves,   LXR_RM_WAVES,   "insrmwave");
    fw_fx_reg_num(table,  P_INS_RM_FREQ,  FX_TYPE_PCT, "Freq:",   0, 1000, "insrmfreq");
}

/* LFO 1 on a pad without a sample. Stock gives its settings (8..0xd) to cell type 3 (a pad with a sample, 0x08093fdc)
   but not to type 0x4c (a pad without one, 0x08094242), and fw_set drops a setting the store does not have: on an LXR
   pad every LFO 1 knob read back 0. Same values as stock's; both types end in the call we hang on (0x0809423c), type 3
   with the settings already there. */
static void lfo1_defaults(void *store)
{
    static const uint16_t first[6][2] = {{0x08, 0}, {0x09, 100}, {0x0b, 1000}, {0x0d, 0}, {0x0c, 0}, {0x0a, 0}};
    const uint8_t *e = *(const uint8_t *const *)((const uint8_t *)store + 4);
    unsigned n = *(const uint16_t *)((const uint8_t *)store + 0xa);
    for (unsigned i = 0; e && i < n; i++)
        if (*(const uint16_t *)(e + 8u * i) == first[0][0])
            return;
    for (unsigned i = 0; i < 6; i++)
        fw_fx_store_add(store, first[i][0], first[i][1]);
}

void lxr_fx_defaults_b2(void *store)
{
    lfo1_defaults(store);
    fw_fx_store_add(store, P_INS_LD_MODEL, LXR_DRV_TUBE);
    fw_fx_store_add(store, P_INS_LD_DRIVE, 400);
    fw_fx_store_add(store, P_INS_LD_COLOR, 500);
    fw_fx_store_add(store, P_INS_LD_TONE,  700);
    fw_fx_store_add(store, P_INS_LD_OUT,   700);
    fw_fx_store_add(store, P_INS_RM_WAVE,  LXR_RM_SINE);
    fw_fx_store_add(store, P_INS_RM_FREQ,  300);
}
#endif
