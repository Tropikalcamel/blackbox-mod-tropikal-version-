/*
 * The Mixer's Cue page and the phones as a fourth output (SEQ 0o, batch 4): what bank 1 and bank 2 share.
 *
 * MIX cycles Mixer (screen 0x2e) -> Solo (0x2f + solo flag, JOEBOX) -> Mute (0x2f) -> Outs (0x2f + outs flag) -> Cue
 * (0x2f + cue flag) -> Mixer, the order of the strip under the Mixer (Solo | Mute | Outs | Cue; a press goes to the
 * page, on the lit one back to the Mixer). Outs: each cell's level label shows its pad's Output; a tap steps it, knob 4
 * (stock's level knob) steps the selected pad's. Strip and Outs: written 2026-12-04, not built, not tested.
 * The Cue page is the Mute page drawn grey, the cued pads blue; a tap cues or un-cues a pad. Cued pads show a small
 * blue dot in the top-right corner of their cell on the Mixer, Mute and Solo pages. The header is stock's (it always
 * shows the sequence): the colours tell the Cue page apart.
 *
 * solo.c (bank 1) keeps only the stand-ins the patched call sites reach; mix2.c (bank 2) holds the Mixer's Solo and
 * Cue logic. Bank 2 calls nothing in the cave: the solo state (patch RAM) and the mix state (SDRAM) come in by pointer.
 *
 * Memory: the last part of dyn.h's permanent block, MIX_OFFSET (0x56800 + 0x48f10) .. + MIX_BYTES (0xc00, 3 KB), right
 * after the arp's (Roi, 2026-12-04: kept reserved, not from the sample heap). Up to the rebase on SEQ 0n.3 it sat in the
 * old USB ring (0x56800 + 0x1000), which SEQ 0m.4's smaller block no longer holds. The buses are one engine block
 * (MIX_FRAMES 128, was 512): 2,908 bytes in all (was ~15 KB). Cleared at boot by master_alloc, as every permanent part.
 * Audio (SEQ 0o): while Phones Out is Cue, a cued pad's post-fader mix also goes into mix_state.cue_bus (meter_thunk.S
 * -> meter.c's mix_tap -> mix2_tap); while any pad is cued, the phones' two buffers are replaced by that bus just before stock applies the
 * Headphone volume (FUN_0805fd14 @0x08053afa / 0x08053b0a, patches/solo.py), so the Headphone knob still sets the level.
 * The bus is dry: delay and reverb returns are not in it (Roi). A cued pad needs its own mix buffer for the tap to see
 * it: insert.c's insert_on answers yes for it, as it does for every pad while the Mixer shows (meter.c).
 * What is saved: not the cue mask (RAM only, empty after a boot; Roi, 2026-12-04). Phones Out is a global setting
 * (settings.tml, not the project).
 */
#ifndef MIX_H
#define MIX_H
#include <stdint.h>

#define MIX_OFFSET   (0x56800u + 0x48f10u)       /* dyn.h's permanent block, after SCL 2b's U Scale editor (DYN_END) */
#define MIX_BYTES    0xc00u                     /* sizeof(struct mix_state) 0xb5c, rounded up to 0x100 */
#define MIX_MAGIC    0x4d495831u                 /* "MIX1" */

/* Tools > Main "Phones Out:" (comp.c registers it): what the phones jack plays. Global, settings.tml "hpout".
   0x13f is free in stock (no table entry) and in ours; not 0x13d, the arp's Octave (seqmod.h P_ARP_OCT, SEQ 0n) (test_param_ids.py). */
#define MIX_PARAM_PHONES 0x13fu
#define PHONES_MASTER 0          /* stock: the main mix */
#define PHONES_CUE    1          /* the cued pads; the main mix while none is cued */
#define PHONES_OUT4   2          /* a 4th output: only the Out 4 pads and FX returns; silent with none */
#define MIX_SETTINGS ((const void *)(0x24020088u + 0x8c90u))    /* app: the global settings store (comp.c) */

/* Out 4 (Phones Out = Out 4): which pads play on it. One 16-bit mask, bit = row * 4 + col, in the PROJECT's global
   cell (data + 0x17f8 = app + 0x3038, beside tempo and swing), saved in preset.xml as "out4pads". The pad's own Output
   (0x95) stays Out1, so stock firmware plays such a pad on Out 1 and ignores the mask. Cleared whenever Phones Out
   changes. 0x13e: free in stock and ours (test_param_ids.py). */
#define MIX_PARAM_OUT4   0x13eu
#define MIX_CELL         ((void *)(0x24020088u + 0x3038u))       /* app: the project's global cell (its store) */
#define P_OUTBUS         0x95u   /* a pad's Output: Out1, Out2, Out3, Out1L .. Out3R (9); Out 4 = position 9 */
#define OUTBUS_OUT4      9
#define P_FX_DEST        0x148u  /* fxout.c: an FX return's Output: Out 1, Out 2, Out 3; Out 4 = 3 */
#define FX_DEST_OUT4     3

/* JOEBOX's solo state (patch RAM 0x2405ff60, solo.c): bank 2 gets it by pointer */
struct solo_state {
    uint32_t magic;
    uint8_t active;              /* mixer view is showing Solo mode */
    uint8_t pending;             /* MIX asked for Solo; consumed by the next mode change */
    uint8_t pad[2];
    uint8_t *view;
    uint16_t mask;               /* soloed cells, bit = cell index */
    uint16_t saved;              /* muted cells captured when the set became non-empty */
};

/* stock's mix bus, as FUN_0804da6c reads and writes it (a pad's buffer has the same shape) */
struct mix_bus {
    int32_t n0;                  /* frames it holds */
    int32_t n;                   /* frames in it now (0: n0) */
    float *l, *r;
    uint8_t silent;              /* 1: empty; the next add copies instead of adding */
    uint8_t stereo;              /* 0: r is not used */
    uint8_t _r[2];
};
#define MIX_FRAMES   128          /* a bus's room = the engine's block (insert.c); mix2_tap and fxout.c refuse more */

struct mix_state {
    uint32_t magic;
    uint16_t cue;                /* cued pads, bit = row * 4 + col (row 0 = the bottom row, as the cells' ids) */
    uint8_t cue_active;          /* the mixer view is showing the Cue page */
    uint8_t cue_pending;         /* MIX asked for Cue; consumed by the next mode change */
    /* audio task, set at each block's end by mix2_phones: the pads that need a mix buffer of their own (cued while
       Phones Out is Cue, or on Out 4 while it is Out 4); meter.c's mix_buffer reads it */
    volatile uint16_t own;
    volatile uint8_t phones;     /* Phones Out in force this block (meter.c's mix_out4 reads it) */
    uint8_t phones_seen;         /* the last value acted on; 0xff = none yet (a boot is not a change) */
    /* audio task: the cued pads' post-fader mix of this block, emptied after the phones took it */
    struct mix_bus cue_bus;
    float cue_l[MIX_FRAMES], cue_r[MIX_FRAMES];
    uint16_t cue_live, out4_live;  /* in force this block: cue (Phones Out = Cue), the Out 4 mask (= Out 4) */
    /* audio task: the Out 4 pads' post-fader mix and any FX return set to Out 4, emptied after the phones took it */
    struct mix_bus out4_bus;
    float out4_l[MIX_FRAMES], out4_r[MIX_FRAMES];
    /* the two Output lists with "Out 4" on the end, while Phones Out is Out 4 (the registry points here then) */
    const char *pad_names[10], *fx_names[4];
    const char *const *pad_orig, *const *fx_orig;   /* what the registry held before: put back after */
    uint32_t pad_count, fx_count;
    /* GUI: the strip Solo | Mute | Outs | Cue under the Mixer (stock's buttons, strip.h's kit; the rows shortened) */
    uint8_t *ui_view;            /* the view it was built on (0: not yet; a new view builds it again) */
    uint8_t outs_active;         /* the Mixer is showing the Outs page */
    uint8_t outs_pending;        /* (unused: want holds the page asked for) */
    uint8_t lit;                 /* the strip button shown lit (mix2.c's LIT_*) */
    uint8_t want;                /* the page MIX or the strip asked for, + 1 (0: none); taken by the next show */
    uint8_t btn[4][0xb4] __attribute__((aligned(4)));   /* strip.h's strip_btn x 4 (not included here: meter.c) */
    /* GUI: the Outs page */
    uint8_t outs_sel;            /* the cell knobs 1 and 4 step: stock's selection (view + 0x1e08), 0xff = none */
    uint8_t outs_shown;          /* the level labels hold output names: stock's go back when Outs is left */
    int16_t outs_acc;            /* knob 4's counts not yet a step */
};
#define MIX_STRIP_ID 0x804       /* 0x804 .. 0x807 the strip's buttons: free in stock and ours (keystrip.h ends 0x803) */
_Static_assert(sizeof(struct mix_state) <= MIX_BYTES, "inside its part of the permanent block (dyn.h DYN_END)");

/* bank 2 (mix2.c), called by solo.c's stand-ins only while b2_live() */
int mix2_next_screen(volatile struct solo_state *s, struct mix_state *m, int cur);    /* MIX pressed: the screen */
void mix2_set_mode(volatile struct solo_state *s, struct mix_state *m, uint8_t *view, int mute_mode);
void mix2_fill(volatile struct solo_state *s, struct mix_state *m, uint8_t *rect, int color, void *fb);
int mix2_touch_down(volatile struct solo_state *s, struct mix_state *m, uint8_t *view, void *pt);   /* 1 = taken */
int mix2_touch_move(volatile struct solo_state *s, struct mix_state *m, uint8_t *view);             /* 1 = taken */
void mix2_dots(const struct mix_state *m, uint8_t *view, void *canvas);    /* the cue dots (not on Cue) */
/* GUI tick of the Mixer view (meter.c's meter_view_tick, through solo.c): the strip built once a view, its lit button */
void mix2_tick(volatile struct solo_state *s, struct mix_state *m, uint8_t *view);
/* the Mixer view's messages (slot 12: the strip's buttons) and notifications (slot 13: knob 4 on Outs); 1 = taken */
int mix2_msg(volatile struct solo_state *s, struct mix_state *m, uint8_t *view, const uint16_t *msg);
int mix2_note(volatile struct solo_state *s, struct mix_state *m, uint8_t *view, const uint16_t *msg);
/* audio task: a pad's post-fader mix on its way into its bus (meter_thunk.S): the bus to add it to, 0 = none */
uint8_t *mix2_tap(struct mix_state *m, const uint8_t *pad, uint8_t *bus, const struct mix_bus *buf);
/* audio task: the phones' left / right buffer (n frames) before stock's Headphone gain; right = 1 ends the block.
   It also sets the state up the first time (bank 2's only way in before the Mixer has been shown). */
void mix2_phones(struct mix_state *m, float *out, int n, int right);
/* GUI task, from chopmode.c's hooks: a pad's Output set (returns the value stock stores), and the pad page's rows */
int mix2_out_set(const void *ref, int value);
void mix2_pages(const void *ref, uint32_t *list);

#endif
