/*
 * Per-pad insert effects: the Phaser and the Flanger. Original 1010music Blackbox, firmware 3.1.9.
 * No firmware calls in this file: host/build.sh compiles it for the Mac as well, so what is rendered there is this code.
 *
 * Six knobs for every effect, 0..1: Rate (0.03 .. 11 Hz), Depth, Manual (where the sweep sits), Feedback, Spread (the
 * right channel's oscillator ahead of the left's, up to half a cycle), Mix (50 % is the classic sum; 100 % is the wet
 * path alone: pitch vibrato). Each effect has a Model, which is where the character lives. All clean-room: written
 * from how the units are documented to behave, no code taken from anywhere.
 *
 * PHASER models (first-order all-pass stages, the notch count is half the stages)
 *   Stone   Electro-Harmonix Small Stone: 4 stages on one frequency, a wide smooth sweep even in octaves. Feedback
 *           is its Color switch turned into a knob.
 *   Ninety  MXR Phase 90: 4 stages, a narrower sweep that lingers at the bottom (the JFETs' curve), and a little grit:
 *           the input and the feedback go through a soft clip.
 *   Vibe    Shin-ei Uni-Vibe: 4 stages spread far apart (its four different capacitors: 0.04x, 0.6x, 2x and 20x the
 *           centre), driven by a lamp, which lights faster than it fades. A throb more than a notch sweep.
 *   Deep    Mu-Tron Bi-Phase with both halves in series: 12 stages, six notches, built to take a lot of Feedback.
 *   Steps   a sample-and-hold phaser (Maestro FSH-1 style): 6 stages jumping to a new random spot four times per
 *           Rate cycle, with a short glide so it does not click.
 *
 * FLANGER models (a modulated delay summed with the dry signal)
 *   Mistress  Electric Mistress: 1 .. 10 ms, a dark bucket-brigade wet path that clips softly. Depth at zero is its
 *             Filter Matrix: a fixed comb you tune with Manual.
 *   A/DA      A/DA Flanger: a 35:1 sweep, even in octaves, that gets darker as the delay gets longer (the bucket
 *             brigade's clock slowing down), and Feedback that goes to the edge.
 *   Tape      two tape machines: the dry signal sits 4 ms back and the wet one sweeps past it through zero. Clean
 *             and full-band, with the reel's eased turnaround.
 *   Metal     short delays (0.15 .. 3 ms) with inverted Feedback: hollow, odd-harmonic, robotic.
 *
 * GATE (his ask: "a good gate with attack hold release etc", listening to its own pad). An ordinary noise gate on
 * the pad's own signal: it opens when the pad gets louder than Thresh and closes again Hold after it falls back.
 *   Thresh   where it opens: 0 % is about -66 dB (almost anything opens it), 100 % is full scale (almost nothing does)
 *   Attack   how fast it opens, 0.1 ms .. 200 ms
 *   Hold     how long it stays open after the signal drops, 0 .. 500 ms
 *   Release  how fast it closes after that, 2 ms .. 2 s
 *   Floor    how far down "closed" is: 0 silences the pad, higher values duck it instead
 *   Mix      shares the other types' knob; 100 % is the gate alone, less blends the ungated pad back in
 * It keeps NO delay line, so unlike the Phaser and Flanger it costs no SDRAM traffic (see NOTES.md, the dropouts
 * of 2026-10-09).
 */
#pragma GCC optimize("O2", "no-tree-loop-distribute-patterns")   /* bank 2: room to spare, so built for speed (3.3.l) */
#include "insert.h"

#define FS   48000.0f
#define PI_F 3.14159265f

static inline float clampf(float x, float lo, float hi)
{
    return x < lo ? lo : x > hi ? hi : x;
}

/* 2^x, within 0.3 % */
static float exp2_f(float x)
{
    if (x < -30.0f)
        return 0.0f;
    int i = (int)x - (x < 0.0f);
    float f = x - (float)i, p = 1.0f + f * (0.6565f + f * 0.3435f);
    union { float f; uint32_t u; } v;
    v.u = (uint32_t)(i + 127) << 23;
    return v.f * p;
}

/* soft clip: unity at zero, flat from |x| = 1.5, ceiling 1 */
static inline float sat(float x)
{
    x = clampf(x, -1.5f, 1.5f);
    return x * (1.0f - 0.148148f * x * x);
}

static float rnd(uint32_t *s)
{
    *s = *s * 1664525u + 1013904223u;
    return (float)(int32_t)*s * (1.0f / 2147483648.0f);
}

/* oscillator shapes over one cycle, -1 .. 1 */
static float tri(uint32_t phase)
{
    float x = (float)phase * (1.0f / 4294967296.0f);
    return x < 0.5f ? 4.0f * x - 1.0f : 3.0f - 4.0f * x;
}

static float sine(uint32_t phase)
{
    float y = (float)(int32_t)phase * (1.0f / 2147483648.0f);
    return 4.0f * y * (1.0f - (y < 0.0f ? -y : y));
}

enum { L_SINE, L_TRI, L_LOW, L_LAMP, L_STEPS, L_EASE };

struct ph_model {
    uint8_t stages, lfo, grit, spread;       /* spread: the stages sit on four different frequencies, wet inverted */
    float octaves;                           /* each way from the centre at full Depth */
    float fb;                                /* Feedback knob at full */
};
static const struct ph_model ph_models[PH_MODELS] = {
    {4, L_SINE, 0, 0, 2.4f, 0.80f},          /* Stone */
    {4, L_LOW, 1, 0, 1.5f, 0.70f},           /* Ninety */
    {4, L_LAMP, 0, 1, 1.1f, 0.45f},          /* Vibe */
    {12, L_SINE, 0, 0, 2.0f, 0.90f},         /* Deep */
    {6, L_STEPS, 0, 0, 2.2f, 0.75f},         /* Steps */
};
static const float vibe_ratio[4] = {0.042f, 0.61f, 1.96f, 19.6f};

struct fl_model {
    uint8_t lfo, through, _r[2];
    float min_ms, manual_oct;                /* Manual: the centre delay, from min_ms up over this many octaves */
    float octaves;                           /* each way at full Depth */
    float fb;                                /* Feedback knob at full; negative = inverted */
    float tone, track;                       /* wet low-pass: Hz, and how much longer delays darken it */
};
static const struct fl_model fl_models[FL_MODELS] = {
    {L_TRI, 0, {0, 0}, 1.0f, 3.32f, 1.3f, 0.80f, 6500.0f, 0.0f},      /* Mistress: centre 1 .. 10 ms */
    {L_TRI, 0, {0, 0}, 0.4f, 3.91f, 2.5f, 0.93f, 15000.0f, 1.0f},     /* A/DA: centre 0.4 .. 6 ms */
    {L_EASE, 1, {0, 0}, 4.0f, 0.0f, 0.0f, 0.35f, 0.0f, 0.0f},         /* Tape: its own sweep, below */
    {L_SINE, 0, {0, 0}, 0.15f, 4.32f, 2.0f, -0.92f, 0.0f, 0.0f},      /* Metal: centre 0.15 .. 3 ms */
};

/* Where the sweep is for channel c at the end of this block, -1 .. 1. phase = that channel's oscillator. */
static float sweep(struct ins_state *s, int c, int shape, uint32_t phase, uint32_t before, float rate_hz, int n)
{
    float v;
    switch (shape) {
    case L_TRI:
        return tri(phase);
    case L_LOW:                              /* a triangle bent so it spends longer at the bottom */
        v = tri(phase);
        return v - 0.35f * (1.0f - v * v);
    case L_EASE:                             /* a sine pushed toward its ends: the reel slows as it turns round */
        v = sine(phase);
        return v * (1.5f - 0.5f * v * v);
    case L_LAMP: {                           /* a bulb: brightens quickly, cools slowly */
        float want = 0.5f + 0.5f * sine(phase), t = (float)n / FS;
        float k = t * (want > s->lamp[c] ? 60.0f : 14.0f) * (0.4f + rate_hz * 0.25f);
        s->lamp[c] += clampf(k, 0.0f, 1.0f) * (want - s->lamp[c]);
        return 2.0f * s->lamp[c] * s->lamp[c] - 1.0f;
    }
    case L_STEPS: {                          /* a new random value four times a cycle, reached in about 4 ms */
        if ((phase >> 30) != (before >> 30) || !s->primed)
            s->held[c] = rnd(&s->rng);
        float k = (float)n * (1.0f / (0.004f * FS));
        s->glide[c] += clampf(k, 0.0f, 1.0f) * (s->held[c] - s->glide[c]);
        return s->glide[c];
    }
    default:
        return sine(phase);
    }
}

static void phaser(struct ins_state *s, const struct ph_model *m, float **ch, int n, const float lfo[2], float dry,
                   float wet)
{
    float centre = 150.0f * exp2_f(4.5f * s->manual), fb = s->fb * m->fb, inv_n = 1.0f / (float)n;
    /* Vibe: its lowest stage sits near 20 Hz and turns everything above it over, so the wet path goes in upside
       down: the bass stays in phase with the dry signal and the moving cancellation is in the mids */
    if (m->spread) {
        wet = -wet;
        fb = -fb;
    }
    int freqs = m->spread ? 4 : 1;
    for (int c = 0; c < 2; c++) {
        float *x = ch[c];
        if (!x)
            continue;
        float a[4], da[4];
        for (int k = 0; k < freqs; k++) {
            float f = centre * exp2_f(m->octaves * s->depth * lfo[c]) * (m->spread ? vibe_ratio[k] : 1.0f);
            float t = PI_F * clampf(f, 20.0f, 10000.0f) / FS;
            t = t * (15.0f - t * t) / (15.0f - 6.0f * t * t);                /* tan */
            float to = (t - 1.0f) / (t + 1.0f);
            a[k] = s->primed ? s->cur[c][k] : to;
            da[k] = (to - a[k]) * inv_n;
            s->cur[c][k] = to;
        }
        float *z = s->ap[c], loop = s->loop[c];
        for (int i = 0; i < n; i++) {
            float in = x[i], v = in + fb * loop;
            if (m->grit)
                v = sat(v * 1.3f) * (1.0f / 1.3f);
            for (int k = 0; k < freqs; k++)
                a[k] += da[k];
            for (int k = 0; k < m->stages; k++) {
                float ak = a[k & (freqs - 1)], y = ak * v + z[k];
                z[k] = v - ak * y;
                v = y;
            }
            loop = sat(v);
            x[i] = dry * in + wet * v;
        }
        s->loop[c] = loop;
    }
}

static void flanger(struct ins_state *s, const struct fl_model *m, float **ch, int n, const float lfo[2], float dry,
                    float wet)
{
    float inv_n = 1.0f / (float)n, fb = s->fb * m->fb;
    float base = m->min_ms * exp2_f(m->manual_oct * s->manual);     /* Manual: the delay the sweep is centred on */
    uint32_t w0 = s->w;
    for (int c = 0; c < 2; c++) {
        float *x = ch[c];
        if (!x)
            continue;
        float ms = m->through ? 4.0f * (1.0f + s->depth * lfo[c]) + (s->manual - 0.5f) * 3.0f
                              : base * exp2_f(m->octaves * s->depth * lfo[c]);
        float to = clampf(ms * (FS / 1000.0f), 1.0f, (float)(INS_LINE - 4));
        float d = s->primed ? s->cur[c][0] : to, dd = (to - d) * inv_n;
        s->cur[c][0] = to;
        /* the wet path's low-pass: fixed, or closing as the delay grows (a bucket brigade's clock) */
        float hz = m->tone > 0.0f ? m->tone / (1.0f + m->track * ms * 0.35f) : 0.0f;
        float k = hz > 0.0f ? clampf(2.0f * PI_F * hz / FS, 0.0f, 1.0f) : 1.0f;
        float *line = s->line[c], loop = s->loop[c], tone = s->tone[c];
        uint32_t w = w0;
        for (int i = 0; i < n; i++) {
            float in = x[i];
            line[w & (INS_LINE - 1)] = hz > 0.0f ? sat(in + fb * loop) : in + fb * sat(loop);
            d += dd;
            int whole = (int)d;
            float frac = d - (float)whole;
            float y0 = line[(w - (uint32_t)whole) & (INS_LINE - 1)], y1 = line[(w - (uint32_t)whole - 1u) & (INS_LINE - 1)];
            float y = y0 + frac * (y1 - y0);
            tone += k * (y - tone);
            loop = tone;
            float direct = m->through ? line[(w - 192u) & (INS_LINE - 1)] : in;
            x[i] = dry * direct + wet * tone;
            w++;
        }
        s->loop[c] = loop;
        s->tone[c] = tone;
    }
    s->w = w0 + (uint32_t)n;
}

static void gate(struct ins_state *s, const struct ins_set *p, float **ch, int n)
{
    /* the knobs, worked out once a block */
    float thresh = exp2_f(-11.0f * (1.0f - clampf(p->thresh, 0.0f, 1.0f)));     /* full scale down to about -66 dB */
    float att_ms = 0.1f * exp2_f(11.0f * clampf(p->attack, 0.0f, 1.0f));        /* 0.1 .. 205 ms */
    float rel_ms = 2.0f * exp2_f(9.97f * clampf(p->release, 0.0f, 1.0f));       /* 2 ms .. 2 s */
    float hold_ms = 500.0f * clampf(p->hold, 0.0f, 1.0f);
    float floor_g = clampf(p->floor, 0.0f, 1.0f);
    float mix = clampf(p->mix, 0.0f, 1.0f);
    /* one-pole per sample: about 63 % of the way in the stated time */
    float ka = clampf(1000.0f / (att_ms * FS), 0.0f, 1.0f);
    float kr = clampf(1000.0f / (rel_ms * FS), 0.0f, 1.0f);
    float per_sample_ms = 1000.0f / FS;
    float env = s->env, g = s->gain, hold_left = s->hold_left;
    int open = s->open;

    for (int i = 0; i < n; i++) {
        float a = ch[0][i] < 0.0f ? -ch[0][i] : ch[0][i];
        if (ch[1]) {
            float b = ch[1][i] < 0.0f ? -ch[1][i] : ch[1][i];
            if (b > a)
                a = b;
        }
        env = a > env ? a : env + 0.004f * (a - env);        /* rises at once, falls back over about 5 ms, so the
                                                                gate can actually shut on a quick drop */
        if (env >= thresh) {
            open = 1;
            hold_left = hold_ms;
        } else if (open) {
            hold_left -= per_sample_ms;
            if (hold_left <= 0.0f)
                open = 0;
        }
        float target = open ? 1.0f : floor_g;
        g += (target > g ? ka : kr) * (target - g);
        float gain = 1.0f - mix + mix * g;                   /* Mix blends the ungated pad back in */
        ch[0][i] *= gain;
        if (ch[1])
            ch[1][i] *= gain;
    }
    s->env = env;
    s->gain = g;
    s->hold_left = hold_left;
    s->open = (uint8_t)open;
}

/* LXR Drive / Ring Mod: Drive (or Freq) and Mix run from the last block's value to this one's in 8-sample pieces, so an LFO
 * on them does not step (LXR 0n, Roi's choice by ear). Values at rest take the whole block in one go, as before.
 * s->depth and s->mix hold the last values; these two types use them for nothing else. */
static void lxr_glide(struct ins_state *s, const struct ins_set *p, float *l, float *r, int n)
{
    float rate = s->primed ? s->depth : p->rate, mix = s->primed ? s->mix : p->mix;
    float dr = p->rate - rate, dm = p->mix - mix;
    int step = dr == 0.0f && dm == 0.0f ? n : 8;
    for (int i = 0; i < n; i += step) {
        int m = n - i < step ? n - i : step;
        float at = (float)(i + m) / (float)n;
        float v = i + m == n ? p->rate : rate + dr * at, x = i + m == n ? p->mix : mix + dm * at;
        if (p->type == INS_LXR_DRV)
            lxr_drv_block(&s->ldrv, p->model, v, p->depth, p->manual, p->fb, x, l + i, r ? r + i : 0, m);
        else
            lxr_rm_block(&s->lrm, p->model, v, x, l + i, r ? r + i : 0, m);
    }
    s->depth = p->rate;
    s->mix = p->mix;
    s->primed = 1;
}

void ins_render(struct ins_state *s, const struct ins_set *p, float *l, float *r, int n)
{
    if (n <= 0 || p->type == INS_OFF || p->type >= INS_TYPES)
        return;
    if (p->type == INS_TRANS) {                              /* transient.c: its own state, no delay line */
        ts_block(&s->ts, &p->ts, l, r, n);
        s->primed = 1;
        return;
    }
    if (p->type == INS_GATE) {                               /* no oscillator, no delay line, no smoothed knobs */
        float *gch[2] = {l, r};
        gate(s, p, gch, n);
        s->primed = 1;
        return;
    }
    if (p->type == INS_LXR_DRV || p->type == INS_RINGMOD) {
        lxr_glide(s, p, l, r, n);
        return;
    }
    if (!s->primed) {
        s->depth = p->depth;
        s->manual = p->manual;
        s->fb = p->fb;
        s->mix = p->mix;
        s->rng = 0x1f0c0de5u;
    } else {
        s->depth += 0.3f * (p->depth - s->depth);
        s->manual += 0.3f * (p->manual - s->manual);
        s->fb += 0.3f * (p->fb - s->fb);
        s->mix += 0.3f * (p->mix - s->mix);
    }
    float hz = 0.03f * exp2_f(8.5f * clampf(p->rate, 0.0f, 1.0f));
    uint32_t before = s->phase, offset = (uint32_t)(clampf(p->spread, 0.0f, 1.0f) * 2147483648.0f);
    s->phase += (uint32_t)(hz * (4294967296.0f / FS) * (float)n);

    int shape = p->type == INS_PHASER ? ph_models[p->model < PH_MODELS ? p->model : 0].lfo
                                      : fl_models[p->model < FL_MODELS ? p->model : 0].lfo;
    float lfo[2];
    lfo[0] = sweep(s, 0, shape, s->phase, before, hz, n);
    lfo[1] = offset ? sweep(s, 1, shape, s->phase + offset, before + offset, hz, n) : lfo[0];

    /* Mix: both paths at full level in the middle, one fading out toward each end; 4.4 dB off there, which keeps a
       drum loop near its dry loudness on every model (host/render_insert.py prints it) */
    float m = clampf(s->mix, 0.0f, 1.0f), edge = m < 0.5f ? 2.0f * m : 2.0f * (1.0f - m);
    float level = 1.0f - 0.4f * edge, dry = (m < 0.5f ? 1.0f : edge) * level, wet = (m < 0.5f ? edge : 1.0f) * level;

    float *ch[2] = {l, r};
    if (p->type == INS_PHASER)
        phaser(s, &ph_models[p->model < PH_MODELS ? p->model : 0], ch, n, lfo, dry, wet);
    else
        flanger(s, &fl_models[p->model < FL_MODELS ? p->model : 0], ch, n, lfo, dry, wet);
    s->primed = 1;
}

#ifdef __arm__
#include "dyn.h"
#include "macro.h"
#include "lxr_engine.h"
#include "goat.h"
#include "lotar.h"
#include "synkit.h"
#include "instr.h"
void filt_lxr_block(uint8_t *obj, float *l, float *r, int n, const uint8_t *pad, const void *store, uint8_t *mem, int typed);

#define FN(addr) ((addr) | 1u)
typedef int (*b2_setting_fn)(const void *store, unsigned param);
typedef int (*b2_buf_int_fn)(void *buf);
typedef int (*b2_buf_chans_fn)(void *buf, float **left, float **right);
#define fw_setting    ((b2_setting_fn)FN(0x08093e9c))
#define fw_buf_frames ((b2_buf_int_fn)FN(0x0804d8e8))
#define fw_buf_chans  ((b2_buf_chans_fn)FN(0x0804d944))

#define P_INS        0x1b6u
#define P_INS_PH     0x1b7u
#define P_INS_FL     0x1b8u
#define P_INS_RATE   0x1b9u
#define P_INS_MIX    0x1beu
#define P_INS_GATE   0x1c2u
#define P_INS_IN     0x1c7u
#define P_INS_TR     0x170u
#define ENGINE_PTR   (*(const volatile uint32_t *)(0x2400a9c0u + 0x9a74u))
#define INPUT_BUS_AT (0x128e0u + 0x1583cu)
#define APP_PADS     (0x24020088u + 0x1840u)
#define APP_MUTED(q) (*(const volatile uint8_t *)(0x24020088u + 0x8a88u + ((q) >> 2) * 0x78u + ((q) & 3u) * 0x18u + 0xdu))

struct b2_fw_buf {
    int32_t cap, len;
    float *l, *r;
    uint8_t silent, stereo;
};

#include "env2.h"
float env2_mod_sum_b2(uint8_t *mem, const void *store, unsigned q, unsigned pid);
void env2_mod_list_b2(uint8_t *mem, const void *store, unsigned q, const uint16_t *pid, unsigned n, float *out);

static unsigned b2_pad_index(const uint8_t *pad)
{
    uint32_t id = *(const uint32_t *)(pad + 0x18);
    return ((id >> 8) & 3u) * 4u + (id & 3u);
}

static float b2_knob(const void *store, unsigned param)
{
    int v = fw_setting(store, param);
    return (float)(v < 0 ? 0 : v > 1000 ? 1000 : v) * 0.001f;
}

static inline float b2_clamp01(float v) { return v < 0.0f ? 0.0f : v > 1.0f ? 1.0f : v; }

static int b2_samples_at(const float *p, int n)
{
    uint32_t a = (uint32_t)p, end = a + 4u * (uint32_t)n;
    return !(a & 3u) && ((a >= 0x20000000u && end <= 0x20020000u) || (a >= 0x24000000u && end <= 0x24080000u)
                         || (a >= 0xc0000000u && end <= 0xc4000000u));
}

static void b2_add_input(const struct ins_set *p, float *l, float *r, int n)
{
    uint32_t engine = ENGINE_PTR;
    if ((engine & 3u) || engine < 0x24000000u || engine >= 0x24080000u - INPUT_BUS_AT - sizeof(struct b2_fw_buf))
        return;
    const volatile struct b2_fw_buf *bus = (const volatile struct b2_fw_buf *)(engine + INPUT_BUS_AT);
    int bn = bus->len ? bus->len : bus->cap;
    const float *il = bus->l, *ir = bus->stereo ? bus->r : il;
    if (bus->silent || bn <= 0 || bn > 1024 || !b2_samples_at(il, bn) || !b2_samples_at(ir, bn))
        return;
    if (bn < n)
        n = bn;
    const float *a = p->input == IN_RIGHT ? ir : il;
    const float *b2 = p->input == IN_LEFT ? il : ir;
    for (int i = 0; i < n; i++) {
        l[i] += a[i];
        if (r)
            r[i] += b2[i];
    }
}

/* The modulated knobs of LXR Drive / Ring Mod. The tick reaches a pad once in 16 blocks (43 ms), so an LFO on them
 * stepped; insert_process_b2 reads them again every block. */
static void b2_lxr_mod(struct ins_set *p, const void *store, uint8_t *mb, unsigned q)
{
    unsigned id = p->type == INS_LXR_DRV ? P_INS_LD_DRIVE : P_INS_RM_FREQ;
    p->rate = b2_clamp01(b2_knob(store, id) + env2_mod_sum_b2(mb, store, q, id));
    p->mix = b2_clamp01(b2_knob(store, P_INS_MIX) + env2_mod_sum_b2(mb, store, q, P_INS_MIX));
}

void insert_tick_b2(struct ins_bank *b, uint8_t *mb, struct lxr_state *lst)
{
    unsigned q = b ? (b->scan++ & 15u)
                   : (mb ? (((volatile struct dyn_state *)(mb + DYN_STATE_OFFSET))->lxr_scan++ & 15u) : 0u);
    const void *store = (const void *)(APP_PADS + (q >> 2) * 0xf0u + (q & 3u) * 0x30u);
    int muted = APP_MUTED(q);
    if (lst && mb)
        lxr_sync_pad_b2(mb, lst, q, store, muted);
    if (mb && (muted || DYN_LXR_VOICE(mb)[q] != GOAT_MODEL))
        goat_quiet(goat_of(mb), q);                     /* nothing renders it now: its hits must not wait and come back later */
    if (mb && (muted || DYN_LXR_VOICE(mb)[q] != LOTAR_MODEL))
        lotar_quiet(lotar_of(mb), q);
    if (!b)
        return;
    struct ins_set *p = &b->set[q];
    unsigned type = (unsigned)fw_setting(store, P_INS);
    if (type >= INS_TYPES)
        type = INS_OFF;
    unsigned in = (unsigned)fw_setting(store, P_INS_IN);
    if (in >= IN_SOURCES || muted)
        in = IN_OFF;
    p->input = (uint8_t)in;
    if (type == INS_OFF) {
        p->type = INS_OFF;
        b->st[q].type = INS_OFF;
        return;
    }
    unsigned model = 0, models = 1;
    if (type == INS_PHASER) {
        model = (unsigned)fw_setting(store, P_INS_PH);
        models = PH_MODELS;
    } else if (type == INS_FLANGER) {
        model = (unsigned)fw_setting(store, P_INS_FL);
        models = FL_MODELS;
    } else if (type == INS_LXR_DRV) {
        model = (unsigned)fw_setting(store, P_INS_LD_MODEL);
        models = LXR_DRV_MODELS;
    } else if (type == INS_RINGMOD) {
        model = (unsigned)fw_setting(store, P_INS_RM_WAVE);
        models = LXR_RM_WAVES;
    }
    p->model = (uint8_t)(model < models ? model : 0);
    if (type == INS_TRANS) {
        int m = fw_setting(store, P_INS_TR);
        p->ts.model = (uint32_t)(m >= 0 && m < TS_MODELS ? m : TS_DIFFER);
        int a = fw_setting(store, P_INS_TR + 1), su = fw_setting(store, P_INS_TR + 2);
        p->ts.attack = (float)(a < -1000 ? -1000 : a > 1000 ? 1000 : a) * 0.001f;
        p->ts.sustain = (float)(su < -1000 ? -1000 : su > 1000 ? 1000 : su) * 0.001f;
        p->ts.speed = b2_knob(store, P_INS_TR + 3);
        p->ts.length = b2_knob(store, P_INS_TR + 4);
        int o = fw_setting(store, P_INS_TR + 5);
        o = o < -12000 ? -12000 : o > 12000 ? 12000 : o;
        p->ts.output = 0.5f + (float)o * (1.0f / 24082.4f);
        p->ts.mix = b2_knob(store, P_INS_TR + 6);
        p->type = (uint8_t)type;
        return;
    }
    p->mix = b2_knob(store, P_INS_MIX);
    if (type != INS_GATE)
        p->mix = b2_clamp01(p->mix + env2_mod_sum_b2(mb, store, q, P_INS_MIX));
    if (type == INS_GATE) {
        p->mix = 1.0f;
        p->thresh = b2_knob(store, P_INS_GATE);
        p->attack = b2_knob(store, P_INS_GATE + 1);
        p->hold = b2_knob(store, P_INS_GATE + 2);
        p->release = b2_knob(store, P_INS_GATE + 3);
        p->floor = b2_knob(store, P_INS_GATE + 4);
    } else if (type == INS_LXR_DRV) {
        p->rate   = b2_clamp01(b2_knob(store, P_INS_LD_DRIVE) + env2_mod_sum_b2(mb, store, q, P_INS_LD_DRIVE));
        p->depth  = b2_knob(store, P_INS_LD_COLOR);
        p->manual = b2_knob(store, P_INS_LD_TONE);
        p->fb     = b2_knob(store, P_INS_LD_OUT);
    } else if (type == INS_RINGMOD) {
        p->rate   = b2_clamp01(b2_knob(store, P_INS_RM_FREQ) + env2_mod_sum_b2(mb, store, q, P_INS_RM_FREQ));
    } else {
        p->rate = b2_knob(store, P_INS_RATE);
        p->depth = b2_clamp01(b2_knob(store, P_INS_RATE + 1) + env2_mod_sum_b2(mb, store, q, P_INS_RATE + 1));
        p->manual = b2_knob(store, P_INS_RATE + 2);
        p->fb = b2_knob(store, P_INS_RATE + 3);
        p->spread = b2_knob(store, P_INS_RATE + 4);
    }
    p->type = (uint8_t)type;
}

void insert_cmd_b2(uint8_t *mb, struct lxr_state *lst, const uint8_t *pad, uint8_t *cmd)
{
    if (!mb || !lst || !pad || !cmd)
        return;
    uint8_t op = cmd[0];
    /* Class A note-on/off opcodes in FUN_080596b0 (0x0805971c jump table):
     *   0x02 = Keys / Pads tap / Play button Note-On (shared queue -> check pad_id @ +0x08)
     *   0x03 = Keys / Pads Note-Off (shared queue -> check pad_id @ +0x08)
     *   0x05 = MIDI In chromatic Note-On, 0x06 = MIDI Note-Off
     *   0x11 = Sequencer / Arp Note-On (shared queue -> check pad_id @ +0x08)
     *   0x18 = MIDI / Pad trigger (root note 60, vel @ +0x10)
     *   0x8b = One-shot pad trigger (root note 60, vel 100) */
    int is_off = (op == 0x03u || op == 0x06u);
    if (!is_off && op != 0x02u && op != 0x05u && op != 0x11u && op != 0x18u && op != 0x8bu)
        return;
    if ((op == 0x02u || op == 0x03u || op == 0x11u) && *(const uint32_t *)(cmd + 0x08) != *(const uint32_t *)(pad + 0x18))
        return;
    /* Stock @0x0805a7e4 / 0x0805a7b8: MIDI In Note-On/Off (0x05/0x06) only fire when [pad + 0xf4] != 0 */
    if ((op == 0x05u || op == 0x06u) && *(const uint32_t *)(pad + 0xf4) == 0u)
        return;
    unsigned q = b2_pad_index(pad);
    if (q >= 16u)
        return;
    unsigned voice = DYN_LXR_VOICE(mb)[q];
    if (voice == 0u || voice > LOTAR_MODEL)
        return;
    struct env2_state *e2 = (struct env2_state *)(mb + ENV2_OFFSET);
    if (sk_is(mb, q)) {
        unsigned kn = *(const uint32_t *)(cmd + 0x0c), kv = *(const uint32_t *)(cmd + 0x10);
        if (op == 0x18u || op == 0x8bu)
            kn = 60u;                                   /* the pad: slot 1 */
        if (op == 0x8bu || kv == 0u)
            kv = 100u;
        if (!is_off)
            *(volatile uint16_t *)(0x2405ff70u + 14u) |= (uint16_t)(1u << q);
        sk_note(mb, lst, q, kn, kv > 127u ? 127u : kv, is_off);
        if (!is_off)
            lxr_note_mod_b2(lst, q, (const void *)(APP_PADS + (q >> 2) * 0xf0u + (q & 3u) * 0x30u), 60u, (uint8_t)(kv > 127u ? 127u : kv));
        cmd[0] = 0u;
        return;
    }
    if (is_off) {
        if (voice == LOTAR_MODEL) {
            unsigned off_note = (op == 0x03u || op == 0x06u) ? *(const uint32_t *)(cmd + 0x0c) : 0u;
            lotar_note_off(lotar_of(mb), q, off_note);
        }
        if (e2->magic == ENV2_MAGIC)
            env2_voice_release_b2(e2, q, 0);
        cmd[0] = 0u;
        return;
    }
    unsigned note = 60u, vel = 100u;
    if (op == 0x02u || op == 0x05u || op == 0x11u) {
        note = *(const uint32_t *)(cmd + 0x0c);
        vel  = *(const uint32_t *)(cmd + 0x10);
        if (note == 0u) note = 60u;
        if (vel == 0u)  vel  = 100u;
    } else if (op == 0x18u) {
        vel = *(const uint32_t *)(cmd + 0x10);
        if (vel == 0u) vel = 100u;
    }
    if (note > 127u) note = 127u;
    if (vel > 127u)  vel  = 127u;
    const void *store = (const void *)(APP_PADS + (q >> 2) * 0xf0u + (q & 3u) * 0x30u);
    if (voice == GOAT_MODEL) {                                           /* Poly Mode: Mono or Poly 2 (goat.c allows no more) */
        float mod[GM_COUNT];
        lxr_note_mod_b2(lst, q, store, (uint8_t)note, (uint8_t)vel);     /* first: this hit's VEL and KEY */
        env2_mod_list_b2(mb, store, q, goat_mod_ids, GM_COUNT, mod);
        goat_note(goat_of(mb), q, note, vel, 1 + (fw_setting(store, 0xa0u) > 0), mod);
    } else if (voice == LOTAR_MODEL) {
        float mod[LM_COUNT];
        IN(mb)->lotar_hits++;
        lxr_note_mod_b2(lst, q, store, (uint8_t)note, (uint8_t)vel);
        env2_mod_list_b2(mb, store, q, lotar_mod_ids, LM_COUNT, mod);
        lotar_note(lotar_of(mb), q, note, vel, 1 + (fw_setting(store, 0xa0u) > 0), mod);
    } else {
        lxr_trigger(lst, q, voice, (uint8_t)note, (uint8_t)vel);
        lxr_note_mod_b2(lst, q, store, (uint8_t)note, (uint8_t)vel);
    }
    *(volatile uint16_t *)(0x2405ff70u + 14u) |= (uint16_t)(1u << q);   /* DUCK_TRIGS: retrigger LFO 2/3 */
    if (e2->magic == ENV2_MAGIC) {
        e2->v[q][0]._hdr = 0u;
        env2_voice_start_b2(e2, q, 0);
    }
    cmd[0] = 0u; /* consumed by LXR: prevent stock from spawning a sample voice */
}

void insert_process_b2(struct ins_bank *b, uint8_t *mb, struct lxr_state *lst, uint8_t *pad, void *buf, int cls)
{
    unsigned q = b2_pad_index(pad);
    if (mb)
        macro_fx_apply_b2(mb, pad, q, cls);
    if (!buf)
        return;
    const struct ins_set *p = b ? &b->set[q] : 0;
    const struct lxr_head *h = (const struct lxr_head *)lst;
    int lxr_on = h && h->magic == LXR_MAGIC && ((h->active_mask >> q) & 1u);
    if ((!p || (p->type == INS_OFF && p->input == IN_OFF)) && !lxr_on)
        return;
    float *li = 0, *ri = 0;
    int ni = fw_buf_frames(buf);
    fw_buf_chans(buf, &li, &ri);
    if (p && p->input != IN_OFF && li && ni > 0)
        b2_add_input(p, li, ri, ni);
    if (lxr_on && li && ni > 0 && mb) {
        unsigned v = DYN_LXR_VOICE(mb)[q];
        if (v >= 1u && v <= LOTAR_MODEL) {
            const void *store = (const void *)(APP_PADS + (q >> 2) * 0xf0u + (q & 3u) * 0x30u);
            lxr_block_update_b2(mb, lst, q, pad, store, (uint32_t)ni);
            if (sk_is(mb, q)) {
                sk_render(mb, lst, q, store, li, ri, ni);
                filt_lxr_block(lxr_filt_obj_b2(lst, q), li, ri, ni, pad, store, mb, 1);    /* the pad's Fidelity */
            } else if (v == GOAT_MODEL) {
                lxr_sync_pad_b2(mb, lst, q, store, 0);
                float mod[GM_LIVE];
                env2_mod_list_b2(mb, store, q, goat_mod_ids, GM_LIVE, mod);
                goat_render(goat_of(mb), q, lxr_gain_b2(lst, q), li, ri, ni, mod);
                filt_lxr_block(lxr_filt_obj_b2(lst, q), li, ri, ni, pad, store, mb, 0);    /* the pad's own filter */
            } else if (v == LOTAR_MODEL) {
                lxr_sync_pad_b2(mb, lst, q, store, 0);
                float mod[LM_LIVE];
                env2_mod_list_b2(mb, store, q, lotar_mod_ids, LM_LIVE, mod);
                lotar_render(lotar_of(mb), q, lxr_gain_b2(lst, q), li, ri, ni, mod);
                float pk = 0.0f;
                for (int i = 0; i < ni; i++) {
                    float a = li[i] < 0.0f ? -li[i] : li[i];
                    if (a > pk) pk = a;
                }
                if (pk > 0.0001f)
                    IN(mb)->lotar_peak = (uint16_t)(pk * 100.0f);
                filt_lxr_block(lxr_filt_obj_b2(lst, q), li, ri, ni, pad, store, mb, 0);    /* the pad's own filter */
            } else {
                lxr_sync_pad_b2(mb, lst, q, store, 0);
                lxr_render_voice(lst, q, v, li, ri, ni);
                filt_lxr_block(lxr_filt_obj_b2(lst, q), li, ri, ni, pad, store, mb,
                               lxr_get_param_b2(mb, lst, q, P_LXR_FLT) != (int)LXR_FLT_BB);
            }
        }
    }
    if (!p || p->type == INS_OFF)
        return;
    struct ins_state *s = &b->st[q];
    if (s->type != p->type || s->model != p->model) {
        for (unsigned i = 0; i < sizeof *s / 4u; i++)
            ((volatile uint32_t *)s)[i] = 0;
        s->type = p->type;
        s->model = p->model;
    }
    if (mb && (p->type == INS_LXR_DRV || p->type == INS_RINGMOD))
        b2_lxr_mod(&b->set[q], (const void *)(APP_PADS + (q >> 2) * 0xf0u + (q & 3u) * 0x30u), mb, q);
    if (li && ni > 0)
        ins_render(s, p, li, ri, ni);
}
#endif
