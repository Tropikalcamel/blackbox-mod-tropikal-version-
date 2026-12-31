/*
 * GOAT (Roi, 2026-12-30): the physical modelling engine. One pad = one drum with four strokes; a drum is a set of numbers
 * (struct goat_patch) that comes from an instrument file (instr.h, the `goat` lines). Taarija, Bendir ... are files, not models.
 *
 * Underneath a GOAT pad is an LXR pad whose model (P_LXR_VOICE) is GOAT_MODEL, so notes, level, pad filter, FX and the screens
 * take the LXR pad's route (insert_dsp.c). Voices: a pool in a block of the sample heap (dynmem.c, DYN_GOAT), taken only
 * while a pad uses GOAT. Poly Mode on the Conf tab, Mono or Poly 2: how many hits of a pad sound at once.
 *
 * Model: 24 skin modes and the air in the pot (the lowest two coupled), three wall modes, two strings (delay lines), FM / AM /
 * wavefolders, a low pass gate (Plaits, MIT). It is the emulator v39's hitGen without the diode filter; test_goat.py holds the
 * two together. Not in GOAT 1a2: Burst and loaded pulses (xc 2 and 3 play the plain pulse), project file, knob page.
 */
#ifndef GOAT_H
#define GOAT_H
#include <stdint.h>
#include "dyn.h"

#define GOAT_MODEL    7u             /* P_LXR_VOICE's entry after the six LXR ones; a kit's slot cannot be one */
#define GOAT_MAGIC    0x54414f47u    /* "GOAT" */
#define GOAT_VOICES   4u             /* all pads together: the CPU does not carry more */
#define GOAT_TONES    48
#define GOAT_DL       2304           /* a string: 48000 / 30 Hz x 1.4 + 4 */
#define GOAT_WL       1024           /* the phase delay: 2 x 10 ms */
#define GOAT_FADE     64             /* a hit that is cut off fades over this many samples */
#define GOAT_STROKES  4

#define GOAT_NAME 64
struct goat_drum {
    float tune, decay, tilt, thick, glide, rough, sat, bfreq, couple, bring, air, cfreq, cring, clay, ratio, fm, am, growl, cfm,
          ceil, mfold, buzz, sdet, sring, sdly, fold, size, cbuzz, fbk, shkt, shake, shkr, hum, rise, cont, wall, sfold, fpath,
          gsk, shi, sht, sub, sbt, sbd, lpd, lpc, mft, msy,
          flt, gld, gsl;             /* flt, the filter: 0 = off (Roi, 2026-12-30: all drums), 1 = the low pass gate. gld: glide's
                                        time constant in s, 0 = a quarter of decay as the emulator page has it. gsl: glide's
                                        slope, 0 = exponential, -1 = a straight fall, 1 = a click first */
};
struct goat_stroke {
    float pos, hard, noise, mute, mdr, exl, exlp, nzlp, nzt, xc, wgt, bnc, ht, xln, xst, xsp;
};
#define GOAT_DN (sizeof(struct goat_drum) / 4u)
#define GOAT_SN (sizeof(struct goat_stroke) / 4u)
struct goat_patch {
    struct goat_drum d;
    struct goat_stroke s[GOAT_STROKES];
    char pulse[GOAT_STROKES][GOAT_NAME];     /* each stroke's recording for the exciter Sample: a wave file in \\INSTRUMENTS, or its whole path */
};
#define GOAT_PN (sizeof(struct goat_patch) / 4u)

struct goat_tone { float c, s, g, o, re, im; };

/* a recording, 16 bit, one channel, at most GOAT_PULSE_S long */
#define GOAT_PULSE_S .1f
struct goat_pulse { const int16_t *d; int n; float rate, e; };      /* e: goat_pulse_energy for this stroke, 0 = not known: estimated */
/* the hit of the exciters Burst and Sample, sample by sample */
struct goat_ex {
    int kind, i, n;                          /* 0 = none, 2 = Burst, 3 = Sample; the hit's n samples */
    float gain, env, fall, up;
    uint32_t r;
    float h[3], l[3], y[6];                  /* Burst: the high-pass and the low-pass */
    struct goat_pulse p;
    float at, step;                          /* Sample: where it starts, how fast it runs */
};
struct goat_voice {
    struct goat_drum d;
    struct goat_stroke s;
    float f0[4], f1[4];              /* the soft fold's four points, at the hit and where they go */
    float vel, level;
    int M, N, B, len, p, tn, exM, WL, jn;
    int32_t on;                      /* 0 = free */
    uint32_t pad, age;
    struct goat_tone t[GOAT_TONES];
    float w[GOAT_TONES], sg[GOAT_TONES], c0[GOAT_TONES], s0[GOAT_TONES], rb[GOAT_TONES];
    uint8_t bk[GOAT_TONES];
    float RR[6], II[6], PFs[12];
    int Z[2], wr[2], wp;
    float dn[2], lg[2], lh[2], lx[2];
    float fb, fs, mute, amp, ntau, ne, gt, gl, drive, sk, i1, i3, I2, amD, dry, mg, mn, e1d, e2d, e3d, at, fd, fc, ft, jg, hb, hc,
          hr, cw, RT[2], RK[2], f0r, exk, nzk, nte, nta, nv, mso, mk0, mdc;
    float mf_off, mf_r, mf_v0, mf_F0, mf_dc, mf_sg, suW, suA, suE, suD, suS, hT, gfm, lS, lL, ga, lfb, lpk, lup, lk, lc303, hK, hB1,
          hB2, hkr, hkl, hG, em;
    float ctM, ctK, ctMu, ctW2, ctA, ctV, ctX;
    int ctN;
    uint32_t rng, nr, hr0;
    float last, nf1, nf2, nzs, exs, hPr, hP, hx1, hx2, hy1, hy2, hl, hdk, hold, p1, p2, p3, e1, e2, e3, fp, bp, dp, h1, h2, rh[2],
          rv[2], yo, rl, ctg, hd, suP, shp, lv, li1, li2;
    float mod[4], is, mf0, suK, bend;   /* goat_move */
    int hiOn, suOn, ntOn, opOn, sf, exOn, nzOn, ctOn, m259, lpg, lon, still;
    struct goat_ex ex;
    float dl[2][GOAT_DL], W[GOAT_WL];
};

struct goat_pad {
    struct goat_patch p;
    uint32_t set;                    /* GOAT_MAGIC: p is filled */
    uint8_t reg[GOAT_STROKES], path, turn[7];
    float dv[GOAT_STROKES], pv[4];   /* Mute drift, the fold points */
};

/* the recordings: read from the card once each, whichever pads use them (goat_pulse.c) */
#define GOAT_FILES 64u
#define GOAT_PCM   65536u            /* samples for all of them: 13 of 100 ms, 37 of the 40 ms ones */
enum { GF_FREE, GF_LOAD, GF_READY, GF_BAD, GF_FULL };        /* BAD: not there, or no wave file; FULL: no room */
struct goat_file {
    char name[GOAT_NAME];
    uint32_t at, n;                  /* its place in pcm[], its length (0 = none yet) */
    float rate;
    uint32_t state;
};

struct goat_bank {
    uint32_t magic, rng, seed, age;
    struct goat_pad pad[16];
    float fade[16][GOAT_FADE];
    uint32_t fading;                 /* bit per pad: fade[] holds the end of a hit that was cut */
    struct goat_voice v[GOAT_VOICES];
    volatile uint8_t pick[16][GOAT_STROKES];     /* each stroke's file + 1, 0 = none or not ready */
    struct goat_file file[GOAT_FILES];
    struct { volatile float xln, xst, xsp, e; } sum[16][GOAT_STROKES];     /* each pulse's energy as its stroke plays it: the GUI task works it out */
    int16_t pcm[GOAT_PCM];
};

/* The mod matrix' targets (Roi, 2026-12-31: a short list, most sources are LFOs). The first four move a hit while it sounds, the others
 * are read when it begins. In a pad's slots each has the number of an LXR knob, so the project and instrument files know its name;
 * the audio engine passes these numbers over (test_engine_ids.py). An amount of 100 % is the knob's whole way. */
enum { GM_TUNE, GM_FM, GM_MFOLD, GM_SUB, GM_LIVE, GM_DECAY = GM_LIVE, GM_PENV, GM_POS, GM_HARD, GM_COUNT };
extern const uint16_t goat_mod_ids[GM_COUNT];
unsigned goat_target(unsigned page, unsigned k);                                                    /* the knob's number there, 0 = it is no target */

/* goat_dsp.c */
void goat_move(struct goat_voice *v, const float *m, int now);   /* audio task, each block: m[GM_LIVE], -1 .. 1 of a knob's way; now = at once */
void goat_hit(struct goat_voice *v, const struct goat_drum *d, const struct goat_stroke *s, float vel, int seed, const struct goat_pulse *p);      /* p: Sample's, 0 = not there: the plain pulse */
float goat_pulse_energy(const struct goat_stroke *s, const struct goat_pulse *p);               /* GUI task: up to 350,000 instructions */
void goat_run(struct goat_voice *v, float *out, int n);          /* adds nothing: writes n samples, v->on = 0 at the end */

struct goat_mark { float hz, level; int kind; };
int goat_tones(const struct goat_drum *d, const struct goat_stroke *s, struct goat_mark *out);        /* GUI task: the Model page's picture */

/* goat.c, bank 2. bank: the DYN_GOAT block or 0 */
struct goat_bank *goat_of(uint8_t *mem);
void goat_note(struct goat_bank *b, unsigned q, unsigned note, unsigned vel, int voices, const float *mod);     /* audio task; mod[GM_COUNT] */
void goat_render(struct goat_bank *b, unsigned q, float gain, float *l, float *r, int n, const float *mod);     /* audio task */
void goat_quiet(struct goat_bank *b, unsigned q);                                                   /* audio task: the pad is no GOAT any more */
int goat_busy(const struct goat_bank *b, unsigned q);
void goat_default(struct goat_patch *p);
int goat_line(struct goat_patch *p, const char *after_goat);                                        /* "tune 260" */
unsigned goat_text(const struct goat_patch *p, unsigned i, char *to, unsigned size);                /* the i-th line, 0 = none left */
int goat_give(uint8_t *mem, unsigned q, const struct goat_patch *p);                                /* GUI task; 0 = no block yet */
const struct goat_patch *goat_get(uint8_t *mem, unsigned q);
/* A pad's drum as it was loaded, from a file or the project: what Reset brings back, and where a drum waits for the block
 * (dynmem.c takes it about a second after a project is open). In the permanent block, one for each pad. */
struct goat_keep {
    uint32_t magic;
    volatile uint32_t wait, known;   /* bit per pad: p[] still has to go to the block; p[] was filled */
    struct goat_patch p[17];         /* [16]: instr.c's reader */
    /* a pulse on its way from the card: the disk task reads, the GUI task does the rest */
    struct goat_io {
        volatile uint8_t req, ok;    /* req: 1 = asked, 2 = being read, 0 = done (the disk task) */
        uint8_t step, tries;
        uint32_t bank, file;         /* the block and the file[] it is for */
        uint32_t at, want;           /* place in the file, bytes asked for */
        volatile uint32_t got;
        uint32_t left, put, asked;   /* bytes of sound still to read; samples done; when it was asked */
        uint16_t tag, ch, bits, frame;
        uint32_t rate;
        char path[GOAT_NAME + 16];
        uint8_t buf[1536];
    } io;
};
#define GOAT_READER 16u
_Static_assert(sizeof(struct goat_keep) <= GOAT_KEEP_BYTES, "goat_keep exceeds its part of the permanent block");
void goat_load(uint8_t *mem, unsigned q, const struct goat_patch *p);                               /* the pad's drum from now on */
struct goat_patch *goat_reader(uint8_t *mem);                                                       /* the drum of the `goat` lines being read */
void goat_reset(uint8_t *mem, unsigned q);                                                          /* back to it; the Taarija if none was loaded */
void goat_poll(uint8_t *mem);                                                                       /* GUI task, every frame */
void goat_forget(uint8_t *mem);                                                                     /* before a project load */
const struct goat_patch *goat_drum_of(uint8_t *mem, unsigned q);                                    /* also while it waits */
/* the project file: <goat tune="260000000" ... pos1="120000" ...> in the pad's <lpad>; whole numbers, 1 = 0.000001 (0.0001 for the wide
   ranges). A number that is missing is the Taarija's */
void goat_save_xml(void *prn, const struct goat_patch *p);
void goat_load_xml(void *lpad, uint8_t *mem, unsigned q);                                           /* and goat_load */
/* goat_pulse.c: the recordings */
void goat_pulse_poll(uint8_t *mem);                                                                 /* GUI task, from goat_poll */
void goat_pulse_disk(uint8_t *mem);                                                                 /* disk task */
int goat_pulse_set(uint8_t *mem, unsigned q, unsigned stroke, const char *path);                    /* 0 = the path is too long */
int goat_pulse_state(uint8_t *mem, unsigned q, unsigned stroke);                                    /* GF_FREE = none asked for, -1 = no drum there yet */
int goat_x(float hz);                                                                               /* its column */
/* the knobs, GUI task. page 0 to 5: the GOAT tab (Skin, Strings, Tone, Hit, Exciter, Pitch); GOAT_MAIN: Main's seven after LEVEL. Values run 0 .. 1000 */
#define GOAT_TONE 2u
#define GOAT_HIT  3u
#define GOAT_EXC  4u
#define GOAT_PITCH 5u
#define GOAT_MAIN 6u
const char *goat_knob_name(unsigned page, unsigned k);                                              /* 0 = there is none */
int goat_knob_get(const struct goat_patch *p, unsigned page, unsigned k, unsigned stroke);
void goat_knob_text(const struct goat_patch *p, unsigned page, unsigned k, unsigned stroke, char *to, unsigned size);
void goat_knob_set(uint8_t *mem, unsigned q, unsigned page, unsigned k, unsigned stroke, int v);
void goat_draw(const struct goat_patch *p, uint8_t *buf, int cw, int ch);                              /* GUI task */
#endif
