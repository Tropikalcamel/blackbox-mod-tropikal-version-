/*
 * Lotar (Roi, 2026-12-31): physical modelling Berber skin lute engine, Bank 2.
 * Model: 4 nylon strings (phase-delay-correct Karplus-Strong loop + 4-stage allpass dispersion),
 * 6 exciters (Plectrum, Finger, Thumb slap, Hammer, Particles, Sample), shared 12-mode skin/measured
 * bowl body + air, soft fold + FM colour, Hertz contact hand knock, 3-ring / 12-mode bell metal rattle,
 * antiderivative drive, notch filter, high cut, hand variation drift, and Option A live free-time Strum.
 *
 * Underneath a Lotar pad is an LXR pad whose model (P_LXR_VOICE) is LOTAR_MODEL (8), sharing GOAT's
 * Bank 1 hooks (0 B Bank 1 cost), zero new setting IDs, and sharing GOAT_KEEP_OFFSET per-pad storage
 * as a union (0 B DYN_END growth). Runtime voices live in heap slot DYN_LOTAR (allocated only while used).
 */
#ifndef LOTAR_H
#define LOTAR_H
#include <stdint.h>
#include "dyn.h"
#include "goat.h"

#define LOTAR_MODEL   8u             /* P_LXR_VOICE entry after GOAT_MODEL (7) */
#define LOTAR_MAGIC   0x52544f4cu    /* "LOTR" */
#define LOTAR_VOICES  4u             /* pool across all Lotar pads (Mono or Poly 2 per pad) */
#define LOTAR_DL      1152           /* 48000 / 45 Hz * 1.05 + 3 */
#define LOTAR_EXCB    544            /* max pick comb delay: 0.5 * 1056 + margin */
#define LOTAR_MODES   12
#define LOTAR_BELL    12
#define LOTAR_FADE    64
#define LOTAR_NAME    64

/* All lotar-v10.html D0 parameters in struct order matching l_rng[] in lotar.c */
struct lotar_params {
    float exc, exl, hard, pick, sstart, slen, sspeed, smp, splay, skey;
    float nzl, nzc, rel;
    float mix, couple;
    float sat, t60, bright, neck, sh;
    float bt, bsh, body, bat, ring, bh, air;
    float ca, cb, fmr, fpath;
    float knock, ht, kw, kb, sn;
    float rattle, rt, rf;
    float drv, nd, nf, nw, hc, olv, spread;
    float rub, rate, sweep, open, swell;
    float hand, tun, scale, ear;
    float off[4];
};
#define LOTAR_PN (sizeof(struct lotar_params) / 4u)

struct lotar_patch {
    struct lotar_params d;
    char sample[LOTAR_NAME];
};
_Static_assert(sizeof(struct lotar_patch) <= sizeof(struct goat_patch),
               "lotar_patch must fit inside goat_keep per-pad union");

/* Per-string Karplus-Strong + on-the-fly exciter state */
struct lotar_str {
    float f, N, a, Z, g, w0, zf;
    int L, wp, hit, n, d, dn, zi;
    float sv, sp, ph, pm, en, pk, dp, I, v, nzA, en_sq;
    float cs, ax[4], ay[4];
    /* Sample-by-sample exciter + pick comb */
    int ex_kind, ex_i, ex_len, ex_pk, ex_cbw, ex_total;
    float ex_gain, ex_lp, ex_lpc, ex_q, ex_p1, ex_p2, ex_p3;
    float ex_cw, ex_c0, ex_c1;       /* Chebyshev cosine recurrence for Finger / Thumb / Hammer Hann window */
    uint32_t ex_rng;
    const int16_t *ex_pcm;
    int ex_pcm_n;
    float ex_pcm_rate;
    float ex_cb[LOTAR_EXCB];
    float dl[LOTAR_DL];
};

/* One Lotar voice (up to 4 strings over 1 shared modal skin bowl + Option A live Strum) */
struct lotar_voice {
    struct lotar_params p;
    int32_t on;                      /* 0 = free */
    uint32_t pad, age;
    uint8_t note, is_strum, held_idx, nstr;
    uint8_t released, strum_lift, strum_up, _r0;
    float vel, level, gain, choke_g, choke_k;
    int sample_i, last_hit, rel_at, ata, atb;
    /* Hand & path drift */
    uint32_t rng, kr, nzr;
    float f0[4], f1[4], pf[8], pf0[4]; /* 4 fold points [place, depth] + hoisted z0/(n0*n0) */
    float fold_tab[129];             /* 128-interval LUT of soft_fold(w) over w in [-1, 1] */
    int ft;
    /* Body modal bank (12 modes + air = 13) */
    float re[LOTAR_MODES + 1], im[LOTAR_MODES + 1];
    float bc[LOTAR_MODES + 1], bsn[LOTAR_MODES + 1], bgg[LOTAR_MODES + 1];
    /* Hand knock & contact model */
    int kn, kT, ctOn, ctN, ct0;
    float kv, cr, cl, cd;
    float ctX, ctV, ctK, ctM, ctMu, ctW2, ctA;
    /* Metal rattle (3 rings -> 3 or 12 bell modes) */
    int rg_n, mt_n;
    float rz[3], rv[3], rl[3], mv, mk;
    float mt_c[LOTAR_BELL], mt_s[LOTAR_BELL], mt_re[LOTAR_BELL], mt_im[LOTAR_BELL], mt_g[LOTAR_BELL];
    /* Output chain: neck shelf, DC, antiderivative drive, notch, tone LP, high cut */
    float nk, ns, nl, dc, lf, tl;
    float dg, dk, u0, L0;
    int no_on;
    float nb, n1, n2, z1, z2;
    float hc_k, hc1, hc2, nzk, nzd, nz1, nz2, ea, ed, colour, sfold, fm;
    /* Silence detector */
    float q0, qb;
    /* Option A live Strum state (zero lookahead) */
    float st_t, st_tup, st_trel, st_crel, st_next, st_rel_t;
    int st_k, st_pend_n;
    uint32_t st_rng, st_seed;
    int st_pend_t[4], st_pend_s[4];
    float st_pend_v[4];
    uint32_t st_pend_sd[4];
    /* Mod targets live */
    float mod[4];
    struct goat_pulse pu;            /* optional imported WAV for Sample exciter */
    struct lotar_str s[4];
};

struct lotar_pad {
    struct lotar_patch p;
    uint32_t set;                    /* LOTAR_MAGIC: p is filled */
    uint8_t hreg, path_reg, _r[2];
    float hv[4], pv[4];
};

struct pm_bank;
#define lotar_bank pm_bank

/* 8 mod matrix targets reusing LXR knob IDs (4 live + 4 per-note) */
enum { LM_TUNE, LM_MIX, LM_DRIVE, LM_COLOUR, LM_LIVE, LM_DECAY = LM_LIVE, LM_BRIGHT, LM_PICK, LM_NOTCH, LM_COUNT };
extern const uint16_t lotar_mod_ids[LM_COUNT];
unsigned lotar_target(unsigned page, unsigned k);

/* UI pages: 0..4 = LOTAR tab (Body, Col, Strum, Hnd, Exc); 5 = Main */
#define LOTAR_BODY  0u
#define LOTAR_COL   1u
#define LOTAR_STRUM 2u
#define LOTAR_HND   3u
#define LOTAR_EXC   4u
#define LOTAR_MAIN  5u

/* lotar_dsp.c */
void lotar_voice_start(struct lotar_voice *v, const struct lotar_params *p, float freq, int is_strum,
                       int held_str, float vel, uint32_t seed, const float *hv, const float *mod, const struct goat_pulse *pu);
void lotar_voice_release(struct lotar_voice *v);
void lotar_voice_choke(struct lotar_voice *v);
void lotar_voice_move(struct lotar_voice *v, const float *mod);
void lotar_voice_run(struct lotar_voice *v, float *out, int n);

struct lotar_mark { float hz, level; int kind; }; /* 0=string, 1=body, 2=air */
int lotar_tones(const struct lotar_params *p, struct lotar_mark *out);

/* lotar.c (Bank 2) */
struct lotar_bank *lotar_of(uint8_t *mem);
void lotar_note(struct lotar_bank *b, unsigned q, unsigned note, unsigned vel, int voices, const float *mod);
void lotar_note_off(struct lotar_bank *b, unsigned q, unsigned note);
void lotar_render(struct lotar_bank *b, unsigned q, float gain, float *l, float *r, int n, const float *mod);
void lotar_quiet(struct lotar_bank *b, unsigned q);
int lotar_busy(const struct lotar_bank *b, unsigned q);
void lotar_default(struct lotar_patch *p);
int lotar_line(struct lotar_patch *p, const char *after_lotar);
unsigned lotar_text(const struct lotar_patch *p, unsigned i, char *to, unsigned size);
int lotar_give(uint8_t *mem, unsigned q, const struct lotar_patch *p);
const struct lotar_patch *lotar_get(uint8_t *mem, unsigned q);
void lotar_load(uint8_t *mem, unsigned q, const struct lotar_patch *p);
struct lotar_patch *lotar_reader(uint8_t *mem);
void lotar_reset(uint8_t *mem, unsigned q);
void lotar_poll(uint8_t *mem);
const struct lotar_patch *lotar_patch_of(uint8_t *mem, unsigned q);
void lotar_save_xml(void *prn, const struct lotar_patch *p);
void lotar_load_xml(void *lpad, uint8_t *mem, unsigned q);
int lotar_x(float hz);
void lotar_draw(const struct lotar_patch *p, uint8_t *buf, int cw, int ch);
const char *lotar_knob_name(unsigned page, unsigned k);
const char *lotar_knob_name_p(const struct lotar_patch *p, unsigned page, unsigned k);
int lotar_knob_get(const struct lotar_patch *p, unsigned page, unsigned k);
void lotar_knob_text(const struct lotar_patch *p, unsigned page, unsigned k, char *to, unsigned size);
void lotar_knob_set(uint8_t *mem, unsigned q, unsigned page, unsigned k, int v);
void lotar_scale_notes(const struct lotar_patch *p, uint8_t out_midi[6], uint8_t out_open[6]);
void lotar_pulse_poll(uint8_t *mem);
int lotar_pulse_set(uint8_t *mem, unsigned q, const char *path);
int lotar_pulse_state(uint8_t *mem, unsigned q);
#endif
