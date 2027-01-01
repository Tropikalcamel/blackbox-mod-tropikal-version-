/*
 * Clip pads, the screen side of clipsel.c: the Waveform screen's Start / End / Beats / BPM knobs, the position knobs'
 * acceleration and the tempo detector's driver. Original 1010music Blackbox, firmware 3.1.9.
 *
 * BANK 2 (SEQ 0c.5, for room in bank 1). Every entry point is called through its bank-1 stand-in in clipsel.c, which
 * runs it only when b2_live() and hands it stretch.c's area (bk: bank 2 may not call the cave and has no RAM of its own);
 * without bank 2 the stand-in does what stock does there. The engine side (setup, the spawns, the block, the resets)
 * stays in bank 1: it runs while a preset loads at boot, before b2_live() can say yes.
 */
#include "synkit.h"
#include <stdint.h>
#include "stretch.h"
#include "dyn.h"
#include "lxr_engine.h"
#include "goat.h"
#include "lotar.h"
#include "instr.h"

#pragma GCC optimize("Os", "no-tree-loop-distribute-patterns")

#define FN(addr) ((addr) | 1u)
typedef int (*setting_fn)(const void *store, int param);
typedef int (*src_len_fn)(void *sample);
typedef unsigned (*src_rate_fn)(void *sample);
typedef int (*spawn_fn)(uint8_t *pad, uint8_t *layer, int delay, int index, void *clk, int note, int flag);
typedef void (*regrid_fn)(uint8_t *pad, int a1, int a2, int a3);
typedef float (*exp2_fn)(float x);
typedef float (*modpitch_fn)(uint8_t *mod);
typedef void (*hint_fn)(void *sample, int pos);
typedef void (*wave_list_fn)(uint8_t *wave, uint8_t *list);
typedef void (*view_int_fn)(uint8_t *view, int v);
typedef void (*knob_fn)(uint8_t *knob);
typedef void (*knob_label_fn)(uint8_t *knob, const char *label);
typedef void (*knob_int_fn)(uint8_t *knob, int v);
typedef void (*knob_range_fn)(uint8_t *knob, int lo, int hi);
typedef void (*post_fn)(uint8_t *view, void *msg);

#define fw_setting      ((setting_fn)FN(0x08093e9c))
#define fw_src_len      ((src_len_fn)FN(0x080636f0))
#define fw_src_rate     ((src_rate_fn)FN(0x0806377c))
#define fw_src_stereo   ((src_len_fn)FN(0x08063790))
#define fw_spawn        ((spawn_fn)FN(0x08065550))
#define fw_regrid       ((regrid_fn)FN(0x08064e7c))
#define fw_exp2         ((exp2_fn)FN(0x0805f728))
#define fw_modpitch     ((modpitch_fn)FN(0x0806fb30))
#define fw_hint         ((hint_fn)FN(0x0806375c))
#define fw_wave_slices  ((wave_list_fn)FN(0x080c6e8c))
#define fw_zoom_refresh ((view_int_fn)FN(0x080a52c4))
#define fw_knob_reset   ((knob_fn)FN(0x080b04c8))
#define fw_knob_label   ((knob_label_fn)FN(0x080b03c0))
#define fw_knob_type    ((knob_int_fn)FN(0x080b0b08))
#define fw_knob_range   ((knob_range_fn)FN(0x080b09e4))
#define fw_knob_value   ((knob_int_fn)FN(0x080b0790))
#define fw_post         ((post_fn)FN(0x080aed14))

#define P_SEL_START 0x15c         /* clean ids (SELECTION_RE.md 4); test_param_ids.py checks them */
#define P_SEL_END   0x15d
#define P_SEL_BEATS 0x15e
#define SEL_MIN     512           /* frames: a selection shorter than the two slice fades is ignored */
#define BEATS_MAX   512
#define SEL_BEATS_LONG 16         /* a detected tempo on a long file marks this many beats (Beats -> Auto stays a short turn) */
#define SEL_LONG_SECS  20.0f      /* tempo_dsp.c's loop length: a shorter file is a loop and keeps its whole length */
#define TOTAL_MAX   4096          /* beats played from Start (~34 min at 120 BPM) */
#define CLK_TEMPO   0x18          /* engine clock: the project tempo, float BPM */

/* class B pad */
#define PAD_ID      0x18
#define PAD_SOURCE  0x24
#define PAD_SEG     0x30
#define PAD_SYNC_ON 0x1f5
#define PAD_STEP    0x220
#define PAD_SEL_S   0x238         /* stock: 0, never read */
#define PAD_SEL_E   0x23c         /* stock: the file length, never read */
#define PAD_MARKERS 0x250
#define PAD_SLICER  0x254
#define PAD_PITCH   0xa80         /* 1/1000 semitone */
#define PAD_BEATCNT 0xb80
#define SEG_POS     0x08
#define SEG_END     0x10
#define SEG_RATE    0x18
#define SEG_FADEIN  0x24
#define SEG_HOLD    0x28
#define SEG_FADEOUT 0x2c
#define LAYER_MOD   0x94

#define APP_PADS    (0x24020088u + 0x1840u)          /* app pad stores: + row * 0xf0 + col * 0x30 */


static unsigned pad_index(const uint8_t *pad)
{
    uint32_t id = *(const uint32_t *)(pad + PAD_ID);
    return ((id >> 8) & 3) * 4 + (id & 3);
}

/* Stock's Auto rule (setup step 4) on n frames at rate frate and the given tempo: beats, 0 if under half a beat. */
static int auto_beats(int n, unsigned frate, float tempo)
{
    if (!frate || !(tempo > 0.0f))
        return 0;
    float L = (float)n / (float)frate * (tempo / 60.0f);
    int ticks = (int)(L * 960.0f + 0.5f), r = (int)((float)ticks / 960.0f + 0.5f), P = 960;
    if (r > 1) {
        int p = 1;
        while (p * 2 <= r)
            p *= 2;
        P = 960 * p;
    }
    int lo = ticks / P * P, hi = lo + P;
    int T = ticks - lo < hi - ticks ? lo : hi;
    return T / 960;
}

const char *chop_roll_text_b2(struct str_bank *b, int q, char *buf);   /* chop.c */

/* ---- knob acceleration on position knobs (SELECTION_WORKFLOW_RE.md 3) ---- */

static float log2_c(float x)                      /* bit trick + quadratic, error ~0.005 (compm.c's) */
{
    union { float f; uint32_t u; } v = {x};
    float e = (float)((int)((v.u >> 23) & 0xff) - 128);
    v.u = (v.u & 0x007fffffu) | 0x3f800000u;
    return e + (-0.34484843f * v.f + 2.02466578f) * v.f - 0.67487759f;
}

static float exp2_c(float x)
{
    if (x > 30.0f) x = 30.0f;
    if (x < -30.0f) return 0.0f;
    int i = (int)x - (x < 0.0f);
    float f = x - (float)i, p = 1.0f + f * (0.6565f + f * 0.3435f);
    union { float f; uint32_t u; } v = {p};
    v.u += (uint32_t)i << 23;
    return v.f;
}

typedef int (*accel_fn)(uint8_t *ring);
#define fw_accel    ((accel_fn)FN(0x080b0ce0))
#define KNOB_RING   0x294
#define KNOB_LO     0x14c
#define KNOB_HI     0x150
#define KNOB_SPP    0x28c         /* samples per step */
#define STEPS_TURN  20.0f         /* steps per knob turn at x1 (a guess: test_slice says 400 counts a step) */

/*
 * Stock's multiplier for a turning position knob (type 0xd: Start / End / Length / slice points), BL @0x080b0e88:
 * counts per ms over the last 8 readings, 1..6. Fine for a short sample, hopeless across a long one (a step is a
 * pixel of the waveform). Asked for (10-24): faster turns, bigger steps. Slow stays x1; full speed crosses the whole
 * range in about 1.5 turns; between them a square curve, so a medium turn is still controllable.
 */
int sel_accel_b2(uint8_t *ring)
{
    int m = fw_accel(ring);
    if (m <= 1)
        return m;
    const uint8_t *knob = ring - KNOB_RING;
    int spp = *(const int32_t *)(knob + KNOB_SPP), lo = *(const int32_t *)(knob + KNOB_LO);
    int hi = *(const int32_t *)(knob + KNOB_HI);
    if (spp < 1)
        spp = 1;
    float steps = (float)(hi - lo) / (float)spp, top = steps / (3.0f * STEPS_TURN);
    if (top <= 6.0f || m <= 2)
        return m;
    /* m x (top / 6)^(((m - 2) / 4)^2): 3 -> ~1.4x stock, 4 -> ~4x, 5 -> ~25x, 6 -> full speed, about 3 turns across.
       (3.4.e's square curve jumped hundreds of steps on a gentle turn of a long file: glass test 10-25) */
    float x = (float)(m - 2) / 4.0f;
    int r = (int)((float)m * exp2_c(x * x * log2_c(top / 6.0f)) + 0.5f);
    return r > m ? r : m;
}


/* ---- tempo detection (tempo_dsp.c in bank 2): one job, a step per audio block ---- */

#define TEMPO_WAIT 4000          /* blocks (~20 s) a request waits for the pad's engine object before it fails */

/* stretch_tick, audio task, every block: start a job the screen asked for, or take its next step */
void sel_tempo_tick_b2(struct str_bank *b)
{
    struct tempo_job *j = &b->tj;
    if (j->req != j->served) {
        int q = j->req_pad;
        uint8_t *eng = q >= 0 && q < 16 ? b->clip[q].eng : 0;
        void *obj = eng && (int)pad_index(eng) == q ? *(void **)(eng + PAD_SOURCE) : 0;   /* Clip or Slicer (ChopShop) */
        if (!obj) {
            /* setup has not run for this pad yet (3.4.g dropped the request here, silently): ask again next block */
            if (++j->misses < TEMPO_WAIT)
                return;
            j->served = j->req;
            j->pad = q;
            j->obj = 0;                                 /* take_tempo: "Fail 1" */
            j->state = TEMPO_FAILED;
            return;
        }
        j->served = j->req;
        /* tempo_start (bank 2) leaves these from the last job, and the job starts as SDRAM garbage at power-on: a stale
           loop flag makes the sweep score with the loop prior (the first detection after each boot: 129.4 for 194.5,
           read over USB 10-25). Cleared here so bank 2 stays as it is; move into tempo_start at the next bank 2 rewrite. */
        j->loop = 0;
        j->total = 0.0f;
        j->n_top = 0;
        j->idx = 0;
        j->cand = 0.0f;
        j->refine_hi = 0.0f;
        j->best_bpm = 0.0f;
        j->best_score = 0.0f;
        j->fetch = tempo_fw_fetch;
        j->misses = 0;
        tempo_start(j, q, obj, fw_src_len(obj), fw_src_rate(obj), fw_src_stereo(obj));
        return;
    }
    if (j->state > TEMPO_IDLE && j->state < TEMPO_DONE)
        tempo_step(j, b->scratch);
}

/* ---- the Waveform screen ---- */

typedef void (*text_fn)(void *text, const char *s);
#define fw_text_set ((text_fn)FN(0x080c3b98))
#define KNOB_TEXT   0x9c

static int sel_status(struct str_bank *bk, const uint8_t *knob);   /* below: 0 a set tempo, 1 detecting, 2 a guess, 10 + n failed */

/*
 * Every knob's value text goes through here (BL @0x080b06e4 in stock's formatter FUN_080b0528, which every value set
 * runs, changed or not). The BPM knob holds tenths; stock prints them as a whole number ("%ld"), so print "123.6"
 * instead (asked for 10-25), "~123.6" while Beats is Auto (stock's guess from the project tempo: 3.4.g showed it like a
 * detected tempo, glass test 10-25), "Detect.." while the detector runs for this pad, "Fail n" when it gave up. Beats 0
 * reads "Guess" (picked: stock's Beat Count on the Clip POS page already says "Auto"). Others: untouched.
 */
void sel_knob_text_b2(struct str_bank *bk, void *text, const char *s)
{
    const uint8_t *knob = (const uint8_t *)text - KNOB_TEXT;
    int id = *(const int *)(knob + 0x14);
    if (id == 0x3e3) {                                  /* K_BEATS (defined below): knob 0 Detect, 1 Guess, n + 1 = n beats */
        int v = 0;
        for (const char *p = s; *p >= '0' && *p <= '9'; p++) v = v * 10 + (*p - '0');
        if (v < 2) {
            fw_text_set(text, v ? "Guess" : "Detect");   /* "Guess", not "Auto": stock's Beat Count says Auto (picked 10-25) */
            return;
        }
        char b[8];
        int i = 7;
        b[i] = 0;
        v--;
        do { b[--i] = (char)('0' + v % 10); v /= 10; } while (v && i);
        fw_text_set(text, b + i);
        return;
    }
    if (id == 0x161) {                                  /* ChopShop's Roll (chopmode.c): its cue, not the number */
        char buf[16];                                   /* the knob's view is not known here: the run's own pad (the
                                                           tick, chopmode.c, checks the view's pad every frame) */
        fw_text_set(text, chop_roll_text_b2(bk, CHOP_ANY_PAD, buf));
        return;
    }
    if (id == (int)P_LXR_VOICE || id == (int)P_LXR_WAVE) {
        static const char *const models[9] = {"Off", "Drum 1", "Drum 2", "Drum 3", "Snare", "Cymbal", "HiHat", "GOAT", "Lotar"};
        static const char *const waves[6]  = {"Sine", "Tri", "Saw", "Rect", "Noise", "PWM"};
        int v = 0;
        for (const char *p = s; *p >= '0' && *p <= '9'; p++) v = v * 10 + (*p - '0');
        if (id == (int)P_LXR_VOICE)
            fw_text_set(text, models[v < 0 ? 0 : v > 8 ? 8 : v]);
        else
            fw_text_set(text, waves[v < 0 ? 0 : v > 5 ? 5 : v]);
        return;
    }
    if (id != 0x3e4) {                                  /* K_BPM */
        fw_text_set(text, s);
        return;
    }
    int st = sel_status(bk, knob);
    if (st == 1) {
        fw_text_set(text, "Detect..");
        return;
    }
    if (st >= 10) {
        char f[8] = "Fail 0";
        f[5] = (char)('0' + st - 10);
        fw_text_set(text, f);
        return;
    }
    int v = 0, neg = 0;
    const char *p = s;
    if (*p == '-') { neg = 1; p++; }
    while (*p >= '0' && *p <= '9') v = v * 10 + (*p++ - '0');
    char buf[16], tmp[12];
    int n = 0, w = v / 10, i = 0;
    if (st == 2) buf[n++] = '~';
    if (neg) buf[n++] = '-';
    do { tmp[i++] = (char)('0' + w % 10); w /= 10; } while (w && i < 11);
    while (i) buf[n++] = tmp[--i];
    buf[n++] = '.';
    buf[n++] = (char)('0' + v % 10);
    buf[n] = 0;
    fw_text_set(text, buf);
}

#define VIEW_WAVE     0x38
#define WAVE_DIRTY    0x32
#define WAVE_ZOOM     0x168
#define WAVE_PENDING  0x24c
#define WAVE_START    0x228
#define WAVE_LENGTH   0x234
#define WAVE_SHOW_SE  0x23a
#define VIEW_PAD      0x29c
#define VIEW_KNOB_TL  0x670
#define VIEW_KNOB_TR  0xc30
#define VIEW_KNOB_BL  0x950
#define VIEW_KNOB_BR  0xf10
#define VIEW_STORE    0x2370      /* the screen's copy of the pad's settings (FUN_080a54a0 reads 0x8b there) */
#define VIEW_LENGTH   0x2390
#define KNOB_PARAM    0x14
#define KNOB_STEP     0x28c
#define KNOB_TYPE_INT 1
#define KNOB_TYPE_POS 0xd
#define P_MODE        0x8b        /* 1 = Clip */
#define K_BEATS       0x3e3       /* private knob ids (slice.c has 0x3e0..0x3e2) */
#define K_BPM         0x3e4
#define MSG_PARAM     0x6e
#define MSG_TAG       0x080cfba4u

struct msg {
    uint16_t id, _r0;
    uint32_t tag;
    uint16_t pad, _r1;
    int32_t a, b;
    uint32_t c;
};

/* The screen's pad id (view + 0x29c) is the app's cell id, row << 4 | col (as solo.c's mixer cells; stock compares it
   with message cell ids @0x080a6c2c). NOT the engine's row << 8 | col: 3.4.e decoded it that way, so every pad off
   the bottom row asked about the wrong pad (no auto tempo, a wrong BPM readout: glass test 10-25). */
static int view_q(const uint8_t *view)
{
    uint16_t id = *(const uint16_t *)(view + VIEW_PAD);
    return ((id >> 4) & 3) * 4 + (id & 3);
}

/* Per-view state the knobs need between turns: Patch RAM is full, so it rides in the SDRAM area (by pad). The view's
   pad id: view_q. */
static struct str_clipinfo *info_for(struct str_bank *bk, uint8_t *view)
{
    struct str_bank *b = bk;
    return b ? &b->clip[view_q(view)] : 0;
}

/* the project tempo, as the engine's clock had it last block (sel_block); 120 until a Clip pad has run */
static float b_tempo(struct str_bank *bk)
{
    struct str_bank *b = bk;
    return b && b->tempo > 20.0f && b->tempo < 400.0f ? b->tempo : 120.0f;
}

/* Ask the audio side for this pad's tempo (sel_tempo_tick serves it; take_tempo applies it) */
static void ask_tempo(struct str_bank *bk, uint8_t *view)
{
    struct str_bank *b = bk;
    struct str_clipinfo *ci = info_for(bk, view);
    if (!b || !ci)
        return;
    ci->fail = 0;
    b->tj.misses = 0;                                   /* the wait for the pad's engine starts again */
    b->tj.req_pad = view_q(view);
    b->tj.req++;
}

/* Beats as set (0 = Auto), the knob's copy while it turns, else the screen's store copy */
static int stored_beats(struct str_bank *bk, uint8_t *view)
{
    struct str_clipinfo *ci = info_for(bk, view);
    return ci && ci->have ? ci->beats : fw_setting(view + VIEW_STORE, P_SEL_BEATS);
}

/* chop.c: a detection for pad q (Clip or Slicer), and its answer once it is there: 1 = bpm / phase (frames) / the file's
   rate set, -1 = it failed, 0 = not yet (or another pad's request replaced it). Taking it ends the job. */
void sel_ask_pad_b2(struct str_bank *bk, int q)
{
    struct str_bank *b = bk;
    if (!b)
        return;
    b->tj.misses = 0;
    b->tj.req_pad = q;
    b->tj.req++;
}

int sel_take_pad_b2(struct str_bank *bk, int q, float *bpm, float *phase, unsigned *frate)
{
    struct str_bank *b = bk;
    if (!b)
        return 0;
    struct tempo_job *j = &b->tj;
    if (j->served != j->req || j->pad != q || (j->state != TEMPO_DONE && j->state != TEMPO_FAILED))
        return 0;
    int ok = j->state == TEMPO_DONE && j->bpm > 0.0f;
    j->state = TEMPO_IDLE;
    *bpm = j->bpm;
    *phase = j->phase;
    *frate = j->frate;
    return ok ? 1 : -1;
}

/* sel_knob_text's BPM word for the pad on this view (the BPM knob is only ever bound on the Waveform screen) */
static int sel_status(struct str_bank *bk, const uint8_t *knob)
{
    uint8_t *view = (uint8_t *)knob - VIEW_KNOB_BR;
    struct str_bank *b = bk;
    struct str_clipinfo *ci = info_for(bk, view);
    if (!b || !ci || stored_beats(bk, view))
        return 0;                                       /* Beats set: a real tempo */
    const struct tempo_job *j = &b->tj;
    int q = view_q(view);
    if ((j->req != j->served && j->req_pad == q) || (j->req == j->served && j->pad == q && j->state > TEMPO_IDLE))
        return 1;                                       /* asked, running, or done and not yet taken */
    return ci->fail ? 10 + ci->fail : 2;
}

static int clip_mode(uint8_t *view)
{
    return fw_setting(view + VIEW_STORE, P_MODE) == 1;
}

static float view_zoom(uint8_t *view)
{
    float p = *(float *)(view + VIEW_WAVE + WAVE_PENDING);
    return p != 0.0f ? p : *(float *)(view + VIEW_WAVE + WAVE_ZOOM);
}

/* The view's selection as stored (s, e with e = the file end when unset), its Beats (explicit or guessed), its BPM x 10 */
static int end_set(struct str_bank *bk, uint8_t *view)              /* has End been set (else the section runs to the file's end)? */
{
    struct str_clipinfo *ci = info_for(bk, view);
    int b = ci && ci->have ? ci->e : fw_setting(view + VIEW_STORE, P_SEL_END);
    return b > 0 && b < *(int32_t *)(view + VIEW_LENGTH);
}

static void view_sel(struct str_bank *bk, uint8_t *view, int *s, int *e, int *beats, int *bpm10)
{
    int len = *(int32_t *)(view + VIEW_LENGTH);
    int a = fw_setting(view + VIEW_STORE, P_SEL_START), b = fw_setting(view + VIEW_STORE, P_SEL_END);
    struct str_clipinfo *ci = info_for(bk, view);
    if (ci && ci->have) { a = ci->s; b = ci->e; }             /* newer than the store copy while a knob turns */
    *s = a < 0 ? 0 : a > len ? len : a;
    *e = b <= 0 || b > len ? len : b;
    int n = *e - *s, bt = ci && ci->have ? ci->beats : fw_setting(view + VIEW_STORE, P_SEL_BEATS);
    unsigned frate = ci && ci->frate ? ci->frate : 48000u;
    if (bt <= 0)
        bt = auto_beats(n, frate, b_tempo(bk));
    *beats = bt;
    *bpm10 = n > 0 && bt > 0 ? (int)((float)bt * 600.0f * (float)frate / (float)n + 0.5f) : 0;
}

static void show_pos(uint8_t *view, uint8_t *knob, int lo, int hi, int v)
{
    int step = (int)view_zoom(view);
    *(int *)(knob + KNOB_STEP) = step > 0 ? step : 1;
    fw_knob_range(knob, lo, hi);
    fw_knob_value(knob, v);
}

static void refresh(struct str_bank *bk, uint8_t *view)
{
    int s, e, beats, bpm10, len = *(int32_t *)(view + VIEW_LENGTH);
    view_sel(bk, view, &s, &e, &beats, &bpm10);
    uint8_t *k;
    if (*(int *)((k = view + VIEW_KNOB_TL) + KNOB_PARAM) == P_SEL_START)
        /* End set: Start slides the section along (the tempo stays). End not set: Start moves on its own (a new clip:
           glass test 10-25, Start would not move until End had) */
        show_pos(view, k, 0, end_set(bk, view) ? (len - (e - s) > 0 ? len - (e - s) : 0) : (len > SEL_MIN ? len - SEL_MIN : 0), s);
    if (*(int *)((k = view + VIEW_KNOB_TR) + KNOB_PARAM) == P_SEL_END)
        show_pos(view, k, s + SEL_MIN < len ? s + SEL_MIN : len, len, e);
    if (*(int *)((k = view + VIEW_KNOB_BL) + KNOB_PARAM) == K_BEATS) {
        /* the knob is the stored Beats + 1: 0 = Detect (turned to, it runs the detector), 1 = Auto. Stock's knob would
           not go below 0 on glass (3.4.j's -1 = Detect was unreachable, glass test 10-25), so no negative values. */
        fw_knob_range(k, 0, BEATS_MAX + 1);
        fw_knob_value(k, stored_beats(bk, view) + 1);
    }
    if (*(int *)((k = view + VIEW_KNOB_BR) + KNOB_PARAM) == K_BPM) {
        fw_knob_range(k, 0, 99999);                     /* tenths: sel_knob_text shows "123.6" */
        fw_knob_value(k, bpm10);
    }
}

static void bind(uint8_t *knob, const char *label, int param, int type)
{
    fw_knob_reset(knob);
    fw_knob_label(knob, label);
    *(int *)(knob + KNOB_PARAM) = param;
    fw_knob_type(knob, type);
}

/* The four "unbind" calls of the Clip-mode setup (BL FUN_080a7ee0(0, 0, knob) @0x080a5806 / 12 / 1e / 2a) */
void sel_bind_start_b2(struct str_bank *bk, uint8_t *knob)
{
    uint8_t *view = knob - VIEW_KNOB_TL;
    struct str_clipinfo *ci = info_for(bk, view);
    if (ci)
        ci->have = 0;                                   /* a pad (re)opened: read the store again */
    bind(knob, "Start:", P_SEL_START, KNOB_TYPE_POS);
    /* no detection on open (decided 10-25: stock's own behaviour with the new stretch models is the default; the
       detector runs only when Beats is turned down to "Detect") */
    refresh(bk, view);
}

void sel_bind_end_b2(struct str_bank *bk, uint8_t *knob)
{
    bind(knob, "End:", P_SEL_END, KNOB_TYPE_POS);
    refresh(bk, knob - VIEW_KNOB_TR);
}

void sel_bind_beats_b2(struct str_bank *bk, uint8_t *knob)
{
    bind(knob, "Beats:", K_BEATS, KNOB_TYPE_INT);
    refresh(bk, knob - VIEW_KNOB_BL);
}

void sel_bind_bpm_b2(struct str_bank *bk, uint8_t *knob)
{
    bind(knob, "BPM:", K_BPM, KNOB_TYPE_INT);
    refresh(bk, knob - VIEW_KNOB_BR);
}

/* A zoom change (BL FUN_080a52c4 @0x080a53b0): stock re-ranges its own knobs; ours step one pixel per detent too */
void sel_zoom_b2(struct str_bank *bk, uint8_t *view, int z)
{
    fw_zoom_refresh(view, z);
    if (clip_mode(view))
        refresh(bk, view);
}

/* Clip mode's waveform update (BL FUN_080c6e8c @0x080a5b0e): stock's slice markers, then the selection's Start / End */
static void post_new(uint8_t *view, int param, int value)
{
    struct msg m = {MSG_PARAM, 0, MSG_TAG, *(uint16_t *)(view + VIEW_PAD), 0, param, value, 0};
    fw_post(view, &m);
}

/* A finished detection for the pad on screen: beat one becomes Start, the whole beats after it the section. */
static void take_tempo(struct str_bank *bk, uint8_t *view)
{
    struct str_bank *b = bk;
    struct str_clipinfo *ci = info_for(bk, view);
    if (!b || !ci)
        return;
    struct tempo_job *j = &b->tj;
    int q = view_q(view);
    if (j->served != j->req || j->pad != q || (j->state != TEMPO_DONE && j->state != TEMPO_FAILED))
        return;
    int ok = j->state == TEMPO_DONE;
    j->state = TEMPO_IDLE;                              /* taken */
    int s, e, beats, bpm10;
    view_sel(bk, view, &s, &e, &beats, &bpm10);
    int len = *(int32_t *)(view + VIEW_LENGTH);
    if (s != 0 || e != len || stored_beats(bk, view))
        return;                                         /* a knob moved while it ran: the user's settings stay (3.4.g overwrote them) */
    s = (int)j->phase;
    float fpb = ok && j->bpm > 0.0f ? (float)j->frate * 60.0f / j->bpm : 0.0f;
    int n = fpb >= 1.0f && s >= 0 && s < len ? (int)((float)(len - s) / fpb) : 0;
    if (n < 1) {
        /* 1: the pad's engine never showed up, 2: the file could not be read, 3: no tempo in it */
        ci->fail = !j->obj ? 1 : j->misses > 2000 ? 2 : 3;
        refresh(bk, view);
        return;
    }
    if (n > SEL_BEATS_LONG && (float)len >= SEL_LONG_SECS * (float)j->frate)
        n = SEL_BEATS_LONG;                             /* a long file: a 4-bar section (a loop keeps the whole loop) */
    if (n > BEATS_MAX)
        n = BEATS_MAX;
    e = s + (int)((float)n * fpb + 0.5f);
    if (e > len)
        e = len;
    post_new(view, P_SEL_START, s);
    post_new(view, P_SEL_END, e);
    post_new(view, P_SEL_BEATS, n);
    ci->s = s;
    ci->e = e == len ? 0 : e;
    ci->beats = n;
    ci->have = 1;
    refresh(bk, view);
    view[VIEW_WAVE + WAVE_DIRTY] = 1;
}

/*
 * Waveform view vtable slot 0 (word @0x080f0004): the per-frame tick (every GUI frame, ~60 Hz). The screen's update
 * (and sel_wave with it) runs only on events (a 0x66 for its pad, 0xd4), so 3.4.g / 3.4.h left a finished detection
 * waiting for one: "Detect.." until PLAY was pressed (glass test 10-25). Collect it here; then stock's tick, which picks up
 * the knobs' redraw.
 */
#define fw_wave_tick ((void (*)(uint8_t *, uint8_t *))FN(0x080a6f20))
#define fw_wave_draw ((void (*)(uint8_t *, void *))FN(0x080a6fdc))
#define fw_canvas_text ((void (*)(const char *, const int32_t *, int, void *))FN(0x0808f23cu))    /* as in rack.c */
#define VIEW_POPUP    0x23fcu
#define VIEW_PICKER   0x3b20u

struct lxr_wave_cache {
    uint32_t magic;
    uint8_t  q;
    uint8_t  _pad[3];
    int32_t  v[4];
};

static void lxr_refresh_knobs(uint8_t *mem, struct lxr_state *lst, uint8_t *view, int force)
{
    unsigned q = (unsigned)view_q(view) & 15u;
    int bound = *(int *)(view + VIEW_KNOB_TL + KNOB_PARAM) == (int)P_LXR_VOICE;
    int v0 = lxr_get_param_b2(mem, lst, q, P_LXR_VOICE);
    int v1 = lxr_get_param_b2(mem, lst, q, P_LXR_WAVE);
    int v2 = lxr_get_param_b2(mem, lst, q, P_LXR_FM_AMT);
    int v3 = lxr_get_param_b2(mem, lst, q, P_LXR_CLICK);
    struct lxr_wave_cache *wc = mem ? (struct lxr_wave_cache *)(mem + DYN_LXR_LOAD_UI_OFFSET + 0xc0u) : 0;
    int pad_changed = wc && (wc->magic != LXR_MAGIC || wc->q != (uint8_t)q);
    int val_changed = pad_changed || (wc && (wc->v[0] != v0 || wc->v[1] != v1 || wc->v[2] != v2 || wc->v[3] != v3));
    if (!bound) {
        bind(view + VIEW_KNOB_TL, "Model:", (int)P_LXR_VOICE, KNOB_TYPE_INT);
        bind(view + VIEW_KNOB_TR, "Wave:",  (int)P_LXR_WAVE,  KNOB_TYPE_INT);
        bind(view + VIEW_KNOB_BL, "FM:",    (int)P_LXR_FM_AMT, 8);
        bind(view + VIEW_KNOB_BR, "Click:", (int)P_LXR_CLICK,  8);
        fw_knob_range(view + VIEW_KNOB_TL, 1, (int)LOTAR_MODEL);
        fw_knob_range(view + VIEW_KNOB_TR, 0, 5);
        fw_knob_range(view + VIEW_KNOB_BL, 0, 1000);
        fw_knob_range(view + VIEW_KNOB_BR, 0, 1000);
        force = 1;
    }
    if (force || val_changed) {
        fw_knob_value(view + VIEW_KNOB_TL, v0);
        fw_knob_value(view + VIEW_KNOB_TR, v1);
        fw_knob_value(view + VIEW_KNOB_BL, v2);
        fw_knob_value(view + VIEW_KNOB_BR, v3);
        if (wc) {
            wc->magic = LXR_MAGIC;
            wc->q = (uint8_t)q;
            wc->v[0] = v0;
            wc->v[1] = v1;
            wc->v[2] = v2;
            wc->v[3] = v3;
        }
        if (pad_changed)
            view[VIEW_WAVE + WAVE_DIRTY] = 1;
    }
}

void sel_view_tick_b2(struct str_bank *bk, uint8_t *mem, struct lxr_state *lst, uint8_t *view, uint8_t *flags)
{
    unsigned q = (unsigned)view_q(view) & 15u;
    if (mem && sk_is(mem, q))
        ;                                               /* the Synth Kit: eight slots, no knobs (rack_wave_tick) */
    else if (mem && DYN_LXR_VOICE(mem)[q] != 0u)
        lxr_refresh_knobs(mem, lst, view, 0);
    else if (clip_mode(view))
        take_tempo(bk, view);
    rack_wave_tick(mem, view);
    fw_wave_tick(view, flags);
}

/* Draw LXR oscillator waveform (Sine, Tri, Saw, Rect, Noise + FM) on the 8-bit canvas. */
void sel_view_draw_b2(uint8_t *mem, struct lxr_state *lst, uint8_t *view, void *ctx)
{
    unsigned q = (unsigned)view_q(view) & 15u;
    int is_lxr = (mem && DYN_LXR_VOICE(mem)[q] != 0u && !sk_is(mem, q));
    if (is_lxr) {
        static const uint16_t koffs[4] = {VIEW_KNOB_TL, VIEW_KNOB_TR, VIEW_KNOB_BL, VIEW_KNOB_BR};
        for (int i = 0; i < 4; i++) {
            uint8_t *k = view + koffs[i];
            k[0xf4 + 0x53] = 24;   /* combined knob text colour: purple (#ba00ff in Blue LCD) */
            k[0xf4 + 0x54] = 8;    /* combined knob text size: smaller 6x8 font (stock is 16) */
        }
    }
    fw_wave_draw(view, ctx);
    if (is_lxr && (DYN_LXR_VOICE(mem)[q] == GOAT_MODEL || DYN_LXR_VOICE(mem)[q] == LOTAR_MODEL) && ctx && view[VIEW_POPUP + 0x30u] && view[VIEW_PICKER + 0x30u]) {
        uint8_t *c = *(uint8_t **)((uint8_t *)ctx + 4);                        /* not over the Mode list or the pad picker */
        if (c && ((uint8_t *)ctx)[1] && *(uint8_t **)c) {
            if (DYN_LXR_VOICE(mem)[q] == GOAT_MODEL) {
                static const struct { const char *t; float hz; } f[3] = {{"100", 100}, {"1k", 1000}, {"10k", 10000}};
                goat_draw(in_drum(mem, q), *(uint8_t **)c, *(uint16_t *)(c + 4), *(uint16_t *)(c + 6));
                for (unsigned i = 0; i < 3u; i++) {
                    int32_t rc[4] = { goat_x(f[i].hz) - 9, 4, 40, 16 };         /* from the bottom up */
                    fw_canvas_text(f[i].t, rc, 15, c);
                }
            } else {
                static const struct { const char *t; float hz; } f[3] = {{"100", 100}, {"1k", 1000}, {"5k", 5000}};
                const struct lotar_patch *lp = lotar_patch_of(mem, q);
                lotar_draw(lp, *(uint8_t **)c, *(uint16_t *)(c + 4), *(uint16_t *)(c + 6));
                for (unsigned i = 0; i < 3u; i++) {
                    int32_t rc[4] = { lotar_x(f[i].hz) - 9, 12, 40, 16 };
                    fw_canvas_text(f[i].t, rc, 15, c);
                }
                const struct in_state *in = in_get(mem);
                unsigned B = lotar_of(mem) ? 1u : 0u;
                unsigned A = (lst && ((const struct lxr_head *)lst)->magic == LXR_MAGIC && ((((const struct lxr_head *)lst)->active_mask >> q) & 1u)) ? 1u : 0u;
                unsigned N = in->lotar_hits, P = in->lotar_peak;
                unsigned U = ((const volatile struct dyn_state *)(mem + DYN_STATE_OFFSET))->unmet & 0xffu;
                uint32_t plo = *(const volatile uint32_t *)0x2400008cu, phi = *(const volatile uint32_t *)0x24000088u;
                unsigned Fk = phi > plo ? (unsigned)((phi - plo) >> 10) : 0u;
                char pb[44];
                unsigned pn = 0;
                static const char hx[] = "0123456789abcdef";
                pb[pn++] = 'B'; pb[pn++] = ':'; pb[pn++] = (char)('0' + B);
                pb[pn++] = ' '; pb[pn++] = 'A'; pb[pn++] = ':'; pb[pn++] = (char)('0' + A);
                pb[pn++] = ' '; pb[pn++] = 'N'; pb[pn++] = ':';
                { char d[6]; unsigned k = 0, x = N; do { d[k++] = (char)('0' + x % 10u); x /= 10u; } while (x && k < 5u); while (k) pb[pn++] = d[--k]; }
                pb[pn++] = ' '; pb[pn++] = 'P'; pb[pn++] = ':';
                { char d[6]; unsigned k = 0, x = P; do { d[k++] = (char)('0' + x % 10u); x /= 10u; } while (x && k < 5u); while (k) pb[pn++] = d[--k]; }
                pb[pn++] = ' '; pb[pn++] = 'U'; pb[pn++] = ':';
                pb[pn++] = hx[(U >> 4) & 15u]; pb[pn++] = hx[U & 15u];
                pb[pn++] = ' '; pb[pn++] = 'F'; pb[pn++] = ':';
                { char d[7]; unsigned k = 0, x = Fk; do { d[k++] = (char)('0' + x % 10u); x /= 10u; } while (x && k < 6u); while (k) pb[pn++] = d[--k]; }
                pb[pn++] = 'k';
                pb[pn] = 0;
                int32_t km[4] = { 8, 0, 304, 14 };
                fw_canvas_text(pb, km, 11, c);
            }
        }
    }
    rack_wave_draw(mem, view, ctx);
    if (!ctx || !is_lxr || DYN_LXR_VOICE(mem)[q] == GOAT_MODEL || DYN_LXR_VOICE(mem)[q] == LOTAR_MODEL)
        return;
    uint8_t *cv = *(uint8_t **)((uint8_t *)ctx + 4);
    if (!cv)
        return;
    uint8_t *buf = *(uint8_t **)cv;
    uint16_t cw = *(uint16_t *)(cv + 4), ch = *(uint16_t *)(cv + 6);
    if (!buf || cw < 320 || ch < 240)
        return;
    int wav = lxr_get_param_b2(mem, lst, q, P_LXR_WAVE);
    int fm  = lxr_get_param_b2(mem, lst, q, P_LXR_FM_AMT);
    int pwm = lxr_get_param_b2(mem, lst, q, P_LXR_PWM);
    int pw_thr = 24 + (pwm * 208) / 1000;
    /* Framebuffer row 0 = top of screen. Top knobs sit at y=96..112, bottom knobs at y=220..236:
       draw cleanly in the open band y=126..208 (mid=167, amp=38). */
    int mid = 167, amp = 38;
    int mid_row = mid * cw;
    for (int x = 8; x < 312; x++)
        buf[mid_row + x] = 7;
    int prev_y = mid;
    uint32_t rng = 0x12345678u;
    for (int i = 0; i < 304; i++) {
        int x = 8 + i;
        int ph = (i * 3 * 256) / 304;
        if (fm > 0) {
            int mph = (i * 15 * 256) / 304;
            int mp = mph & 255;
            int mq = mp < 128 ? mp : 255 - mp;
            int mu = mq - 64;
            int ms = 256 - (mu * mu) / 16;
            if (mp >= 128) ms = -ms;
            ph += (ms * fm) / 4000;
        }
        int p = ph & 255;
        int s = 0;
        if (wav == 0) {
            int wq = p < 128 ? p : 255 - p;
            int u = wq - 64;
            int v = 256 - (u * u) / 16;
            s = p < 128 ? v : -v;
        } else if (wav == 1) {
            s = p < 128 ? (p * 4 - 256) : (768 - p * 4);
        } else if (wav == 2) {
            s = 256 - p * 2;
        } else if (wav == 3) {
            s = p < 128 ? 220 : -220;
        } else if (wav == 5) {
            s = p < pw_thr ? 220 : -220;
        } else {
            rng = rng * 1664525u + 1013904223u;
            s = ((int)((rng >> 23) & 511u)) - 256;
        }
        int y = mid - (s * amp) / 256;
        if (y < 126) y = 126;
        if (y > 208) y = 208;
        if (i == 0) prev_y = y;
        int y0 = prev_y < y ? prev_y : y;
        int y1 = prev_y > y ? prev_y : y;
        for (int yy = y0; yy <= y1; yy++)
            buf[yy * cw + x] = 11;
        prev_y = y;
    }
}

void sel_wave_b2(struct str_bank *bk, uint8_t *wave, uint8_t *list)
{
    fw_wave_slices(wave, list);
    uint8_t *view = wave - VIEW_WAVE;
    take_tempo(bk, view);
    int s, e, beats, bpm10, len = *(int32_t *)(view + VIEW_LENGTH);
    view_sel(bk, view, &s, &e, &beats, &bpm10);
    if (s == 0 && e == len)
        return;                                         /* stock already cleared the Start / End flag */
    if (*(int32_t *)(wave + WAVE_START) != s || *(int32_t *)(wave + WAVE_LENGTH) != e - s || !wave[WAVE_SHOW_SE])
        wave[WAVE_DIRTY] = 1;
    *(int32_t *)(wave + WAVE_START) = s;
    *(int32_t *)(wave + WAVE_LENGTH) = e - s;
    wave[WAVE_SHOW_SE] = 1;
}

static void post_param(uint8_t *view, const struct msg *like, int param, int value)
{
    struct msg m = *like;
    m.a = param;
    m.b = value;
    fw_post(view, &m);
}

/*
 * slice.c's forward hook asks this first (the knob-change post @0x080a6c6c): 1 = handled. Start / End go to the
 * store as any knob does (Beats untouched); Beats and BPM are private knobs that write Beats.
 */
int sel_forward_b2(struct str_bank *bk, uint8_t *mem, struct lxr_state *lst, uint8_t *view, struct msg *m)
{
    if (m->id == MSG_PARAM && (m->a == (int)P_LXR_VOICE || m->a == (int)P_LXR_WAVE || m->a == (int)P_LXR_FM_AMT || m->a == (int)P_LXR_CLICK)) {
        unsigned q = (unsigned)view_q(view) & 15u;
        lxr_set_param_b2(mem, lst, q, (unsigned)m->a, m->b);
        lxr_refresh_knobs(mem, lst, view, 1);
        view[VIEW_WAVE + WAVE_DIRTY] = 1;
        return 1;
    }
    if (m->id != MSG_PARAM || (m->a != P_SEL_START && m->a != P_SEL_END && m->a != K_BEATS && m->a != K_BPM))
        return 0;
    if (!bk && mem)
        DYN_WANT(mem, DYN_STRETCH);
    int s, e, beats, bpm10, redetect = 0;
    view_sel(bk, view, &s, &e, &beats, &bpm10);
    struct str_clipinfo *ci = info_for(bk, view);
    if (m->a == P_SEL_START || m->a == P_SEL_END) {
        fw_post(view, m);
        if (m->a == P_SEL_START) {
            /* Start is where the clip begins and a beat: the section slides with it, so the tempo stays */
            int len = *(int32_t *)(view + VIEW_LENGTH);
            if (end_set(bk, view)) {
                int ne = e + (m->b - s);
                if (ne > len) ne = len;
                if (ne != e)
                    post_param(view, m, P_SEL_END, ne);
                e = ne;
            }
            s = m->b;
        } else {
            e = m->b;
        }
        if (!stored_beats(bk, view))
            beats = 0;                                  /* Auto stays Auto: the guess follows the new length */
    } else if (m->a == K_BEATS) {
        int len = *(int32_t *)(view + VIEW_LENGTH), v = m->b - 1;   /* the knob is Beats + 1 (refresh) */
        if (v == 0) {
            beats = 0;                                  /* Auto: stock's guess on the section (Start / End stay) */
        } else if (v < 0) {
            /* turned down past Auto to Detect: forget the section and run the detector (asked for 10-25: opt in) */
            if (s != 0)
                post_param(view, m, P_SEL_START, 0);
            if (e != len)
                post_param(view, m, P_SEL_END, 0);
            s = 0;
            e = len;
            beats = 0;
            redetect = 1;
        } else {
            /* the first turn up from Auto keeps the guess shown, then a beat a detent */
            beats = !stored_beats(bk, view) ? (beats > 0 ? beats : 1) : v > BEATS_MAX ? BEATS_MAX : v;
        }
        post_param(view, m, P_SEL_BEATS, beats);
    } else {
        if (m->b > bpm10 && beats * 2 <= BEATS_MAX) beats *= 2;   /* one detent either way: x2 / /2 */
        else if (m->b < bpm10 && beats > 1) beats /= 2;
        post_param(view, m, P_SEL_BEATS, beats);
    }
    if (ci) {
        ci->s = s;
        ci->e = e == *(int32_t *)(view + VIEW_LENGTH) ? 0 : e;
        ci->beats = beats;
        ci->have = 1;
        ci->fail = 0;                                   /* a hand on it: no "Fail" left over */
    }
    if (redetect)
        ask_tempo(bk, view);
    refresh(bk, view);
    view[VIEW_WAVE + WAVE_DIRTY] = 1;
    return 1;
}

