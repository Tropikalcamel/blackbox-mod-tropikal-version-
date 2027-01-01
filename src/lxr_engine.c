/*
 * lxr_engine.c - Blackbox Bank 2 entry point for Erica Synths LXR-02 6-voice drum synth DSP
 *
 * Copyright (C) 2012-2026 Erica Synths (upstream LXR-02 DSP, GPL-3.0-only)
 *
 * Pure Bank 2 leaf module:
 * - Zero .bss / zero .data (all mutable state lives in struct lxr_state in SDRAM DYN_LXR).
 * - Never calls into Bank 1 or libm/libc.
 * - Renders 256-frame Blackbox blocks as 8 x 32-sample LXR sub-blocks at 48 kHz.
 */
#include "rack.h"
#include <stdint.h>
#include "dyn.h"
#include "env2.h"
#include "lxr_engine.h"
#include "goat.h"
#include "lotar.h"
#include "synkit.h"
#include "lxr/lxr_ctx.h"

#define FN(addr) ((addr) | 1u)
typedef void (*lxr_reg_list_fn)(void *table, int param, const char *label, const char *const *names, int count,
                                const char *xml);
typedef void (*lxr_reg_num_fn)(void *table, int param, int type, const char *label, int min, int max, const char *xml);
typedef int  (*lxr_setting_fn)(const void *store, unsigned param);
typedef void (*lxr_store_set_fn)(void *store, unsigned param, int val);
typedef void (*lxr_xml_open_fn)(void *prn, const char *name, int compact);
typedef void (*lxr_xml_close_fn)(void *prn, int compact);
typedef void (*lxr_xml_print_fn)(void *prn, const char *fmt, ...);
typedef void *(*lxr_xml_first_fn)(void *node, const char *name);
typedef void *(*lxr_xml_next_fn)(void *node, const char *name);
typedef void *(*lxr_xml_attr_fn)(void *el, const char *name);
typedef int   (*lxr_xml_qint_fn)(void *attr, int *out);
#define fw_reg_list  ((lxr_reg_list_fn)FN(0x0808c0d8))
#define fw_reg_num   ((lxr_reg_num_fn)FN(0x0808c12c))
#define fw_setting   ((lxr_setting_fn)FN(0x08093e9c))
#define fw_store_set ((lxr_store_set_fn)FN(0x08093ecc))
#define fw_xml_open  ((lxr_xml_open_fn)FN(0x0804b810))
#define fw_xml_close ((lxr_xml_close_fn)FN(0x0804b30c))
#define fw_xml_print ((lxr_xml_print_fn)FN(0x0804b1c4))
#define fw_xml_first ((lxr_xml_first_fn)FN(0x08049ea4))
#define fw_xml_next  ((lxr_xml_next_fn)FN(0x08049f10))
#define fw_xml_attr  ((lxr_xml_attr_fn)FN(0x0804a4c4))
#define fw_xml_qint  ((lxr_xml_qint_fn)FN(0x0804a03c))

#define LXR_TYPE_INT     1
#define LXR_TYPE_PCT     8
#define LXR_TYPE_SIGNED  12     /* Pitch's: "+0.30", steps of 10, holds at 0. Type 9 (+-100 %) has its range built in: the needle ran wrong past 1000 */

_Static_assert(sizeof(struct lxr_state) <= DYN_LXR_PADS_BYTES, "struct lxr_state exceeds DYN_LXR_PADS_BYTES (16 KB)");
_Static_assert(sizeof(struct lxr_cfg_cache) <= DYN_LXR_CFG_BYTES, "struct lxr_cfg_cache exceeds its area");

float env2_mod_sum_b2(uint8_t *mem, const void *store, unsigned q, unsigned pid);

const uint16_t lxr_ids[P_LXR_COUNT] = {
    P_LXR_WAVE, P_LXR_FM_AMT, P_LXR_FM_FRQ, P_LXR_FM_WAV,
    P_LXR_P_AMT, P_LXR_P_DEC, P_LXR_CLICK, P_LXR_DRIVE,
    P_LXR_PWM, P_LXR_CLK_NUM, P_LXR_SNAP, P_LXR_FLT, P_LXR_MOD, P_LXR_DECIM,
    P_LXR_COARSE, P_LXR_RPT, P_LXR_FM2_WAV, P_LXR_NOI_FRQ, P_LXR_OSC_NOI,
    P_LXR_P_SLP, P_LXR_FLT_DRV
};

const int16_t lxr_def[P_LXR_COUNT] = {
    0, 0, 300, 0, 300, 250, 200, 0, 500, 2, 500, 6, 0, 0,
    48, 0, 0, 96, 500, 500, 320
};

const int16_t lxr_min[P_LXR_COUNT] = {
    0, 0, 0, 0, -1000, 0, 0, 0, 0, 0, 0, 0, 0, 0,
    0, 0, 0, 0, 0, 0, 0
};

const int16_t lxr_max[P_LXR_COUNT] = {
    5, 1000, 1000, 5, 2000, 1000, 1000, 1000, 1000, 15, 1000, 6, 1000, 1000,
    127, 7, 5, 127, 1000, 1000, 1000
};

int lxr_param_idx(unsigned pid)
{
    if (pid == P_LXR_FM2_FRQ)
        return 13; /* Cymbal/HiHat FM2 Freq aliases slot 13 (Drum Decim) */
    for (unsigned i = 0; i < P_LXR_COUNT; i++)
        if (lxr_ids[i] == pid)
            return (int)i;
    return -1;
}

void lxr_register(void *table)
{
    static const char *const lxr_models[9] = {"Off", "Drum 1", "Drum 2", "Drum 3", "Snare", "Cymbal", "HiHat", "GOAT", "Lotar"};
    static const char *const lxr_waves[6]  = {"Sine", "Tri", "Saw", "Rect", "Noise", "PWM"};
    static const char *const lxr_flts[7]   = {"LP", "HP", "BP", "Notch", "Peak", "LP2", "BB"};
    static const char *const lxr_clks[16]  = {
        "Snap", "Offset", "Clk 1", "Clk 2", "Clk 3", "Clk 4", "Clk 5", "Clk 6",
        "Clk 7", "Clk 8", "Clk 9", "Clk 10", "Clk 11", "Clk 12", "Clk 13", "Clk 14"
    };
    fw_reg_list(table, P_LXR_VOICE,   "Model:",   lxr_models, 9, "lxrvoice");
    fw_reg_list(table, P_LXR_WAVE,    "WAVE:",    lxr_waves,  6, "lxrwave");
    fw_reg_num(table,  P_LXR_FM_AMT,  LXR_TYPE_PCT,     "FM AMT:",  0, 1000, "lxrfmamt");
    fw_reg_num(table,  P_LXR_FM_FRQ,  LXR_TYPE_PCT,     "FM FRQ:",  0, 1000, "lxrfmfrq");
    fw_reg_list(table, P_LXR_FM_WAV,  "FM WAV:",  lxr_waves,  6, "lxrfmwav");
    fw_reg_num(table,  P_LXR_P_AMT,   LXR_TYPE_SIGNED,  "P.AMT:",  -1000, 2000, "lxrpamt");
    fw_reg_num(table,  P_LXR_P_DEC,   LXR_TYPE_PCT,     "P.DEC:",   0, 1000, "lxrpdec");
    fw_reg_num(table,  P_LXR_CLICK,   LXR_TYPE_PCT,     "CLICK:",   0, 1000, "lxrclick");
    fw_reg_num(table,  P_LXR_DRIVE,   LXR_TYPE_PCT,     "DRIVE:",   0, 1000, "lxrdrive");
    fw_reg_num(table,  P_LXR_PWM,     LXR_TYPE_PCT,     "PWM:",     0, 1000, "lxrpwm");
    fw_reg_list(table, P_LXR_CLK_NUM, "CLK#:",    lxr_clks,   16,   "lxrclknum");
    fw_reg_num(table,  P_LXR_SNAP,    LXR_TYPE_PCT,     "CLK SPD:", 0, 1000, "lxrsnap");
    fw_reg_list(table, P_LXR_FLT,     "FLT TYP:", lxr_flts,   7, "lxrflt");
    fw_reg_num(table,  P_LXR_MOD,     LXR_TYPE_PCT,     "MOD:",     0, 1000, "lxrmod");
    fw_reg_num(table,  P_LXR_DECIM,   LXR_TYPE_PCT,     "DECIM:",   0, 1000, "lxrdecim");
    fw_reg_num(table,  P_LXR_COARSE,  LXR_TYPE_INT,     "COARSE:",  0, 127,  "lxrcoarse");
    fw_reg_num(table,  P_LXR_RPT,     LXR_TYPE_INT,     "RPT:",     0, 7,    "lxrrpt");
    fw_reg_list(table, P_LXR_FM2_WAV, "FM2 WAV:", lxr_waves,  6, "lxrfm2wav");
    fw_reg_num(table,  P_LXR_NOI_FRQ, LXR_TYPE_INT,     "NOI FRQ:", 0, 127,  "lxrnoifrq");
    fw_reg_num(table,  P_LXR_OSC_NOI, LXR_TYPE_PCT,     "OSC/NOI:", 0, 1000, "lxroscnoi");
    fw_reg_num(table,  P_LXR_FM2_FRQ, LXR_TYPE_PCT,     "FM2 FRQ:", 0, 1000, "lxrfm2frq");
    fw_reg_num(table,  P_LXR_P_SLP,   LXR_TYPE_PCT,     "P.SLP:",   0, 1000, "lxrpslp");
    fw_reg_num(table,  P_LXR_FLT_DRV, LXR_TYPE_PCT,     "FLT DRV:", 0, 1000, "lxrfltdrv");
}

void lxr_reset_pad_b2(struct lxr_state *st, unsigned q)
{
    if (!st || q >= 16u)
        return;
    if (st->magic != LXR_MAGIC)
        lxr_init(st);
    for (unsigned i = 0; i < P_LXR_COUNT; i++)
        st->pad_p[q][i] = lxr_def[i];
}

static void lxr_flush_cfg(uint8_t *mem, struct lxr_state *st, unsigned q)
{
    if (!mem || !st || q >= 16u)
        return;
    struct lxr_cfg_cache *cfg = (struct lxr_cfg_cache *)(mem + DYN_LXR_CFG_OFFSET);
    if (cfg->magic != LXR_MAGIC || !(cfg->valid_mask & (1u << q)))
        return;
    for (unsigned i = 0; i < P_LXR_COUNT; i++)
        st->pad_p[q][i] = cfg->pad_p[q][i];
    cfg->valid_mask = (uint16_t)(cfg->valid_mask & ~(1u << q));
}

int lxr_get_param_b2(uint8_t *mem, struct lxr_state *st, unsigned q, unsigned pid)
{
    if (q >= 16u)
        return 0;
    if (pid == P_LXR_VOICE)
        return mem ? (int)DYN_LXR_VOICE(mem)[q] : 0;
    int idx = lxr_param_idx(pid);
    if (idx < 0)
        return 0;
    if (sk_is(mem, q))                                  /* the Synth Kit: its selected slot */
        return SK(mem)->slot[SK(mem)->sel & 7u].k[idx];
    if (mem) {
        const struct lxr_cfg_cache *cfg = (const struct lxr_cfg_cache *)(mem + DYN_LXR_CFG_OFFSET);
        if (cfg->magic == LXR_MAGIC && (cfg->valid_mask & (1u << q)))
            return cfg->pad_p[q][idx];
    }
    if (!st || st->magic != LXR_MAGIC)
        return lxr_def[idx];
    return st->pad_p[q][idx];
}

void lxr_set_param_b2(uint8_t *mem, struct lxr_state *st, unsigned q, unsigned pid, int val)
{
    if (q >= 16u)
        return;
    if (pid == P_LXR_VOICE) {
        if (!mem)
            return;
        if (val < 0) val = 0;
        if (val > (int)LOTAR_MODEL) val = (int)LOTAR_MODEL;
        if (sk_is(mem, q)) {
            if (val) {
                sk_model(mem, SK(mem)->sel, val > LXR_NUM_VOICES ? LXR_NUM_VOICES : (unsigned)val);
                return;
            }
            sk_drop(mem);                               /* the pad gets another mode */
        }
        DYN_LXR_VOICE(mem)[q] = (uint8_t)val;
        if (val != 0) {
            DYN_WANT(mem, DYN_LXR);
            if (val == (int)GOAT_MODEL || val == (int)LOTAR_MODEL)
                DYN_WANT(mem, DYN_PM);
        }
        return;
    }
    int idx = lxr_param_idx(pid);
    if (idx < 0)
        return;
    if (val < lxr_min[idx]) val = lxr_min[idx];
    if (val > lxr_max[idx]) val = lxr_max[idx];
    if (sk_is(mem, q)) {
        SK(mem)->slot[SK(mem)->sel & 7u].k[idx] = (int16_t)val;
        *(volatile uint8_t *)(0x24020088u + 0x8cc4u) = 1u;          /* the project has changes */
        return;
    }
    if (st) {
        if (st->magic != LXR_MAGIC)
            lxr_init(st);
        lxr_flush_cfg(mem, st, q);
        st->pad_p[q][idx] = (int16_t)val;
    } else if (mem) {
        struct lxr_cfg_cache *cfg = (struct lxr_cfg_cache *)(mem + DYN_LXR_CFG_OFFSET);
        if (cfg->magic != LXR_MAGIC) {
            cfg->valid_mask = 0;
            cfg->_pad0 = 0;
            cfg->magic = LXR_MAGIC;
        }
        if (!(cfg->valid_mask & (1u << q))) {
            for (unsigned i = 0; i < P_LXR_COUNT; i++)
                cfg->pad_p[q][i] = lxr_def[i];
            cfg->valid_mask = (uint16_t)(cfg->valid_mask | (1u << q));
        }
        cfg->pad_p[q][idx] = (int16_t)val;
    }
}

static float clamp_unit(int v)
{
    return (float)(v < 0 ? 0 : v > 1000 ? 1000 : v) * 0.001f;
}

static uint8_t flt_mask(uint8_t flt)
{
    static const uint8_t map[7] = {
        1u, /* 0: LP    (FILTER_LP) */
        2u, /* 1: HP    (FILTER_HP) */
        3u, /* 2: BP    (FILTER_BP) */
        5u, /* 3: Notch (FILTER_NOTCH) */
        6u, /* 4: Peak  (FILTER_PEAK) */
        7u, /* 5: LP2   (FILTER_NAIVE_2_POLE) */
        8u, /* 6: BB    (FILTER_OFF: filt_lxr_block does it, filter_dsp.c) */
    };
    return flt < 7u ? map[flt] : 8u;
}

static unsigned lxr_kind(unsigned model)
{
    if (model >= 1u && model <= 3u) return 1u;
    if (model >= 4u && model <= 6u) return model;
    return 0u;
}

static void lxr_ensure_voice(struct lxr_state *st, unsigned q, unsigned model)
{
    unsigned kind = lxr_kind(model);
    if (!st || q >= 16u || kind == 0u)
        return;
    if (st->voice_type[q] == kind)
        return;
    uint32_t *w = (uint32_t *)&st->voice[q];
    for (unsigned i = 0; i < sizeof(st->voice[q]) / 4u; i++)
        w[i] = 0u;
    if (kind == 1u)      lxr_drum_init_one(&st->voice[q].drum);
    else if (kind == 4u) lxr_snare_init_one(&st->voice[q].snare);
    else if (kind == 5u) lxr_cymbal_init_one(&st->voice[q].cymbal);
    else                 lxr_hihat_init_one(&st->voice[q].hihat);
    st->voice_type[q] = (uint8_t)kind;
}

void lxr_init(struct lxr_state *st)
{
    if (!st) return;
    if (st->magic == LXR_MAGIC) return;

    uint32_t *w = (uint32_t *)st;
    for (unsigned i = 0; i < sizeof(struct lxr_state) / 4u; i++)
        w[i] = 0;

    for (unsigned q = 0; q < 16u; q++) {
        for (unsigned i = 0; i < P_LXR_COUNT; i++)
            st->pad_p[q][i] = lxr_def[i];
        st->voice_gain[q] = 1.0f;
    }
    st->lfo1_rng = 0x1f0c0de5u;
    st->magic = LXR_MAGIC;
}

static float lxr_lfo1_rnd(uint32_t *rng)
{
    *rng = *rng * 1664525u + 1013904223u;
    return (float)(int32_t)*rng * (1.0f / 2147483648.0f);
}

static float lxr_lfo1_shape(unsigned wave, uint32_t phase, float rnd_val)
{
    float x = (float)phase * (1.0f / 4294967296.0f);
    switch (wave) {
    case 0u: return 2.0f * x - 1.0f;                                 /* Saw */
    case 1u: return 1.0f - 2.0f * x;                                 /* RevSaw */
    case 2u: return x < 0.5f ? 4.0f * x - 1.0f : 3.0f - 4.0f * x;   /* Tri */
    case 3u: return x < 0.5f ? 2.0f * x : 2.0f - 2.0f * x;          /* PosTri */
    case 4u:
    case 5u: {                                                       /* Sine / PosSine */
        float y = (float)(int32_t)phase * (1.0f / 2147483648.0f);
        y = 4.0f * y * (1.0f - (y < 0.0f ? -y : y));
        return wave == 4u ? y : 0.5f + 0.5f * y;
    }
    case 6u: return x < 0.5f ? 1.0f : -1.0f;                         /* Square */
    case 7u: return x < 0.5f ? 1.0f : 0.0f;                          /* PosSquare */
    case 8u: return rnd_val;                                         /* Random */
    default: return 0.0f;
    }
}

void lxr_note_mod_b2(struct lxr_state *st, unsigned q, const void *store, uint8_t note, uint8_t vel)
{
    if (!st || q >= 16u)
        return;
    if (st->magic != LXR_MAGIC)
        lxr_init(st);
    st->last_vel[q] = (float)vel * (1.0f / 127.0f);
    st->last_key[q] = (float)((int)note - 60) * (1.0f / 60.0f);
    if (store && fw_setting(store, 0x0du) != 0) {
        st->lfo1[q].phase = 0u;
        st->lfo1[q].rnd_val = lxr_lfo1_rnd(&st->lfo1_rng);
        st->lfo1[q].seeded = 1u;
    }
}

static float lxr_exp2(float x)
{
    if (x < -30.0f)
        return 0.0f;
    if (x > 30.0f)
        x = 30.0f;
    int i = (int)x - (x < 0.0f);
    float f = x - (float)i;
    float p = 1.0f + f * (0.6565f + f * 0.3435f);
    union { float f; uint32_t u; } v;
    v.u = (uint32_t)(i + 127) << 23;
    return v.f * p;
}

static float lxr_db_to_lin(float db)
{
    if (db <= -95.0f)
        return 0.0f;
    if (db > 12.0f)
        db = 12.0f;
    return lxr_exp2(db * 0.1660964f); /* db / 6.0206 = log2(10^(db/20)) */
}

static float clamp_unit_f(float v)
{
    return v < 0.0f ? 0.0f : v > 1.0f ? 1.0f : v;
}

void lxr_block_update_b2(uint8_t *mem, struct lxr_state *st, unsigned q, const uint8_t *pad, const void *store, uint32_t frames)
{
    if (!mem || !st || q >= 16u)
        return;
    if (st->magic != LXR_MAGIC)
        lxr_init(st);
    if (pad) {
        st->pad_ptch[q] = *(const float *)(pad + 0x140u);
        st->pad_modw[q] = *(const float *)(pad + 0x128u);
        st->pad_mvol[q] = *(const float *)(pad + 0x130u);
        st->pad_mpan[q] = *(const float *)(pad + 0x138u);
    }
    if (!store || frames == 0u)
        return;
    const struct env2_state *e2 = (const struct env2_state *)(mem + ENV2_OFFSET);
    float bpm = (e2->magic == ENV2_MAGIC && e2->bpm > 20.0f) ? e2->bpm : 120.0f;
    unsigned wave = (unsigned)fw_setting(store, 0x08u);
    if (wave > 8u)
        wave = 0u;
    int beat_sync = fw_setting(store, 0x0cu) != 0;
    float depth = clamp_unit(fw_setting(store, 0x0bu));
    float hz;
    if (beat_sync) {
        static const float lfo1_beats[15] = {
            32.0f, 16.0f, 8.0f, 4.0f, 2.0f, 4.0f / 3.0f, 1.0f, 2.0f / 3.0f,
            0.5f, 1.0f / 3.0f, 0.25f, 1.0f / 6.0f, 0.125f, 1.0f / 12.0f, 0.0625f
        };
        int bi = fw_setting(store, 0x0au);
        if (bi < 0) bi = 0;
        if (bi > 14) bi = 14;
        hz = bpm / (60.0f * lfo1_beats[bi]);
    } else {
        int raw = fw_setting(store, 0x09u);
        if (raw < 0) raw = 0;
        if (raw > 1000) raw = 1000;
        hz = 0.1f * lxr_exp2(7.0f * (float)raw * 0.001f);
    }
    struct lxr_lfo1 *l = &st->lfo1[q];
    if (!l->seeded) {
        l->rnd_val = lxr_lfo1_rnd(&st->lfo1_rng);
        l->seeded = 1u;
    }
    uint32_t inc = (uint32_t)(hz * (4294967296.0f / 48000.0f) * (float)frames);
    uint32_t before = l->phase;
    l->phase += inc;
    if (l->phase < before)
        l->rnd_val = lxr_lfo1_rnd(&st->lfo1_rng);
    l->value = lxr_lfo1_shape(wave, l->phase, l->rnd_val) * depth;
}

float lxr_mod_src_b2(uint8_t *mem, unsigned q, uint16_t src)
{
    if (!mem || q >= 16u)
        return 0.0f;
    uint32_t ptr = *dyn_slot_ptr(mem, DYN_LXR);
    if (ptr < 0xc0000000u || ptr >= 0xc4000000u)
        return 0.0f;
    const struct lxr_state *st = (const struct lxr_state *)ptr;
    if (st->magic != LXR_MAGIC)
        return 0.0f;
    if (sk_is(mem, q) && (src == 1u || src == 0x0du || src == 0x0eu)) {     /* the Synth Kit: the slot being rendered */
        st = sk_voices((struct lxr_state *)ptr);
        q = SK(mem)->cur & 7u;
        if (st->magic != LXR_MAGIC)
            return 0.0f;
    }
    if (src == 1u) {
        unsigned kind = st->voice_type[q];
        if (kind == 0u || DYN_LXR_VOICE(mem)[q] == GOAT_MODEL || DYN_LXR_VOICE(mem)[q] == LOTAR_MODEL)    /* GOAT/Lotar: no Env 1 of its own */
            return 0.0f;
        const SlopeEg2 *eg = (kind == 1u) ? &st->voice[q].drum.oscVolEg :
                             (kind == 4u) ? &st->voice[q].snare.oscVolEg :
                             (kind == 5u) ? &st->voice[q].cymbal.oscVolEg : &st->voice[q].hihat.oscVolEg;
        if (eg->state == EG_STOPPED)
            return 0.0f;
        return clamp_unit_f((float)eg->value);
    }
    if (src == 4u)    return st->lfo1[q].value;
    if (src == 0x0du) return st->last_vel[q];
    if (src == 0x0eu) return st->last_key[q];
    if (src == 0x19u) return st->pad_ptch[q];
    if (src == 0x1au) return st->pad_modw[q];
    if (src == 0x1cu) return st->pad_mvol[q];
    if (src == 0x1du) return st->pad_mpan[q];
    return 0.0f;
}

void lxr_sync_pad_b2(uint8_t *mem, struct lxr_state *st, unsigned q, const void *store, int muted)
{
    if (!mem || !st || q >= 16u)
        return;
    if (st->magic != LXR_MAGIC)
        lxr_init(st);
    lxr_flush_cfg(mem, st, q);
    unsigned voice = DYN_LXR_VOICE(mem)[q];
    if (voice == 0u || voice > LOTAR_MODEL || muted) {
        st->active_mask = (uint16_t)(st->active_mask & ~(1u << q));
        return;
    }
    st->active_mask = (uint16_t)(st->active_mask | (1u << q));
    if (sk_is(mem, q))
        return;                                         /* sk_render sets its slots' voices */
    if (voice == GOAT_MODEL || voice == LOTAR_MODEL) {  /* goat.c / lotar.c plays it: only the level is needed here */
        if (voice == LOTAR_MODEL && store && fw_setting(store, 0xa0u) != 0)
            fw_store_set((void *)store, 0xa0u, 0);      /* Lotar locked to Mono */
        if (store)
            st->voice_gain[q] = lxr_db_to_lin((float)fw_setting(store, 0x04u) * 0.001f + env2_mod_sum_b2(mem, store, q, 0x04u) * 48.0f);
        return;
    }
    if (!store) {
        lxr_sync_core(mem, st, q, q, voice, st->pad_p[q], 0, 0);
        return;
    }
    /* Stock Pad Level (0x04, millibels -96000..+12000; 0 = 0 dB). Real Blackbox Page 0 (Main) param IDs:
     *   0x3c = Attack, 0x3e = Decay, 0x3f = Sustain, 0x40 = Release
     *   0x5c = Pitch (-24000..+24000 milli-semitones)
     *   0xc8 = Filter Cutoff (-1000..+1000, 0 = wide open), 0x11 = Resonance (0..1000) */
    struct lxr_main m = { fw_setting(store, 0x04u), fw_setting(store, 0x5cu), fw_setting(store, 0xc8u), fw_setting(store, 0x11u),
                          fw_setting(store, 0x3cu), fw_setting(store, 0x3eu), fw_setting(store, 0x3fu), fw_setting(store, 0x40u) };
    lxr_sync_core(mem, st, q, q, voice, st->pad_p[q], store, &m);
}

/* Voice i of st from its LXR knobs (pp) and its Main page (m); store and q = the pad, for the modulation slots. */
void lxr_sync_core(uint8_t *mem, struct lxr_state *st, unsigned i, unsigned q, unsigned voice, const int16_t *pp, const void *store,
                   const struct lxr_main *m)
{
    if (st->magic != LXR_MAGIC)
        lxr_init(st);
    unsigned kind = lxr_kind(voice);
    lxr_ensure_voice(st, i, voice);
    struct lxr_params lp;
    lp.wave    = (uint8_t)(pp[0] < 0 ? 0 : pp[0] > 5 ? 5 : pp[0]);
    lp.fm_amt  = clamp_unit(pp[1]);
    lp.fm_frq  = clamp_unit(pp[2]);
    lp.fm_wav  = (uint8_t)(pp[3] < 0 ? 0 : pp[3] > 5 ? 5 : pp[3]);
    lp.p_amt   = (float)(pp[4] < -1000 ? -1000 : pp[4] > 2000 ? 2000 : pp[4]) * 0.001f;
    if (lp.p_amt > 1.0f)                                /* 1.00..2.00: 1 to 32, the LXR's own top (PITCH_AMOUNT_FACTOR); below as ever */
        lp.p_amt = lxr_exp2(5.0f * (lp.p_amt - 1.0f));
    lp.p_dec   = clamp_unit(pp[5]);
    lp.click   = clamp_unit(pp[6]);
    lp.drive   = clamp_unit(pp[7]);
    lp.pwm     = clamp_unit(pp[8]);
    lp.clk_num = (uint8_t)(pp[9] & 15);
    lp.snap    = clamp_unit(pp[10]);
    lp.flt     = (uint8_t)(pp[11] < 0 ? 0 : pp[11] > 6 ? 6 : pp[11]);
    lp.mod     = clamp_unit(pp[12]);
    lp.decim   = clamp_unit(pp[13]);
    lp.coarse  = (uint8_t)(pp[14] < 0 ? 0 : pp[14] > 127 ? 127 : pp[14]);
    lp.rpt     = (uint8_t)(pp[15] < 0 ? 0 : pp[15] > 7 ? 7 : pp[15]);
    lp.fm2_wav = (uint8_t)(pp[16] < 0 ? 0 : pp[16] > 5 ? 5 : pp[16]);
    lp.noi_frq = (uint8_t)(pp[17] < 0 ? 0 : pp[17] > 127 ? 127 : pp[17]);
    lp.osc_noi = clamp_unit(pp[18]);
    lp.p_slp   = clamp_unit(pp[19]);
    lp.flt_drv = clamp_unit(pp[20]);
    if (store) {
        /* Force Poly Mode (0xa0) to Mono (0) on LXR pads (never touch 0x95 Output!) */
        if (fw_setting(store, 0xa0u) != 0)
            fw_store_set((void *)store, 0xa0u, 0);
        /* Mod Matrix M2 targets: PWM, FM AMT, FM FRQ, DRIVE */
        lp.pwm    = clamp_unit_f(lp.pwm    + env2_mod_sum_b2(mem, store, q, P_LXR_PWM));
        lp.fm_amt = clamp_unit_f(lp.fm_amt + env2_mod_sum_b2(mem, store, q, P_LXR_FM_AMT));
        lp.fm_frq = clamp_unit_f(lp.fm_frq + env2_mod_sum_b2(mem, store, q, P_LXR_FM_FRQ));
        lp.drive  = clamp_unit_f(lp.drive  + env2_mod_sum_b2(mem, store, q, P_LXR_DRIVE));
    }
    lxr_apply_params(st, i, voice, &lp);

    if (!store || !m)
        return;
    /* Level + Env 2 / LFO / Macro mod */
    float lvl_db = (float)m->level * 0.001f + env2_mod_sum_b2(mem, store, q, 0x04u) * 48.0f;
    st->voice_gain[i] = lxr_db_to_lin(lvl_db);
    int raw_atk = m->atk;
    int raw_dec = m->dec;
    int raw_sus = m->sus;
    int raw_rel = m->rel;
    if (raw_atk < 0) raw_atk = 0;
    if (raw_atk > 1000) raw_atk = 1000;
    if (raw_dec < 0) raw_dec = 0;
    if (raw_dec > 1000) raw_dec = 1000;
    if (raw_sus < 0) raw_sus = 0;
    if (raw_sus > 1000) raw_sus = 1000;
    if (raw_rel < 0) raw_rel = 0;
    if (raw_rel > 1000) raw_rel = 1000;
    uint8_t atk = (uint8_t)((raw_atk * 124) / 1000);
    int dec_i = (raw_dec * 100 + raw_rel * 24) / 1000;
    if (dec_i < 1) dec_i = 1;
    if (dec_i > 124) dec_i = 124; /* never hit 127 (infinite hold) */
    uint8_t dec = (uint8_t)dec_i;
    uint8_t slp = (uint8_t)((raw_sus * 127) / 1000);

    int pitch_ms = m->pitch + (int)(env2_mod_sum_b2(mem, store, q, 0x5cu) * 24000.0f);
    if (pitch_ms < -48000) pitch_ms = -48000;
    if (pitch_ms > 48000)  pitch_ms = 48000;
    int semi = (int)lp.coarse + pitch_ms / 1000;
    int rem = pitch_ms % 1000;
    int fine = 64 + (rem * 64) / 1000;
    if (fine < 0)   { fine += 128; semi -= 1; }
    if (fine > 127) { fine -= 128; semi += 1; }
    if (semi < 0) semi = 0;
    if (semi > 127) semi = 127;
    uint16_t mf = (uint16_t)(((unsigned)semi << 8) | (unsigned)fine);

    float flt_f = (float)m->cut + env2_mod_sum_b2(mem, store, q, 0xc8u) * 1000.0f;
    if (flt_f < -1000.0f) flt_f = -1000.0f;
    if (flt_f > 1000.0f)  flt_f = 1000.0f;
    uint8_t ftype = flt_mask(lp.flt);
    float norm;
    if (lp.flt == 0u) {
        if (flt_f <= 0.0f) {
            norm = 1.0f + flt_f * 0.001f; /* -1000..0 -> 0..1 LP */
        } else {
            ftype = 2u;                   /* 0..+1000 -> 0..1 HP (matches stock bipolar knob) */
            norm = flt_f * 0.001f;
        }
    } else {
        norm = (flt_f + 1000.0f) * 0.0005f; /* -1000..+1000 -> 0..1 */
    }
    if (norm < 0.0f) norm = 0.0f;
    if (norm > 1.0f) norm = 1.0f;
    /* Exponential cutoff sweep: 0.003 (~65 Hz) to 1.0 (~21.6 kHz) */
    float cut = 0.003f * lxr_exp2(8.38f * norm);
    if (cut > 1.0f) cut = 1.0f;

    float reso_f = clamp_unit(m->res) + env2_mod_sum_b2(mem, store, q, 0x11u);
    if (reso_f < 0.0f) reso_f = 0.0f;
    if (reso_f > 1.0f) reso_f = 1.0f;
    float reso = reso_f * 0.95f;

    SlopeEg2 *eg = (kind == 1u) ? &st->voice[i].drum.oscVolEg :
                   (kind == 4u) ? &st->voice[i].snare.oscVolEg :
                   (kind == 5u) ? &st->voice[i].cymbal.oscVolEg : &st->voice[i].hihat.oscVolEg;
    slopeEg2_setAttack(eg, atk, 0);
    slopeEg2_setDecay(eg, dec, 0);
    slopeEg2_setSlope(eg, slp);

    if (kind == 1u) {
        DrumVoice *dv = &st->voice[i].drum;
        dv->osc.midiFreq = mf;
        osc_recalcFreq(&dv->osc);
#if ENABLE_DRUM_SVF
        dv->filterType = ftype;
        SVF_directSetFilterValue(&dv->filter, cut);
        SVF_setReso(&dv->filter, reso);
#endif
    } else if (kind == 4u) {
        SnareVoice *sv = &st->voice[i].snare;
        sv->osc.midiFreq = mf;
        osc_recalcFreq(&sv->osc);
#if !USE_PEAK
        sv->filterType = ftype;
        SVF_directSetFilterValue(&sv->filter, cut);
        SVF_setReso(&sv->filter, reso);
#endif
    } else if (kind == 5u) {
        CymbalVoice *cv = &st->voice[i].cymbal;
        cv->osc.midiFreq = mf;
        osc_recalcFreq(&cv->osc);
        cv->filterType = ftype;
        SVF_directSetFilterValue(&cv->filter, cut);
        SVF_setReso(&cv->filter, reso);
    } else {
        HiHatVoice *hv = &st->voice[i].hihat;
        hv->osc.midiFreq = mf;
        osc_recalcFreq(&hv->osc);
        hv->decayClosed = hv->oscVolEg.decay;
        hv->decayOpen = raw_rel > 0 ? slopeEg2_calcDecay((uint8_t)((raw_rel * 124) / 1000))
                                    : hv->oscVolEg.decay;
        hv->filterType = ftype;
        SVF_directSetFilterValue(&hv->filter, cut);
        SVF_setReso(&hv->filter, reso);
    }
}

void lxr_trigger(struct lxr_state *st, unsigned q, unsigned model, uint8_t note, uint8_t vel)
{
    if (!st || q >= 16u || vel == 0) return;
    if (st->magic != LXR_MAGIC) lxr_init(st);
    unsigned kind = lxr_kind(model);
    if (kind == 0u) return;
    lxr_ensure_voice(st, q, model);

    if (kind == 1u)      lxr_drum_trigger(&st->voice[q].drum, vel, note);
    else if (kind == 4u) lxr_snare_trigger(&st->voice[q].snare, vel, note);
    else if (kind == 5u) lxr_cymbal_trigger(&st->voice[q].cymbal, vel, note);
    else                 lxr_hihat_trigger(&st->voice[q].hihat, vel, 0, note);
}

void lxr_post_trigger(struct lxr_state *st, unsigned q, uint8_t note, uint8_t vel)
{
    if (!st || q >= 16u || vel == 0) return;
    st->trig_note[q] = note;
    st->trig_vel[q] = vel;
    __asm__ volatile("dmb" ::: "memory");
    st->trig_seq[q]++;
}

/* 0.5 is no slope at all, as every sound had before the knob: the kit's 0..127 has no such middle */
static void pitch_slope(DecayEg *eg, float v)
{
    if (v > 0.499f && v < 0.501f)
        eg->slope = 0.0f;
    else
        DecayEg_setSlope(eg, (uint8_t)(v * 127.0f + 0.5f));
}

void lxr_apply_params(struct lxr_state *st, unsigned q, unsigned model, const struct lxr_params *p)
{
    if (!st || !p || q >= 16u) return;
    if (st->magic != LXR_MAGIC) lxr_init(st);
    unsigned kind = lxr_kind(model);
    if (kind == 0u) return;
    lxr_ensure_voice(st, q, model);

    uint8_t wav = p->wave <= 5u ? p->wave : 0u;
    /* Safe PWM duty [0.05..0.95] (never silent at 0%) + Rect (3) also responds to PWM */
    float pwm_v = 0.05f + p->pwm * 0.90f;
    if (wav == 3u && (p->pwm < 0.49f || p->pwm > 0.51f))
        wav = 5u;
    uint8_t fm_wav = p->fm_wav <= 5u ? p->fm_wav : 0u;
    uint8_t fm2_wav = p->fm2_wav <= 5u ? p->fm2_wav : 0u;
    uint8_t clk = p->clk_num & 15u;
    uint8_t fmask = flt_mask(p->flt);
    /* LXR 1k4: comment only, for a new bank 2 id */
    /* FM FRQ as the LXR: the modulator is a MIDI note 0..127 (8 Hz .. 12.5 kHz, MidiNoteFrequencies), fine byte = +-half a semitone,
       so the whole knob is one smooth note scale. The stock trigger (osc_setBaseNote) adds the played note, as on the LXR. */
    float fm_n = p->fm_frq * 127.0f;
    int fm_c = (int)(fm_n + 0.5f);
    int fm_f = 64 + (int)((fm_n - (float)fm_c) * 127.0f);
    if (fm_f < 0) fm_f = 0;
    if (fm_f > 127) fm_f = 127;
    uint16_t fm_mf = (uint16_t)(((unsigned)fm_c << 8) | (unsigned)fm_f);
    uint8_t pdec = (uint8_t)(p->p_dec * 127.0f);
    /* Smooth saturation curve: 0% -> true bypass (shape=0), 100% -> warm saturation without 254x fuzz blowup */
    float drv = p->drive <= 0.001f ? 0.0078125f : (0.0078125f + p->drive * p->drive * 0.85f);
    /* Transient speed as the LXR (MidiParser: 1 + v/33.9 - 0.75, v 0..127): 0.25x .. 3.99x, linear in the knob; never 0 (0.0 froze phase on sample 0) */
    float clk_spd = 0.25f + p->snap * (127.0f / 33.9f);

    if (kind == 1u) {
        DrumVoice *v = &st->voice[q].drum;
        v->osc.waveform = wav;
        v->modOsc.waveform = fm_wav;
        v->modOsc.midiFreq = fm_mf;
        osc_recalcFreq(&v->modOsc);
        v->fmModAmount = p->fm_amt;
        v->egPitchModAmount = p->p_amt;
        DecayEg_setDecay(&v->oscPitchEg, pdec);
        pitch_slope(&v->oscPitchEg, p->p_slp);
        v->transGen.volume = p->click;
        v->transGen.pitch = clk_spd;
        transient_setWaveform(&v->transGen, clk);
        setDistortionShape(&v->distortion, drv);
        v->pwm = pwm_v;
#if ENABLE_DRUM_SVF
        v->filterType = fmask;
        SVF_setDrive(&v->filter, p->flt_drv);
#endif
#if ENABLE_MIX_OSC
        v->mixOscs = (p->mod > 0.5f) ? 1u : 0u;
#endif
        v->decimationRate = p->decim * 32.0f;
    } else if (kind == 4u) {
        SnareVoice *v = &st->voice[q].snare;
        v->osc.waveform = wav;
        v->noiseOsc.midiFreq = (uint16_t)(((unsigned)(p->noi_frq & 127u) << 8) | 64u);
        osc_recalcFreq(&v->noiseOsc);
        v->egPitchModAmount = p->p_amt;
        DecayEg_setDecay(&v->oscPitchEg, pdec);
        pitch_slope(&v->oscPitchEg, p->p_slp);
        v->transGen.volume = p->click;
        v->transGen.pitch = clk_spd;
        transient_setWaveform(&v->transGen, clk);
        setDistortionShape(&v->distortion, drv);
        v->pwm = pwm_v;
        v->filterType = fmask;
        SVF_setDrive(&v->filter, p->flt_drv);
        v->mix = p->osc_noi;
        v->oscVolEg.repeat = p->rpt & 7u;
    } else if (kind == 5u) {
        CymbalVoice *v = &st->voice[q].cymbal;
        v->osc.waveform = wav;
        v->modOsc.waveform = fm_wav;
        v->modOsc.midiFreq = fm_mf;
        osc_recalcFreq(&v->modOsc);
        v->modOsc2.waveform = fm2_wav;
        v->fmModAmount1 = p->fm_amt;
        v->fmModAmount2 = p->mod;
        v->modOsc2.freq = 40.0f + p->decim * p->decim * 6000.0f;
        v->transGen.volume = p->click;
        v->transGen.pitch = clk_spd;
        transient_setWaveform(&v->transGen, clk);
        setDistortionShape(&v->distortion, drv);
        v->pwm = pwm_v;
        v->filterType = fmask;
        SVF_setDrive(&v->filter, p->flt_drv);
        v->oscVolEg.repeat = p->rpt & 7u;
    } else {
        HiHatVoice *v = &st->voice[q].hihat;
        v->osc.waveform = wav;
        v->modOsc.waveform = fm_wav;
        v->modOsc.midiFreq = fm_mf;
        osc_recalcFreq(&v->modOsc);
        v->modOsc2.waveform = fm2_wav;
        v->fmModAmount1 = p->fm_amt;
        v->fmModAmount2 = p->mod;
        v->modOsc2.freq = 40.0f + p->decim * p->decim * 6000.0f;
        v->transGen.volume = p->click;
        v->transGen.pitch = clk_spd;
        transient_setWaveform(&v->transGen, clk);
        setDistortionShape(&v->distortion, drv);
        v->pwm = pwm_v;
        v->filterType = fmask;
        SVF_setDrive(&v->filter, p->flt_drv);
    }
}

void lxr_render_voice(struct lxr_state *st, unsigned q, unsigned model, float *l, float *r, int nframes)
{
    if (!st || !l || nframes <= 0 || q >= 16u) return;
    if (st->magic != LXR_MAGIC) lxr_init(st);
    unsigned kind = lxr_kind(model);
    if (kind == 0u) return;
    lxr_ensure_voice(st, q, model);

    if (st->trig_seq[q] != st->trig_seen[q]) {
        uint8_t note = st->trig_note[q];
        uint8_t vel = st->trig_vel[q];
        st->trig_seen[q] = st->trig_seq[q];
        lxr_trigger(st, q, model, note, vel);
    }

    const float scale = (1.0f / 32768.0f) * st->voice_gain[q];
    int pos = 0;
    while (pos < nframes) {
        int chunk = nframes - pos;
        if (chunk > LXR_SUBBLOCK) chunk = LXR_SUBBLOCK;

        for (int i = 0; i < chunk; i++)
            st->tmp[i] = 0;

        if (kind == 1u) {
            lxr_drum_async(&st->voice[q].drum);
            lxr_drum_sync(&st->voice[q].drum, st->tmp, (uint8_t)chunk);
        } else if (kind == 4u) {
            lxr_snare_async(&st->voice[q].snare);
            lxr_snare_sync(&st->voice[q].snare, st->tmp, (uint8_t)chunk);
        } else if (kind == 5u) {
            lxr_cymbal_async(&st->voice[q].cymbal);
            lxr_cymbal_sync(&st->voice[q].cymbal, st->tmp, (uint8_t)chunk);
        } else {
            lxr_hihat_async(&st->voice[q].hihat);
            lxr_hihat_sync(&st->voice[q].hihat, st->tmp, (uint8_t)chunk);
        }

        for (int i = 0; i < chunk; i++) {
            float s = (float)st->tmp[i] * scale;
            l[pos + i] += s;
            if (r) r[pos + i] += s;
        }
        pos += chunk;
    }
}

float lxr_gain_b2(const struct lxr_state *st, unsigned q)
{
    return st && q < 16u ? st->voice_gain[q] : 0.0f;
}

uint8_t *lxr_filt_obj_b2(struct lxr_state *st, unsigned q)
{
    return (st && q < 16u) ? st->filt_obj[q] : 0;
}

void lxr_save_xml_b2(void *prn, uint8_t *mem, struct lxr_state *st)
{
    if (!prn || !mem)
        return;
    rack_save_xml(prn, mem);                             /* the drum rack's slots, <rack> (rack.h) */
    sk_save_xml(prn, mem);                               /* the Synth Kit, <synkit> (synkit.h) */
    int any = 0;
    for (unsigned q = 0; q < 16u; q++)
        if (DYN_LXR_VOICE(mem)[q] != 0u && !sk_is(mem, q)) { any = 1; break; }
    if (!any)
        return;
    fw_xml_open(prn, "lxr", 0);
    for (unsigned q = 0; q < 16u; q++) {
        unsigned v = DYN_LXR_VOICE(mem)[q];
        if (v == 0u || sk_is(mem, q))
            continue;
        fw_xml_open(prn, "lpad", 0);
        fw_xml_print(prn, " p=\"%d\" v=\"%d\"", (int)q, (int)v);
        for (unsigned i = 0; i < P_LXR_COUNT; i++)
            fw_xml_print(prn, " k%d=\"%d\"", (int)i, lxr_get_param_b2(mem, st, q, lxr_ids[i]));
        if (v == GOAT_MODEL)
            goat_save_xml(prn, goat_drum_of(mem, q));
        else if (v == LOTAR_MODEL)
            lotar_save_xml(prn, lotar_patch_of(mem, q));
        fw_xml_close(prn, 0);
    }
    fw_xml_close(prn, 0);
}

static int xml_attr_int(void *el, const char *name, int *out)
{
    void *a = fw_xml_attr(el, name);
    return a && fw_xml_qint(a, out) == 0;
}

void lxr_load_xml_b2(void *doc, uint8_t *mem)
{
    if (!doc || !mem)
        return;
    void *d = fw_xml_first(doc, "document");
    if (!d)
        return;
    void *sess = fw_xml_first(d, "session");
    rack_load_xml(sess, mem);
    sk_load_xml(sess, mem);
    if (!sess)
        return;
    void *lxr = fw_xml_first(sess, "lxr");
    if (!lxr)
        return;
    struct lxr_cfg_cache *cfg = (struct lxr_cfg_cache *)(mem + DYN_LXR_CFG_OFFSET);
    cfg->valid_mask = 0;
    cfg->_pad0 = 0;
    cfg->magic = LXR_MAGIC;
    static const char *const kname[P_LXR_COUNT] = {
        "k0", "k1", "k2", "k3", "k4", "k5", "k6", "k7", "k8", "k9", "k10", "k11", "k12", "k13",
        "k14", "k15", "k16", "k17", "k18", "k19", "k20"
    };
    int any = 0;
    for (void *lp = fw_xml_first(lxr, "lpad"); lp; lp = fw_xml_next(lp, "lpad")) {
        int p = -1, v = 0;
        if (!xml_attr_int(lp, "p", &p) || !xml_attr_int(lp, "v", &v))
            continue;
        if (p < 0 || p >= 16 || v <= 0 || v > (int)LOTAR_MODEL)
            continue;
        DYN_LXR_VOICE(mem)[p] = (uint8_t)v;
        for (unsigned i = 0; i < P_LXR_COUNT; i++) {
            int val = lxr_def[i];
            if (xml_attr_int(lp, kname[i], &val)) {
                if (val < lxr_min[i]) val = lxr_min[i];
                if (val > lxr_max[i]) val = lxr_max[i];
            }
            cfg->pad_p[p][i] = (int16_t)val;
        }
        cfg->valid_mask = (uint16_t)(cfg->valid_mask | (1u << (unsigned)p));
        any = 1;
        if (v == (int)GOAT_MODEL) {
            goat_load_xml(lp, mem, (unsigned)p);
            DYN_WANT(mem, DYN_PM);
        } else if (v == (int)LOTAR_MODEL) {
            lotar_load_xml(lp, mem, (unsigned)p);
            DYN_WANT(mem, DYN_PM);
        }
    }
    if (any) {
        DYN_WANT(mem, DYN_LXR);
    }
}

/* ---- Screen 4 (Load and Record) "Synth" button + Pads grid loaded-tile info ---- */
#define LXR_SYNTH_BTN_ID 0x1f0u
#define LXR_LOAD_BAR     0x34u
#define LXR_LOAD_BTN     0x97cu
#define LXR_LOAD_CELL    0xa20u

typedef void (*lxr_btn_ctor_fn)(void *btn);
typedef void (*lxr_btn_text_fn)(void *btn, const char *s);
typedef void (*lxr_set_rect_fn)(void *w, const int32_t *rect);
typedef void (*lxr_add_child_fn)(void *parent, void *child);
typedef void (*lxr_set_screen_fn)(void *app, int screen, int a, int b);
#define fw_lxr_btn_ctor   ((lxr_btn_ctor_fn)FN(0x080a3d34))
#define fw_lxr_btn_text   ((lxr_btn_text_fn)FN(0x080a3dec))
#define fw_lxr_set_rect   ((lxr_set_rect_fn)FN(0x080a3758))
#define fw_lxr_add_child  ((lxr_add_child_fn)FN(0x080aec44))
#define fw_lxr_set_screen ((lxr_set_screen_fn)FN(0x0809eaec))

struct lxr_load_ui {
    uint32_t magic;
    uint32_t view_ptr;
    uint8_t btn[0xa0];
};
_Static_assert(sizeof(struct lxr_load_ui) <= 0xc0u, "struct lxr_load_ui exceeds 0xc0 bytes");

void lxr_load_tick_b2(uint8_t *mem, uint8_t *view)
{
    if (!mem || !view)
        return;
    rack_load_tick(mem, view);
    struct lxr_load_ui *ui = (struct lxr_load_ui *)(mem + DYN_LXR_LOAD_UI_OFFSET);
    if (ui->magic == LXR_MAGIC && ui->view_ptr == (uint32_t)view) {
        ((void (*)(void *, int))FN(0x080a3e00))(ui->btn, rack_load_asks(mem, view));     /* lit while its list is open */
        return;
    }
    /* Split Load (116..320) into Load (116..217) + 1px gap + Synth (218..320) */
    int32_t r_load[4]  = {116, 182, 101, 38};
    int32_t r_synth[4] = {218, 182, 102, 38};
    fw_lxr_set_rect(view + LXR_LOAD_BTN, r_load);
    fw_lxr_btn_ctor(ui->btn);
    fw_lxr_btn_text(ui->btn, "Synth");
    *(uint32_t *)(ui->btn + 0x14) = LXR_SYNTH_BTN_ID;
    fw_lxr_set_rect(ui->btn, r_synth);
    fw_lxr_add_child(view + LXR_LOAD_BAR, ui->btn);
    ui->view_ptr = (uint32_t)view;
    ui->magic = LXR_MAGIC;
}

static void synth_prepare_pad(uint8_t *app, uint16_t cell, unsigned row, unsigned col)
{
    uint8_t *store = app + 0x1840u + row * 0xf0u + col * 0x30u;
    struct { uint32_t tag; uint16_t id, r; } ref = { 0x080eaf38u, cell, 0u };
    ((void (*)(uint8_t *, const void *))FN(0x0809dfa0u))(app, &ref);            /* fw_pad_clear: clears old sample/slices/mods/filter */
    ((void (*)(void *, unsigned, int))FN(0x08093eccu))(store, 0x8bu, 0);        /* P_MODE = Sample (Class A) */
    ((void (*)(void *, unsigned, int))FN(0x08093eccu))(store, 0xeau, 0);        /* P_MULTI = 0 */
    ((void (*)(uint8_t *, unsigned, unsigned))FN(0x08099200u))(app, row, col);  /* fw_send_sets */
    app[0x8cc4] = 1;
}

int lxr_load_msg_b2(uint8_t *mem, uint8_t *view, const uint16_t *msg)
{
    if (!mem || !view || !msg)
        return 0;
    int ask = rack_load_ask(mem, view, msg, LXR_SYNTH_BTN_ID);
    if (ask != 2 && ask != 3 && ask != 4)
        return ask || rack_load_msg(mem, view, msg);
    uint16_t cell = *(const uint16_t *)(view + LXR_LOAD_CELL);
    unsigned row = (cell >> 4) & 0xfu, col = cell & 0xfu;
    if (row < 4u && col < 4u) {
        unsigned q = row * 4u + col;
        uint8_t *app = (uint8_t *)0x24020088u;
        if (kit_of(mem, q))
            return 1;                                                                   /* a kit pad cannot become a single Synth directly */
        if (ask == 3 || ask == 4) {
            synth_prepare_pad(app, cell, row, col);
            if (ask == 3) {
                lxr_set_param_b2(mem, 0, q, P_LXR_VOICE, (int)LOTAR_MODEL);
                lotar_load(mem, q, lotar_get(0, 0));                                    /* fresh approved D0 defaults */
                lotar_poll(mem);
            } else {
                lxr_set_param_b2(mem, 0, q, P_LXR_VOICE, (int)GOAT_MODEL);
                goat_load(mem, q, goat_get(0, 0));                                      /* built-in Taarija default */
                goat_poll(mem);
            }
            fw_lxr_set_screen((void *)0x24020088u, 6, 0, 0);
            return 1;
        }
        if (DYN_LXR_VOICE(mem)[q] == 0u || DYN_LXR_VOICE(mem)[q] == GOAT_MODEL || DYN_LXR_VOICE(mem)[q] == LOTAR_MODEL) {
            synth_prepare_pad(app, cell, row, col);
            uint32_t used = 0u;
            for (unsigned i = 0; i < 16u; i++) {
                unsigned mv = DYN_LXR_VOICE(mem)[i];
                if (mv >= 1u && mv <= LXR_NUM_VOICES)
                    used |= 1u << mv;
            }
            int pick = 1;
            for (int v = 1; v <= LXR_NUM_VOICES; v++) {
                if (!(used & (1u << (unsigned)v))) {
                    pick = v;
                    break;
                }
            }
            lxr_set_param_b2(mem, 0, q, P_LXR_VOICE, pick); /* first unused 1..6 + DYN_WANT(LXR) */
        }
        fw_lxr_set_screen((void *)0x24020088u, 6, 0, 0); /* open Waveform view directly */
    }
    return 1;
}

int lxr_pad_tile_b2(uint8_t *mem, const void *ref, uint8_t *out)
{
    if (!mem || !ref || !out)
        return 0;
    uint16_t cell = *(const uint16_t *)((const uint8_t *)ref + 4);
    if ((cell >> 8) != 0u)
        return 0;
    unsigned row = (cell >> 4) & 0xfu, col = cell & 0xfu;
    if (row >= 4u || col >= 4u)
        return 0;
    unsigned v = DYN_LXR_VOICE(mem)[row * 4u + col];
    /* The pad screen (screens 0x18..0x1d) shows the name and the play button only for a pad with a sample: 0xffff = none. It only
       compares the id; the waveform page would use it, so it keeps 0xffff there. */
    uint8_t screen = *(const volatile uint8_t *)(0x24020088u + 0x8ca4u);
    if ((v || kit_of(mem, row * 4u + col)) && screen >= 0x18u && screen <= 0x1du && *(const uint32_t *)(const void *)(out + 0x48) == 0xffffu)
        *(uint32_t *)(void *)(out + 0x48) = 0xfffeu;
    if (v == 0u || v > LOTAR_MODEL)
        return 0;
    static const char *const tile_names[8] = {
        "LXR Drum 1", "LXR Drum 2", "LXR Drum 3", "LXR Snare", "LXR Cymbal", "LXR HiHat", "GOAT", "Lotar"
    };
    const char *s = sk_is(mem, row * 4u + col) ? "Synth Kit" : tile_names[v - 1u];
    unsigned i = 0;
    while (s[i] && i < 63u) {
        out[i] = (uint8_t)s[i];
        i++;
    }
    out[i] = 0;
    out[0x4c] = 1u; /* loaded flag */
    return 1;
}
