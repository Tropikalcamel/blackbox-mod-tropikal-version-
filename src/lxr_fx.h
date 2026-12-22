/*
 * lxr_fx.h - LXR-02 Drive (Tube / Fold / Clip) and Ring Modulator per-pad insert FX (Bank 2)
 *
 * Copyright (C) 2012-2026 Erica Synths (upstream LXR-02 Distortion/Ringmod DSP, GPL-3.0-only)
 * Blackbox integration: Bank 2 leaf DSP, zero .bss / zero .data, state unioned in struct ins_state (0 extra SDRAM).
 */
#ifndef LXR_FX_H
#define LXR_FX_H

#include <stdint.h>

/* Param IDs (verified free < 500; Mix reuses P_INS_MIX 0x1be -> 7 new pad-store entries, 109/112) */
#define P_INS_LD_MODEL 0xafu  /* 0..2: Tube, Fold, Clip */
#define P_INS_LD_DRIVE 0xb0u  /* 0..1000 */
#define P_INS_LD_COLOR 0xb1u  /* 0..1000 */
#define P_INS_LD_TONE  0xb2u  /* 0..1000 */
#define P_INS_LD_OUT   0xb3u  /* 0..1000 */
#define P_INS_RM_WAVE  0xc5u  /* 0..4: Sine, Tri, Saw, Rect, Noise */
#define P_INS_RM_FREQ  0xc6u  /* 0..1000 */

enum { LXR_DRV_TUBE, LXR_DRV_FOLD, LXR_DRV_CLIP, LXR_DRV_MODELS };
enum { LXR_RM_SINE, LXR_RM_TRI, LXR_RM_SAW, LXR_RM_RECT, LXR_RM_NOISE, LXR_RM_WAVES };

/* Unioned with line[2][INS_LINE] (8192 B) inside struct ins_state -> 0 extra SDRAM */
struct lxr_drv_state {
    double hp1[2], hp3[2], lp1[2], lp2[2], lp3[2], slew[2], last[2];
    float dc_x[2], dc_y[2];
};

struct lxr_rm_state {
    uint32_t phase, rng;
};

void lxr_drv_block(struct lxr_drv_state *s, unsigned model, float drive, float color, float tone, float out, float mix,
                   float *l, float *r, int n);
void lxr_rm_block(struct lxr_rm_state *s, unsigned wave, float freq, float mix, float *l, float *r, int n);

#ifdef __arm__
void lxr_fx_register_b2(void *table);
void lxr_fx_defaults_b2(void *store);
#endif

#endif /* LXR_FX_H */
