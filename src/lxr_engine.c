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
#include <stdint.h>
#include "dyn.h"
#include "lxr_engine.h"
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
#define LXR_TYPE_BIPOLAR 9

_Static_assert(sizeof(struct lxr_state) <= DYN_LXR_BYTES, "struct lxr_state exceeds DYN_LXR_BYTES (8 KB)");
_Static_assert(sizeof(struct lxr_cfg_cache) <= 0x280u, "struct lxr_cfg_cache exceeds 0x280 bytes");

float env2_mod_sum_b2(uint8_t *mem, const void *store, unsigned q, unsigned pid);

static const uint16_t lxr_ids[P_LXR_COUNT] = {
    P_LXR_WAVE, P_LXR_FM_AMT, P_LXR_FM_FRQ, P_LXR_FM_WAV,
    P_LXR_P_AMT, P_LXR_P_DEC, P_LXR_CLICK, P_LXR_DRIVE,
    P_LXR_PWM, P_LXR_CLK_NUM, P_LXR_SNAP, P_LXR_FLT, P_LXR_MOD, P_LXR_DECIM,
    P_LXR_COARSE, P_LXR_RPT, P_LXR_FM2_WAV, P_LXR_NOI_FRQ, P_LXR_OSC_NOI
};

static const int16_t lxr_def[P_LXR_COUNT] = {
    0, 0, 300, 0, 300, 250, 200, 0, 500, 2, 500, 6, 0, 0,
    48, 0, 0, 96, 500
};

static const int16_t lxr_min[P_LXR_COUNT] = {
    0, 0, 0, 0, -1000, 0, 0, 0, 0, 0, 0, 0, 0, 0,
    0, 0, 0, 0, 0
};

static const int16_t lxr_max[P_LXR_COUNT] = {
    5, 1000, 1000, 5, 1000, 1000, 1000, 1000, 1000, 15, 1000, 6, 1000, 1000,
    127, 7, 5, 127, 1000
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
    static const char *const lxr_models[7] = {"Off", "Drum 1", "Drum 2", "Drum 3", "Snare", "Cymbal", "HiHat"};
    static const char *const lxr_waves[6]  = {"Sine", "Tri", "Saw", "Rect", "Noise", "PWM"};
    static const char *const lxr_flts[7]   = {"LP", "HP", "BP", "Notch", "Peak", "LP2", "Off"};
    static const char *const lxr_clks[16]  = {
        "Snap", "Offset", "Clk 1", "Clk 2", "Clk 3", "Clk 4", "Clk 5", "Clk 6",
        "Clk 7", "Clk 8", "Clk 9", "Clk 10", "Clk 11", "Clk 12", "Clk 13", "Clk 14"
    };
    fw_reg_list(table, P_LXR_VOICE,   "Model:",   lxr_models, 7, "lxrvoice");
    fw_reg_list(table, P_LXR_WAVE,    "WAVE:",    lxr_waves,  6, "lxrwave");
    fw_reg_num(table,  P_LXR_FM_AMT,  LXR_TYPE_PCT,     "FM AMT:",  0, 1000, "lxrfmamt");
    fw_reg_num(table,  P_LXR_FM_FRQ,  LXR_TYPE_PCT,     "FM FRQ:",  0, 1000, "lxrfmfrq");
    fw_reg_list(table, P_LXR_FM_WAV,  "FM WAV:",  lxr_waves,  6, "lxrfmwav");
    fw_reg_num(table,  P_LXR_P_AMT,   LXR_TYPE_BIPOLAR, "P.AMT:",  -1000, 1000, "lxrpamt");
    fw_reg_num(table,  P_LXR_P_DEC,   LXR_TYPE_PCT,     "P.DEC:",   0, 1000, "lxrpdec");
    fw_reg_num(table,  P_LXR_CLICK,   LXR_TYPE_PCT,     "CLICK:",   0, 1000, "lxrclick");
    fw_reg_num(table,  P_LXR_DRIVE,   LXR_TYPE_PCT,     "DRIVE:",   0, 1000, "lxrdrive");
    fw_reg_num(table,  P_LXR_PWM,     LXR_TYPE_PCT,     "PWM:",     0, 1000, "lxrpwm");
    fw_reg_list(table, P_LXR_CLK_NUM, "CLK#:",    lxr_clks,   16,   "lxrclknum");
    fw_reg_num(table,  P_LXR_SNAP,    LXR_TYPE_PCT,     "CLK SPD:", 0, 1000, "lxrsnap");
    fw_reg_list(table, P_LXR_FLT,     "FLT:",     lxr_flts,   7, "lxrflt");
    fw_reg_num(table,  P_LXR_MOD,     LXR_TYPE_PCT,     "MOD:",     0, 1000, "lxrmod");
    fw_reg_num(table,  P_LXR_DECIM,   LXR_TYPE_PCT,     "DECIM:",   0, 1000, "lxrdecim");
    fw_reg_num(table,  P_LXR_COARSE,  LXR_TYPE_INT,     "COARSE:",  0, 127,  "lxrcoarse");
    fw_reg_num(table,  P_LXR_RPT,     LXR_TYPE_INT,     "RPT:",     0, 7,    "lxrrpt");
    fw_reg_list(table, P_LXR_FM2_WAV, "FM2 WAV:", lxr_waves,  6, "lxrfm2wav");
    fw_reg_num(table,  P_LXR_NOI_FRQ, LXR_TYPE_INT,     "NOI FRQ:", 0, 127,  "lxrnoifrq");
    fw_reg_num(table,  P_LXR_OSC_NOI, LXR_TYPE_PCT,     "OSC/NOI:", 0, 1000, "lxroscnoi");
    fw_reg_num(table,  P_LXR_FM2_FRQ, LXR_TYPE_PCT,     "FM2 FRQ:", 0, 1000, "lxrfm2frq");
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
        if (val > LXR_NUM_VOICES) val = LXR_NUM_VOICES;
        DYN_LXR_VOICE(mem)[q] = (uint8_t)val;
        if (val != 0) {
            DYN_WANT(mem, DYN_LXR);
            DYN_WANT(mem, DYN_INSERT);
        }
        return;
    }
    int idx = lxr_param_idx(pid);
    if (idx < 0)
        return;
    if (val < lxr_min[idx]) val = lxr_min[idx];
    if (val > lxr_max[idx]) val = lxr_max[idx];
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
        8u, /* 6: Off   (FILTER_OFF) */
    };
    return flt < 7u ? map[flt] : 8u;
}

void lxr_init(struct lxr_state *st)
{
    if (!st) return;
    if (st->magic == LXR_MAGIC) return;

    uint32_t *w = (uint32_t *)st;
    for (unsigned i = 0; i < sizeof(struct lxr_state) / 4u; i++)
        w[i] = 0;

    for (unsigned q = 0; q < 16u; q++)
        for (unsigned i = 0; i < P_LXR_COUNT; i++)
            st->pad_p[q][i] = lxr_def[i];
    for (unsigned v = 0; v < LXR_NUM_VOICES; v++)
        st->voice_gain[v] = 1.0f;

    lxr_drum_init(st);
    lxr_snare_init(st);
    lxr_cymbal_init(st);
    lxr_hihat_init(st);
    st->magic = LXR_MAGIC;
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

void lxr_sync_pad_b2(uint8_t *mem, struct lxr_state *st, unsigned q, const void *store, int muted)
{
    if (!mem || !st || q >= 16u)
        return;
    if (st->magic != LXR_MAGIC)
        lxr_init(st);
    lxr_flush_cfg(mem, st, q);
    unsigned voice = DYN_LXR_VOICE(mem)[q];
    if (voice == 0u || voice > LXR_NUM_VOICES || muted) {
        st->active_mask = (uint16_t)(st->active_mask & ~(1u << q));
        return;
    }
    st->active_mask = (uint16_t)(st->active_mask | (1u << q));
    int v = (int)voice - 1;
    const int16_t *pp = st->pad_p[q];
    struct lxr_params lp;
    lp.wave    = (uint8_t)(pp[0] < 0 ? 0 : pp[0] > 5 ? 5 : pp[0]);
    lp.fm_amt  = clamp_unit(pp[1]);
    lp.fm_frq  = clamp_unit(pp[2]);
    lp.fm_wav  = (uint8_t)(pp[3] < 0 ? 0 : pp[3] > 5 ? 5 : pp[3]);
    lp.p_amt   = (float)(pp[4] < -1000 ? -1000 : pp[4] > 1000 ? 1000 : pp[4]) * 0.001f;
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
    lxr_apply_params(st, v, &lp);

    if (!store)
        return;
    /* Stock Pad Level (0x04, millibels -96000..+12000; 0 = 0 dB) + Env 2 / LFO / Macro mod */
    float lvl_db = (float)fw_setting(store, 0x04u) * 0.001f + env2_mod_sum_b2(mem, store, q, 0x04u) * 48.0f;
    st->voice_gain[v] = lxr_db_to_lin(lvl_db);
    /* Real Blackbox Page 0 (Main) param IDs:
     *   0x3c = Attack, 0x3e = Decay, 0x3f = Sustain, 0x40 = Release
     *   0x5c = Pitch (-24000..+24000 milli-semitones)
     *   0xc8 = Filter Cutoff (-1000..+1000, 0 = wide open), 0x11 = Resonance (0..1000) */
    int raw_atk = fw_setting(store, 0x3cu);
    int raw_dec = fw_setting(store, 0x3eu);
    int raw_sus = fw_setting(store, 0x3fu);
    int raw_rel = fw_setting(store, 0x40u);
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

    int pitch_ms = fw_setting(store, 0x5cu) + (int)(env2_mod_sum_b2(mem, store, q, 0x5cu) * 24000.0f);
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

    float flt_f = (float)fw_setting(store, 0xc8u) + env2_mod_sum_b2(mem, store, q, 0xc8u) * 1000.0f;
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

    float reso_f = clamp_unit(fw_setting(store, 0x11u)) + env2_mod_sum_b2(mem, store, q, 0x11u);
    if (reso_f < 0.0f) reso_f = 0.0f;
    if (reso_f > 1.0f) reso_f = 1.0f;
    float reso = reso_f * 0.95f;

    SlopeEg2 *eg = (v < 3) ? &st->drum[v].oscVolEg :
                   (v == 3) ? &st->snare.oscVolEg :
                   (v == 4) ? &st->cymbal.oscVolEg : &st->hihat.oscVolEg;
    slopeEg2_setAttack(eg, atk, 0);
    slopeEg2_setDecay(eg, dec, 0);
    slopeEg2_setSlope(eg, slp);

    if (v < 3) {
        st->drum[v].osc.midiFreq = mf;
        osc_recalcFreq(&st->drum[v].osc);
#if ENABLE_DRUM_SVF
        st->drum[v].filterType = ftype;
        SVF_directSetFilterValue(&st->drum[v].filter, cut);
        SVF_setReso(&st->drum[v].filter, reso);
#endif
    } else if (v == 3) {
        st->snare.osc.midiFreq = mf;
        osc_recalcFreq(&st->snare.osc);
#if !USE_PEAK
        st->snare.filterType = ftype;
        SVF_directSetFilterValue(&st->snare.filter, cut);
        SVF_setReso(&st->snare.filter, reso);
#endif
    } else if (v == 4) {
        st->cymbal.osc.midiFreq = mf;
        osc_recalcFreq(&st->cymbal.osc);
        st->cymbal.filterType = ftype;
        SVF_directSetFilterValue(&st->cymbal.filter, cut);
        SVF_setReso(&st->cymbal.filter, reso);
    } else {
        st->hihat.osc.midiFreq = mf;
        osc_recalcFreq(&st->hihat.osc);
        st->hihat.decayClosed = st->hihat.oscVolEg.decay;
        st->hihat.decayOpen = raw_rel > 0 ? slopeEg2_calcDecay((uint8_t)((raw_rel * 124) / 1000))
                                          : st->hihat.oscVolEg.decay;
        st->hihat.filterType = ftype;
        SVF_directSetFilterValue(&st->hihat.filter, cut);
        SVF_setReso(&st->hihat.filter, reso);
    }
}

void lxr_trigger(struct lxr_state *st, int voice, uint8_t note, uint8_t vel)
{
    if (!st) return;
    if (st->magic != LXR_MAGIC) lxr_init(st);
    if (vel == 0) return;

    switch (voice) {
    case 0:
    case 1:
    case 2:
        lxr_drum_trigger(st, (uint8_t)voice, vel, note);
        break;
    case 3:
        lxr_snare_trigger(st, vel, note);
        break;
    case 4:
        lxr_cymbal_trigger(st, vel, note);
        break;
    case 5:
        lxr_hihat_trigger(st, vel, 0, note);
        break;
    default:
        break;
    }
}

void lxr_post_trigger(struct lxr_state *st, int voice, uint8_t note, uint8_t vel)
{
    if (!st || voice < 0 || voice >= LXR_NUM_VOICES || vel == 0) return;
    st->trig_note[voice] = note;
    st->trig_vel[voice] = vel;
    __asm__ volatile("dmb" ::: "memory");
    st->trig_seq[voice]++;
}

void lxr_apply_params(struct lxr_state *st, int voice, const struct lxr_params *p)
{
    if (!st || !p || voice < 0 || voice >= LXR_NUM_VOICES) return;
    if (st->magic != LXR_MAGIC) lxr_init(st);

    uint8_t wav = p->wave <= 5u ? p->wave : 0u;
    /* Safe PWM duty [0.05..0.95] (never silent at 0%) + Rect (3) also responds to PWM */
    float pwm_v = 0.05f + p->pwm * 0.90f;
    if (wav == 3u && (p->pwm < 0.49f || p->pwm > 0.51f))
        wav = 5u;
    uint8_t fm_wav = p->fm_wav <= 5u ? p->fm_wav : 0u;
    uint8_t fm2_wav = p->fm2_wav <= 5u ? p->fm2_wav : 0u;
    uint8_t clk = p->clk_num & 15u;
    uint8_t fmask = flt_mask(p->flt);
    float fm_hz = 20.0f + p->fm_frq * p->fm_frq * 4000.0f;
    uint8_t pdec = (uint8_t)(p->p_dec * 127.0f);
    /* Smooth saturation curve: 0% -> true bypass (shape=0), 100% -> warm saturation without 254x fuzz blowup */
    float drv = p->drive <= 0.001f ? 0.0078125f : (0.0078125f + p->drive * p->drive * 0.85f);
    /* Transient pitch/speed factor [0.25 .. 1.75] (1.0x at 50%; 0.0 froze phase on sample 0!) */
    float clk_spd = 0.25f + p->snap * 1.5f;

    if (voice < 3) {
        DrumVoice *v = &st->drum[voice];
        v->osc.waveform = wav;
        v->modOsc.waveform = fm_wav;
        v->modOsc.freq = fm_hz;
        v->fmModAmount = p->fm_amt;
        v->egPitchModAmount = p->p_amt;
        DecayEg_setDecay(&v->oscPitchEg, pdec);
        v->transGen.volume = p->click;
        v->transGen.pitch = clk_spd;
        transient_setWaveform(&v->transGen, clk);
        setDistortionShape(&v->distortion, drv);
        v->pwm = pwm_v;
#if ENABLE_DRUM_SVF
        v->filterType = fmask;
#endif
#if ENABLE_MIX_OSC
        v->mixOscs = (p->mod > 0.5f) ? 1u : 0u;
#endif
        v->decimationRate = p->decim * 32.0f;
    } else if (voice == 3) {
        SnareVoice *v = &st->snare;
        v->osc.waveform = wav;
        v->noiseOsc.midiFreq = (uint16_t)(((unsigned)(p->noi_frq & 127u) << 8) | 64u);
        osc_recalcFreq(&v->noiseOsc);
        v->egPitchModAmount = p->p_amt;
        DecayEg_setDecay(&v->oscPitchEg, pdec);
        v->transGen.volume = p->click;
        v->transGen.pitch = clk_spd;
        transient_setWaveform(&v->transGen, clk);
        setDistortionShape(&v->distortion, drv);
        v->pwm = pwm_v;
        v->filterType = fmask;
        v->mix = p->osc_noi;
        v->oscVolEg.repeat = p->rpt & 7u;
    } else if (voice == 4) {
        CymbalVoice *v = &st->cymbal;
        v->osc.waveform = wav;
        v->modOsc.waveform = fm_wav;
        v->modOsc.freq = fm_hz;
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
        v->oscVolEg.repeat = p->rpt & 7u;
    } else {
        HiHatVoice *v = &st->hihat;
        v->osc.waveform = wav;
        v->modOsc.waveform = fm_wav;
        v->modOsc.freq = fm_hz;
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
    }
}

void lxr_render_voice(struct lxr_state *st, int voice, float *l, float *r, int nframes)
{
    if (!st || !l || nframes <= 0 || voice < 0 || voice >= LXR_NUM_VOICES) return;
    if (st->magic != LXR_MAGIC) lxr_init(st);

    if (st->trig_seq[voice] != st->trig_seen[voice]) {
        uint8_t note = st->trig_note[voice];
        uint8_t vel = st->trig_vel[voice];
        st->trig_seen[voice] = st->trig_seq[voice];
        lxr_trigger(st, voice, note, vel);
    }

    const float scale = (1.0f / 32768.0f) * st->voice_gain[voice];
    int pos = 0;
    while (pos < nframes) {
        int chunk = nframes - pos;
        if (chunk > LXR_SUBBLOCK) chunk = LXR_SUBBLOCK;

        for (int i = 0; i < chunk; i++)
            st->tmp[i] = 0;

        switch (voice) {
        case 0:
        case 1:
        case 2:
            lxr_drum_async(st, (uint8_t)voice);
            lxr_drum_sync(st, (uint8_t)voice, st->tmp, (uint8_t)chunk);
            break;
        case 3:
            lxr_snare_async(st);
            lxr_snare_sync(st, st->tmp, (uint8_t)chunk);
            break;
        case 4:
            lxr_cymbal_async(st);
            lxr_cymbal_sync(st, st->tmp, (uint8_t)chunk);
            break;
        case 5:
            lxr_hihat_async(st);
            lxr_hihat_sync(st, st->tmp, (uint8_t)chunk);
            break;
        default:
            break;
        }

        for (int i = 0; i < chunk; i++) {
            float s = (float)st->tmp[i] * scale;
            l[pos + i] += s;
            if (r) r[pos + i] += s;
        }
        pos += chunk;
    }
}

uint8_t *lxr_filt_obj_b2(struct lxr_state *st, unsigned q)
{
    return (st && q < 16u) ? st->filt_obj[q] : 0;
}

void lxr_save_xml_b2(void *prn, uint8_t *mem, struct lxr_state *st)
{
    if (!prn || !mem)
        return;
    int any = 0;
    for (unsigned q = 0; q < 16u; q++)
        if (DYN_LXR_VOICE(mem)[q] != 0u) { any = 1; break; }
    if (!any)
        return;
    fw_xml_open(prn, "lxr", 0);
    for (unsigned q = 0; q < 16u; q++) {
        unsigned v = DYN_LXR_VOICE(mem)[q];
        if (v == 0u)
            continue;
        fw_xml_open(prn, "lpad", 0);
        fw_xml_print(prn, " p=\"%d\" v=\"%d\"", (int)q, (int)v);
        for (unsigned i = 0; i < P_LXR_COUNT; i++)
            fw_xml_print(prn, " k%d=\"%d\"", (int)i, lxr_get_param_b2(mem, st, q, lxr_ids[i]));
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
        "k14", "k15", "k16", "k17", "k18"
    };
    int any = 0;
    for (void *lp = fw_xml_first(lxr, "lpad"); lp; lp = fw_xml_next(lp, "lpad")) {
        int p = -1, v = 0;
        if (!xml_attr_int(lp, "p", &p) || !xml_attr_int(lp, "v", &v))
            continue;
        if (p < 0 || p >= 16 || v <= 0 || v > LXR_NUM_VOICES)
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
    }
    if (any) {
        DYN_WANT(mem, DYN_LXR);
        DYN_WANT(mem, DYN_INSERT);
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
_Static_assert(sizeof(struct lxr_load_ui) <= 0x100u, "struct lxr_load_ui exceeds 0x100 bytes");

void lxr_load_tick_b2(uint8_t *mem, uint8_t *view)
{
    if (!mem || !view)
        return;
    struct lxr_load_ui *ui = (struct lxr_load_ui *)(mem + DYN_LXR_LOAD_UI_OFFSET);
    if (ui->magic == LXR_MAGIC && ui->view_ptr == (uint32_t)view)
        return;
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

int lxr_load_msg_b2(uint8_t *mem, uint8_t *view, const uint16_t *msg)
{
    if (!mem || !view || !msg)
        return 0;
    if (msg[0] != 2u || *(const uint32_t *)(msg + 6) != LXR_SYNTH_BTN_ID)
        return 0;
    uint16_t cell = *(const uint16_t *)(view + LXR_LOAD_CELL);
    unsigned row = (cell >> 4) & 0xfu, col = cell & 0xfu;
    if (row < 4u && col < 4u) {
        unsigned q = row * 4u + col;
        lxr_set_param_b2(mem, 0, q, P_LXR_VOICE, 1); /* Drum 1 + DYN_WANT(LXR|INSERT) */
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
    if (v == 0u || v > LXR_NUM_VOICES)
        return 0;
    static const char *const tile_names[6] = {
        "LXR Drum 1", "LXR Drum 2", "LXR Drum 3", "LXR Snare", "LXR Cymbal", "LXR HiHat"
    };
    const char *s = tile_names[v - 1u];
    unsigned i = 0;
    while (s[i] && i < 63u) {
        out[i] = (uint8_t)s[i];
        i++;
    }
    out[i] = 0;
    out[0x4c] = 1u; /* loaded flag */
    return 1;
}
