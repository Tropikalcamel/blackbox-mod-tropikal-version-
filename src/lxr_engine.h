/*
 * lxr_engine.h - Blackbox Bank 2 wrapper for Erica Synths LXR-02 6-voice drum synth DSP
 *
 * Copyright (C) 2012-2026 Erica Synths (upstream LXR-02 DSP, GPL-3.0-only)
 * Blackbox integration: Bank 2 leaf DSP, zero .bss / zero .data, SDRAM state via dynmem (DYN_LXR).
 */
#ifndef LXR_ENGINE_H
#define LXR_ENGINE_H

#include <stdint.h>

#define LXR_NUM_VOICES 6
#define LXR_MAGIC      0x3152584Cu /* "LXR1" */
#define LXR_SUBBLOCK   32

/* LXR param IDs (verified free < 500 on SONG 0n5; 0 pad-store entries, stored in DYN_LXR + savexml.c) */
#define P_LXR_VOICE    0x17au  /* 0..6: Off, Drum 1, Drum 2, Drum 3, Snare, Cymbal, HiHat */
#define P_LXR_WAVE     0x16fu  /* 0..5: Sine, Tri, Saw, Rect, Noise, PWM */
#define P_LXR_FM_AMT   0x178u  /* 0..1000 */
#define P_LXR_FM_FRQ   0x17bu  /* 0..1000 */
#define P_LXR_FM_WAV   0x184u  /* 0..5: Sine, Tri, Saw, Rect, Noise, PWM */
#define P_LXR_P_AMT    0x186u  /* -1000..2000; above 1000 it goes on to 32 times, as the LXR (LXR 1h) */
#define P_LXR_P_DEC    0x188u  /* 0..1000 */
#define P_LXR_CLICK    0x194u  /* 0..1000 */
#define P_LXR_DRIVE    0x19au  /* 0..1000 */
#define P_LXR_PWM      0x13cu  /* 0..1000 */
#define P_LXR_CLK_NUM  0xebu   /* 0..15 */
#define P_LXR_SNAP     0xecu   /* 0..1000 */
#define P_LXR_FLT      0xedu   /* 0..6: LP, HP, BP, Notch, Peak, LP2, BB */
#define P_LXR_MOD      0xeeu   /* 0..1000: Drum Mod/Mix / Cym&HH FM2 Amt */
#define P_LXR_DECIM    0xdeu   /* 0..1000: Drum Decimate (aliased by P_LXR_FM2_FRQ on Cym/HH) */
#define P_LXR_COARSE   0xd1u   /* 0..127: OSC coarse tune (default 48) */
#define P_LXR_RPT      0xd4u   /* 0..7: Snare/Cymbal AEG repeat count (808/909 clap) */
#define P_LXR_FM2_WAV  0xe0u   /* 0..5: Cymbal/HiHat Mod Osc 2 waveform */
#define P_LXR_NOI_FRQ  0x19cu  /* 0..127: Snare noise coarse tune (default 96) */
#define P_LXR_OSC_NOI  0x1b5u  /* 0..1000: Snare Osc/Noise mix (default 500) */
#define P_LXR_FM2_FRQ  0x1e5u  /* 0..1000: Cymbal/HiHat FM2 Freq (aliases slot 13) */
#define P_LXR_P_SLP    0x9eu   /* 0..1000: pitch envelope slope, Drum and Snare (500 = straight, as before LXR 1g) */
#define P_LXR_FLT_DRV  0xc7u   /* 0..1000: what goes into the LXR filter (the original's filter drive) */
#define P_LXR_COUNT    21u
extern const uint16_t lxr_ids[P_LXR_COUNT];
#define LXR_FLT_BB     6u      /* P_LXR_FLT's last entry: the LXR filter is off and the Blackbox 24 dB filter does it */

struct lxr_params {
    uint8_t wave, fm_wav, fm2_wav, clk_num, flt, coarse, rpt, noi_frq;
    float fm_amt, fm_frq, p_amt, p_dec, click, drive;
    float pwm, snap, mod, decim, osc_noi, p_slp, flt_drv;
};

/* Bank 1 / Bank 2 shared header of struct lxr_state (must match src/lxr/lxr_ctx.h) */
struct lxr_head {
    uint32_t magic;
    uint16_t active_mask;
    uint16_t _pad0;
    int16_t pad_p[16][P_LXR_COUNT];
};

/* Persistent reload cache in DYN_LXR_CFG_OFFSET (never freed) */
struct lxr_cfg_cache {
    uint32_t magic;
    uint16_t valid_mask;
    uint16_t _pad0;
    int16_t pad_p[16][P_LXR_COUNT];
};

struct lxr_state;

/* Bank 2 entry points (Bank 1 calls only when b2_live() / b2_present()) */
void lxr_init(struct lxr_state *st);
void lxr_register(void *table);
int  lxr_param_idx(unsigned pid);
int  lxr_get_param_b2(uint8_t *mem, struct lxr_state *st, unsigned q, unsigned pid);
void lxr_set_param_b2(uint8_t *mem, struct lxr_state *st, unsigned q, unsigned pid, int val);
void lxr_reset_pad_b2(struct lxr_state *st, unsigned q);
void lxr_sync_pad_b2(uint8_t *mem, struct lxr_state *st, unsigned q, const void *store, int muted);
void  lxr_note_mod_b2(struct lxr_state *st, unsigned q, const void *store, uint8_t note, uint8_t vel);
void  lxr_block_update_b2(uint8_t *mem, struct lxr_state *st, unsigned q, const uint8_t *pad, const void *store, uint32_t frames);
float lxr_mod_src_b2(uint8_t *mem, unsigned q, uint16_t src);
void lxr_trigger(struct lxr_state *st, unsigned q, unsigned model, uint8_t note, uint8_t vel);
void lxr_post_trigger(struct lxr_state *st, unsigned q, uint8_t note, uint8_t vel);
void lxr_apply_params(struct lxr_state *st, unsigned q, unsigned model, const struct lxr_params *p);
void lxr_render_voice(struct lxr_state *st, unsigned q, unsigned model, float *l, float *r, int nframes);
float lxr_gain_b2(const struct lxr_state *st, unsigned q);
uint8_t *lxr_filt_obj_b2(struct lxr_state *st, unsigned q);
void lxr_save_xml_b2(void *prn, uint8_t *mem, struct lxr_state *st);
void lxr_load_xml_b2(void *doc, uint8_t *mem);
void lxr_load_tick_b2(uint8_t *mem, uint8_t *view);
int  lxr_load_msg_b2(uint8_t *mem, uint8_t *view, const uint16_t *msg);
int  lxr_pad_tile_b2(uint8_t *mem, const void *ref, uint8_t *out);

#endif /* LXR_ENGINE_H */
