/*
 * Clip pads: tempo from a selection (an Octatrack idea, NOTES TIME STRETCH). Original 1010music Blackbox, firmware 3.1.9.
 *
 * Waveform screen, Clip mode (stock leaves all four knobs unbound there):
 *   top-left     Start:  the selection's first frame            (param 0x15c, saved with the pad)
 *   top-right    End:    the frame after its last one           (param 0x15d; 0 = the end of the file)
 *   bottom-left  Beats:  how many beats the selection holds     (param 0x15e; 0 = Auto: stock's guess, on the selection)
 *   bottom-right BPM:    the selection's own tempo; one detent up = x2 beats, down = /2 (the usual wrong guess)
 * Moving Start or End keeps Beats (an Auto Beats keeps guessing; a set one stays, and BPM follows the new length, as the
 * Octatrack's tempo does when you trim: asked for 10-24). The waveform shows the selection with stock's Start / End markers.
 *
 * The selection MEASURES, it does not trim (decided 10-25: "if I set the start and stop and then truncate it that's
 * not much different than stock"): Start is a beat and where playback begins, Start..End holds Beats beats, and that
 * tempo lays a beat grid from Start over the rest of the file. The clip plays every whole beat from Start to the file's
 * end, synced, sliced and looped exactly as stock would play a file that long (research/stretch/SELECTION_RE.md). No
 * selection (Start 0, End 0 / file end) = stock, to the bit.
 *   - stock's own setup (FUN_08064a94, entered through a trampoline: one patch covers all nine callers) is fed the
 *     played length (whole beats from Start) through its two file-length calls and that beat count in place of Beat
 *     Count, so every derived field (slice size, slot, loop grid, clip BPM, the app's clip length) is stock's arithmetic;
 *   - pad+0x238 / 0x23c (written by stock setup as 0 / file length and read by nothing) carry the selection's start /
 *     end from setup to the spawn: each slice's position gets + start, the last slice ends at the selection's end;
 *   - the Quant / Sync regrid (FUN_08064e7c) sees positions relative to the selection;
 *   - clip_read (filter.c) silences source past the selection's end, as stock does past the file's.
 * Not applied: Sync = Slice (markers), Slicer pads. CPU: setup and spawn only (per note / loop / slice), nothing per frame.
 */
#include <stdint.h>
#include "stretch.h"
#include "dyn.h"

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

struct str_bank *stretch_bank(void);                   /* stretch.c: the SDRAM area (clip info lives there) */

static const void *pad_store(const uint8_t *pad)
{
    uint32_t id = *(const uint32_t *)(pad + PAD_ID);
    unsigned row = (id >> 8) & 0xff, col = id & 0xff;
    return row < 4 && col < 5 ? (const void *)(APP_PADS + row * 0xf0u + col * 0x30u) : 0;
}

static unsigned pad_index(const uint8_t *pad)
{
    uint32_t id = *(const uint32_t *)(pad + PAD_ID);
    return ((id >> 8) & 3) * 4 + (id & 3);
}

static int marker_mode(const uint8_t *pad)
{
    return pad[PAD_SYNC_ON] && *(const int32_t *)(pad + PAD_STEP) == 0xf0000 && *(const int32_t *)(pad + PAD_MARKERS);
}

/* The selection [*s, *e) in a file of len frames from the stored values; 0 = none (or not one we apply). */
static int selection(int start, int end, int len, int *s, int *e)
{
    *s = 0;
    *e = len;
    if (len <= 0)
        return 0;
    int a = start < 0 ? 0 : start, b = end <= 0 || end > len ? len : end;
    if ((a == 0 && b == len) || b - a < SEL_MIN)
        return 0;
    *s = a;
    *e = b;
    return 1;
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

/* ---- engine ---- */

void sel_setup_stock(uint8_t *pad, void *clk);         /* clipsel_thunk.S: stock setup past its first instruction */

/*
 * Stock setup, entered through the trampoline at its first instruction. Before it runs: the selection into
 * 0x238 / 0x23c (sel_len reads them during setup) and our Beats into Beat Count; after: Beat Count back, and the
 * selection back into 0x238 / 0x23c (stock writes 0 / the selection's length there).
 */
void sel_setup(uint8_t *pad, void *clk)
{
    void *sample = *(void **)(pad + PAD_SOURCE);
    const void *store = pad_store(pad);
    int s = 0, e = 0, len = sample ? fw_src_len(sample) : 0, on = 0, beats = 0;
    struct str_bank *bk = stretch_bank();
    if (bk && sample) {
        bk->clip[pad_index(pad)].frate = fw_src_rate(sample);   /* the screen's guess needs the file's rate */
        bk->clip[pad_index(pad)].eng = pad;                       /* tempo detection reads this pad's sample */
    }
    if (store && sample && !pad[PAD_SLICER] && !marker_mode(pad))
        on = selection(fw_setting(store, P_SEL_START), fw_setting(store, P_SEL_END), len, &s, &e);
    if (!on) {
        *(int32_t *)(pad + PAD_SEL_S) = 0;
        *(int32_t *)(pad + PAD_SEL_E) = len;
        sel_setup_stock(pad, clk);
        return;
    }
    /* the section's beats (set, or stock's guess on the section at the project tempo) -> frames per beat -> every
       whole beat from Start to the file's end */
    beats = fw_setting(store, P_SEL_BEATS);
    if (beats <= 0 || beats > BEATS_MAX)
        beats = auto_beats(e - s, fw_src_rate(sample), *(const float *)((const uint8_t *)clk + CLK_TEMPO));
    float fpb = beats > 0 ? (float)(e - s) / (float)beats : 0.0f;
    int total = fpb >= 1.0f ? (int)((float)(len - s) / fpb) : 0;
    if (total < 1) {
        *(int32_t *)(pad + PAD_SEL_S) = 0;
        *(int32_t *)(pad + PAD_SEL_E) = len;
        sel_setup_stock(pad, clk);
        return;
    }
    if (total > TOTAL_MAX)
        total = TOTAL_MAX;
    int play = s + (int)((float)total * fpb + 0.5f);
    if (play > len)
        play = len;
    *(int32_t *)(pad + PAD_SEL_S) = s;
    *(int32_t *)(pad + PAD_SEL_E) = play;
    uint32_t keep = *(uint32_t *)(pad + PAD_BEATCNT);
    *(uint32_t *)(pad + PAD_BEATCNT) = (uint32_t)total;
    sel_setup_stock(pad, clk);
    *(uint32_t *)(pad + PAD_BEATCNT) = keep;
    *(int32_t *)(pad + PAD_SEL_S) = s;
    *(int32_t *)(pad + PAD_SEL_E) = play;
}

/* The two file-length calls inside setup (BL @0x08064b2c, 0x08064c5a; clipsel_thunk.S passes the pad from r4). */
int sel_len(void *sample, uint8_t *pad)
{
    int len = fw_src_len(sample), s = *(int32_t *)(pad + PAD_SEL_S), e = *(int32_t *)(pad + PAD_SEL_E);
    return (s != 0 || e != len) && s >= 0 && e <= len && e - s >= SEL_MIN ? e - s : len;
}

/* The pad's selection as setup left it: 0 = none */
static int pad_sel(uint8_t *pad, int *s, int *e)
{
    void *sample = *(void **)(pad + PAD_SOURCE);
    if (!sample || pad[PAD_SLICER] || marker_mode(pad))
        return 0;
    int len = fw_src_len(sample);
    *s = *(int32_t *)(pad + PAD_SEL_S);
    *e = *(int32_t *)(pad + PAD_SEL_E);
    return (*s != 0 || *e != len) && *s >= 0 && *e <= len && *e - *s >= SEL_MIN;
}

/*
 * The three spawns (BL @0x08065a9a voice start, 0x08066cf2 next slice / loop restart, 0x08066b9a slicer re-pick).
 * Stock places slice N at N x (selection length / slices) from frame 0: move it by the selection's start. The last
 * slice ends at the selection's end; its hold is recomputed the way stock computes it (@0x08065822..0x080658d8).
 */
int sel_spawn(uint8_t *pad, uint8_t *layer, int delay, int index, void *clk, int note, int flag)
{
    int r = fw_spawn(pad, layer, delay, index, clk, note, flag), s, e;
    if (r < 0 || r > 3 || !pad_sel(pad, &s, &e))
        return r;
    uint8_t *seg = pad + PAD_SEG + r * 0x70;
    int64_t pos = *(int64_t *)(seg + SEG_POS) + s;
    *(int64_t *)(seg + SEG_POS) = pos;
    if (*(int64_t *)(seg + SEG_END) != 0) {
        int64_t end = e - 1;
        *(int64_t *)(seg + SEG_END) = end;
        float live = *(float *)(seg + SEG_RATE) *
                     fw_exp2((float)*(int32_t *)(pad + PAD_PITCH) / 1000.0f / 12.0f + fw_modpitch(layer + LAYER_MOD));
        if (live != 0.0f) {
            int fin = *(int32_t *)(seg + SEG_FADEIN), fout = *(int32_t *)(seg + SEG_FADEOUT);
            int h = (int)(0.5f + (float)(int32_t)(end - pos) * (1.0f / live)) - (fin ? fin : 0x100) - fout;
            if (h < 0)
                h = 0;
            *(int32_t *)(seg + SEG_HOLD) = fin ? h : h + 0x100;     /* a folded fade-in (voice start) is in the hold */
        }
    }
    fw_hint(*(void **)(pad + PAD_SOURCE), pos > 8 ? (int)pos - 8 : 0);
    return r;
}

/* The Quant / Sync handler's tail (b.w @0x080679da): stock's regrid works from frame 0, so hand it relative positions. */
void sel_regrid(uint8_t *pad, int a1, int a2, int a3)
{
    int s, e, on = pad_sel(pad, &s, &e) && *(int32_t *)(pad + 0x228) != 0xf0000;
    if (on)
        for (int i = 0; i < 4; i++)
            if (pad[PAD_SEG + i * 0x70])
                *(int64_t *)(pad + PAD_SEG + i * 0x70 + SEG_POS) -= s;
    fw_regrid(pad, a1, a2, a3);
    if (on)
        for (int i = 0; i < 4; i++)
            if (pad[PAD_SEG + i * 0x70])
                *(int64_t *)(pad + PAD_SEG + i * 0x70 + SEG_POS) += s;
}

/* clip_read (filter.c): where the source ends for this pad (the selection's end, or the file's) */
int sel_end(const uint8_t *pad)
{
    int s, e;
    return pad_sel((uint8_t *)pad, &s, &e) ? e : 0x7fffffff;
}


/* ---- audition while stopped (SELECTION_WORKFLOW_RE.md 2) ---- */

typedef int (*block_fn)(uint8_t *pad, void **ctx, int a2, int a3);
typedef int (*param_fn)(uint8_t *pad, int a1, int a2, int a3);
#define fw_block    ((block_fn)FN(0x08067fa4))
#define fw_param    ((param_fn)FN(0x08067648))
#define PAD_QUANT   0x218         /* s64: Quant Size in ticks, 0 = None */
#define CLK_PLAYING 0x38

/*
 * The Clip pad's block (BL FUN_08067fa4 @0x08068c6a). With the transport stopped a synced clip only arms (the white
 * bar) until PLAY. Asked for (10-24): hear it while stopped. So while stopped, and not on a Slicer, this one block sees
 * Quant None and Sync off, which stock plays at once, at its own speed, looped; the real values are put back after.
 * On PLAY it carries on and falls into sync at its next slice / loop. A Quant / Sync change made during such a block
 * goes through sel_param, which lets the handler see and write the real values.
 */
int sel_block(uint8_t *pad, void **ctx, int a2, int a3)
{
    const uint8_t *clk = ctx ? (const uint8_t *)*ctx : 0;
    struct str_bank *b = stretch_bank();
    if (b && clk)
        b->tempo = *(const float *)(clk + CLK_TEMPO);   /* for the Waveform screen's Beats / BPM readout */
    if (!b || !clk || clk[CLK_PLAYING] || pad[PAD_SLICER])
        return fw_block(pad, ctx, a2, a3);
    struct str_audition *a = &b->aud;
    a->pad = pad;
    a->quant = *(int64_t *)(pad + PAD_QUANT);
    a->sync = pad[PAD_SYNC_ON];
    a->on = 1;
    *(int64_t *)(pad + PAD_QUANT) = 0;
    pad[PAD_SYNC_ON] = 0;
    int r = fw_block(pad, ctx, a2, a3);
    *(int64_t *)(pad + PAD_QUANT) = a->quant;
    pad[PAD_SYNC_ON] = a->sync;
    a->on = 0;
    return r;
}

/* The Clip pad's param handler (BL FUN_08067648 @0x080685d2), inside that block */
int sel_param(uint8_t *pad, int a1, int a2, int a3)
{
    struct str_bank *b = stretch_bank();
    if (!b || !b->aud.on || b->aud.pad != pad)
        return fw_param(pad, a1, a2, a3);
    struct str_audition *a = &b->aud;
    *(int64_t *)(pad + PAD_QUANT) = a->quant;
    pad[PAD_SYNC_ON] = a->sync;
    int r = fw_param(pad, a1, a2, a3);
    a->quant = *(int64_t *)(pad + PAD_QUANT);
    a->sync = pad[PAD_SYNC_ON];
    *(int64_t *)(pad + PAD_QUANT) = 0;
    pad[PAD_SYNC_ON] = 0;
    return r;
}

/* ---- the screen side: bank 2 (clipsel2.c, SEQ 0c.5) ---- */

/*
 * Stand-ins for the hooks whose code moved to bank 2 (the knobs, the position knobs' acceleration, the tempo
 * detector's driver). Each runs its bank-2 half only when b2_live() and hands it stretch.c's area; otherwise it does
 * what the stock call it replaced does, so a unit without the second file gets stock's Waveform screen in Clip mode.
 */
int b2_live(void);               /* cpu.c */
struct msg;
void sel_tempo_tick_b2(struct str_bank *b);
int sel_accel_b2(uint8_t *ring);
void sel_knob_text_b2(struct str_bank *bk, void *text, const char *s);
void sel_bind_start_b2(struct str_bank *bk, uint8_t *knob);
void sel_bind_end_b2(struct str_bank *bk, uint8_t *knob);
void sel_bind_beats_b2(struct str_bank *bk, uint8_t *knob);
void sel_bind_bpm_b2(struct str_bank *bk, uint8_t *knob);
void sel_zoom_b2(struct str_bank *bk, uint8_t *view, int z);
uint8_t *master_block(void);
struct lxr_state;
void sel_view_tick_b2(struct str_bank *bk, uint8_t *mem, struct lxr_state *lst, uint8_t *view, uint8_t *flags);
void sel_view_draw_b2(uint8_t *mem, struct lxr_state *lst, uint8_t *view, void *ctx);
void sel_wave_b2(struct str_bank *bk, uint8_t *wave, uint8_t *list);
int sel_forward_b2(struct str_bank *bk, uint8_t *mem, struct lxr_state *lst, uint8_t *view, struct msg *m);

typedef int (*accel_fn)(uint8_t *ring);
typedef void (*text_fn)(void *text, const char *s);
typedef void (*unbind_fn)(int a, int b, uint8_t *knob);
typedef void (*tick_fn)(uint8_t *view, uint8_t *flags);
#define fw_accel    ((accel_fn)FN(0x080b0ce0))
#define fw_text_set ((text_fn)FN(0x080c3b98))
#define fw_unbind   ((unbind_fn)FN(0x080a7ee0))
#define fw_wave_tick ((tick_fn)FN(0x080a6f20))

void sel_tempo_tick(struct str_bank *b)                 /* stretch_tick, audio task */
{
    if (b2_live())
        sel_tempo_tick_b2(b);
}

int sel_accel(uint8_t *ring)
{
    return b2_live() ? sel_accel_b2(ring) : fw_accel(ring);
}

void sel_knob_text(void *text, const char *s)
{
    if (b2_live())
        sel_knob_text_b2(stretch_bank(), text, s);
    else
        fw_text_set(text, s);
}

void sel_bind_start(int a, int b, uint8_t *knob)
{
    if (b2_live())
        sel_bind_start_b2(stretch_bank(), knob);
    else
        fw_unbind(a, b, knob);
}

void sel_bind_end(int a, int b, uint8_t *knob)
{
    if (b2_live())
        sel_bind_end_b2(stretch_bank(), knob);
    else
        fw_unbind(a, b, knob);
}

void sel_bind_beats(int a, int b, uint8_t *knob)
{
    if (b2_live())
        sel_bind_beats_b2(stretch_bank(), knob);
    else
        fw_unbind(a, b, knob);
}

void sel_bind_bpm(int a, int b, uint8_t *knob)
{
    if (b2_live())
        sel_bind_bpm_b2(stretch_bank(), knob);
    else
        fw_unbind(a, b, knob);
}

void sel_zoom(uint8_t *view, int z)
{
    if (b2_live())
        sel_zoom_b2(stretch_bank(), view, z);
    else
        fw_zoom_refresh(view, z);
}

void sel_view_tick(uint8_t *view, uint8_t *flags)
{
    if (b2_live())
        sel_view_tick_b2(stretch_bank(), master_block(), (struct lxr_state *)dyn_block(DYN_LXR), view, flags);
    else
        fw_wave_tick(view, flags);
}

void sel_view_draw(uint8_t *view, void *ctx)
{
    if (b2_live())
        sel_view_draw_b2(master_block(), (struct lxr_state *)dyn_block(DYN_LXR), view, ctx);
    else
        ((void (*)(uint8_t *, void *))FN(0x080a6fdc))(view, ctx);
}

void sel_wave(uint8_t *wave, uint8_t *list)
{
    if (b2_live())
        sel_wave_b2(stretch_bank(), wave, list);
    else
        fw_wave_slices(wave, list);
}

int sel_forward(uint8_t *view, struct msg *m)           /* slice.c: 1 = handled */
{
    return b2_live() ? sel_forward_b2(stretch_bank(), master_block(), (struct lxr_state *)dyn_block(DYN_LXR), view, m) : 0;
}

/*
 * A new sample on a pad clears its selection (asked for 10-25; held until the 3.4.e glass test). Start / End are frames
 * in the OLD file. Stock already resets its own Start / Length in one place, FUN_0809aa94 (cell, by mode): on a sample
 * assigned, a recording done, a fresh WAV header, a mode change, a pad rebuilt. Each of those calls comes here instead
 * (patches/slice.py), so the selection goes exactly when stock's Start / Length go, and never on a project load (the
 * loader calls it only for empty pads, FUN_0809cb4c @0x0809cb78, left alone). The next Waveform visit finds the pad
 * empty and runs the detector.
 */
typedef void (*cell_fn)(void *app, void *ref);
typedef void *(*cell_store_fn)(void *app, void *ref);
typedef void (*set_fn)(void *store, int param, int value);
#define fw_cell_reset ((cell_fn)FN(0x0809aa94))
#define fw_cell_store ((cell_store_fn)FN(0x08098d0c))
#define fw_set        ((set_fn)FN(0x08093ecc))  /* a no-op for an id the store does not have */

static void sel_clear(void *store, int row, int col)
{
    if (store) {
        fw_set(store, P_SEL_START, 0);
        fw_set(store, P_SEL_END, 0);
        fw_set(store, P_SEL_BEATS, 0);
    }
    struct str_bank *b = stretch_bank();
    if (b && row >= 0 && row < 4 && col >= 0 && col < 4) {
        struct str_clipinfo *ci = &b->clip[row * 4 + col];
        ci->have = 0;                                   /* the knobs read the (now empty) store again */
        ci->fail = 0;
    }
}

void chop_invariant(void *store);   /* chopmode.c: the ChopShop flag only lives on a Slicer */

void sel_reset_cell(void *app, void *ref)
{
    fw_cell_reset(app, ref);
    uint16_t id = *(const uint16_t *)((const uint8_t *)ref + 4);       /* row << 4 | col */
    unsigned row = (id >> 4) & 0xfu, col = id & 0xfu;
    uint8_t *mb = master_block();
    if (mb && row < 4u && col < 4u)
        DYN_LXR_VOICE(mb)[row * 4u + col] = 0u;
    void *store = fw_cell_store(app, ref);
    sel_clear(store, (int)row, (int)col);
    chop_invariant(store);
}

/*
 * The two places a pad gets a new sample WITHOUT FUN_0809aa94 (glass test 10-25: a new sample kept the old
 * Start / End / Beats): a sample assigned to a pad that already had one (FUN_080a0ac8 zeroes Start / Length itself,
 * BL @0x080a0b6c: 0x90 = 0), and a recording into a pad already in Clip mode (FUN_0809d418 writes 0x95 at its end,
 * BL @0x0809d686; @0x0809d622 is after a reset anyway). Stock's write, then the selection goes; the pad from the
 * store's address (app pad stores: APP_PADS + row * 0xf0 + col * 0x30).
 */
void sel_assign_clear(void *store, int param, int value)
{
    fw_set(store, param, value);
    uint32_t off = (uint32_t)store - APP_PADS;
    if (off % 0x30u == 0 && off / 0xf0u < 4)
        sel_clear(store, (int)(off / 0xf0u), (int)(off % 0xf0u / 0x30u));
}
