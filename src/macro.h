/*
 * Macros (stage plan: Macro 1 .. 8): parameter ids, 2026-12-09. Registered by macro.c (bank 1). In build.sh's
 * bank 2 id hash: macro2.c and dynmem.c (bank 2) use it.
 *
 * Ids (Roi 2026-12-09, option A'): Macro 1 .. 5 on 0x113 .. 0x117, Macro 6 .. 8 on 0x140 .. 0x142.
 * Free in stock 3.1.9 (research/stock_param_ids.txt jumps 0x110 -> 0x118 and has no 0x14x) and not used by any id
 * of ours (test_macro_params.py checks both; test_param_ids.py checks the real registry once they are registered).
 * 0x142 is also the WIDGET id of stock's root pop-up list (keystrip2.c KV_ROOTS): another namespace, as 0x143 is
 * both the scale pop-up's widget id and P_TS_WIDEN.
 *
 * Registration (macro.c, from comp_register - Roi 2026-12-09 option A: bank 1): number, 0 .. 1000 shown as
 * 0 .. 100.0 % (TYPE_PCT, as Depth / Time / Clip / Shape in comp.c), xml "macro1" .. "macro8", labels
 * "Macro 1:" .. "Macro 8:". Per project (Roi): default 0 in the song cell's store (the project's <cell type="song">),
 * added by macro_defaults from SEQ 0o's mix_cell_defaults (the bl @0x08094500), after the Out 4 mask.
 */
#ifndef MACRO_H
#define MACRO_H
#include <stdint.h>

#define P_MACRO1   0x113
#define P_MACRO2   0x114
#define P_MACRO3   0x115
#define P_MACRO4   0x116
#define P_MACRO5   0x117
#define P_MACRO6   0x140
#define P_MACRO7   0x141
#define P_MACRO8   0x142
#define MACROS     8

/*
 * The snapshots A / B in the project (R2b, 2026-12-10): one entry per macro, xml "macroab1" .. "macroab8" in the song
 * cell, default 0. Value = B * 10000 + A, each half the macro's value + 1 (1 .. 1001), 0 = never grabbed: 0 leaves that
 * macro alone, so a press on a snapshot nobody grabbed does not pull the knobs to 0. Ids free in stock's registry and
 * in ours (read from the built image). Stock 3.1.9 skips the names and drops them when it saves.
 */
#define MACRO_AB_IDS   0x102, 0x103, 0x104, 0x105, 0x107, 0x10b, 0x10c, 0x12c
#define MACRO_AB_B     10000
#define MACRO_AB_MAX   (1001 * MACRO_AB_B + 1001)

/* Trns (transition): auto-crossfade time, global setting (settings.tml). List index 0..4 -> 2/4/8/16/32 bars. */
#define P_TRNS     0x14b

#define MACRO_MIN  0
#define MACRO_MAX  1000        /* 100.0 % */
#define MACRO_DEF  0

/*
 * Macro 1 .. 8 as modulation sources (Roi 2026-12-09, M1). The engine has ten global sources mod1 .. mod10 (codes
 * 0x0f .. 0x18, the Eurorack sibling's CV inputs) that the Blackbox never feeds; duck.c already takes mod1 .. mod4.
 * Macro 1 .. 6 = mod5 .. mod10, Macro 7 .. 8 = macrox / macroy (0x1e / 0x1f): the preset format's own names, so a
 * routing loads and saves on stock 3.1.9 too (it just does nothing there). Picker: duck.c's list, entries 16 .. 23.
 *
 * Each source is a source object in the engine; the slot reads the float at object + 4 (FUN_0806fb30). Objects, from
 * the engine's global slot handler FUN_080519e0's switch (codes 0x10 .. 0x17 by table @0x08051a0e, 0xf and 0x18 by
 * hand), disassembly only: mod5 0xd718, mod6 0xd6b4, mod7 0xd650, mod8 0xd5ec, mod9 0xd614, mod10 0xd5b0. They sit
 * in a 4 x 5 table at engine + 0xd5b0 (row 0x64, column 0x14); macrox / macroy, which the handler drops, get the two
 * entries no code uses: row 2 column 0 (0xd678) and row 3 column 0 (0xd6dc), through macro_src_thunk.
 * macro_feed (bank 2, from duck.c's audio tick) writes value / 1000 into all eight every block.
 */
#define MACRO_SRC_CODES  0x13, 0x14, 0x15, 0x16, 0x17, 0x18, 0x1e, 0x1f
#define MACRO_SRC_OBJS   0xd718, 0xd6b4, 0xd650, 0xd5ec, 0xd614, 0xd5b0, 0xd678, 0xd6dc
#define MACRO_X_OBJ      0xd678u   /* macrox (Macro 7) */
#define MACRO_Y_OBJ      0xd6dcu   /* macroy (Macro 8) */

void macro_register(void *table);              /* macro.c, bank 1: from comp_register */
void macro_defaults(void *store);              /* macro.c, bank 1: from mix_cell_defaults (the song cell, @0x08094500) */

/*
 * Snapshots A / B: the 8 macro values, nothing else, kept in the song cell (MACRO_AB_IDS). Stage 1: macro_grab and
 * macro_recall, an instant switch. The morph (auto-glide, stage 2) runs when A/B is picked from the header list:
 * every macro glides from where it is to the snapshot's value over the Trns time (beats, at the tempo of the moment). The audio task runs it (macro_feed), so it goes on when the page is closed,
 * and writes the values into the song cell as it goes: the knobs show it, a save keeps where it is.
 *   - a macro changed by anything else during the morph (a knob) leaves it and keeps that value
 *   - a preset load stops it (dynmem.c's dyn_release, before every load): the new project's values stay
 */
#define MACRO_OFFSET     (0x56800u + 0x49b10u)  /* dyn.h's permanent block, after mix.h's part */
#define MACRO_BYTES      0x100u
#define MACRO_MAGIC      0x4d414331u            /* "MAC1" */
#define MACRO_MIN_BEATS  0.25f                  /* never a jump, even with Trns at nothing */
struct macro_state {
    uint32_t magic;
    volatile uint32_t req;       /* GUI: + 1 = a morph asked for (to, beats are set) */
    volatile uint32_t seen;      /* the last req taken (audio), or dropped (a load) */
    volatile uint8_t run;        /* a morph is on */
    volatile uint8_t hand;       /* bit i: Macro i + 1 was changed by hand, out of this morph */
    uint8_t _r[2];
    float beats, pos;            /* its length; 0 .. 1 through it */
    int16_t to[MACROS], from[MACROS], last[MACROS];   /* last: what the song cell should still hold */
    /* the Macros page (macropage2.c, GUI task; open / close also set by the app task's key handlers) */
    uint32_t widget[13] __attribute__((aligned(4)));  /* a stock widget's base (0x34), our vtable, a child of the EQ view */
    uint8_t *view;               /* the EQ view it was added to (0: not yet) */
    uint32_t seen_ms;            /* its last frame on screen */
    volatile uint8_t open;       /* the page is up, over the EQ screen */
    uint8_t shown;               /* ... and drawn so: stock's own widgets are hidden (kids: which) */
    uint8_t right;               /* the group on the knobs: 0 = Macro 1 .. 4, 1 = 5 .. 8 */
    uint8_t sel;                 /* the header: 0 none picked (a load), 1 = A, 2 = B */
    uint8_t list;                /* the A / B list is up */
    uint8_t lit;                 /* the strip button held, + 1 */
    uint8_t dirty;               /* draw the page's still part again */
    uint32_t kids;
    int16_t acc[4];              /* knob counts not yet a step */
    /* crossfader (stage 2, 2026-12-10): manual A/B blend, strip GrabA | fader | GrabB */
    int16_t xfade;               /* position: 0 = all A, 1000 = all B */
    uint8_t xf_ok;               /* both A and B grabbed at least once: fader enabled */
    uint8_t xf_drag;             /* the fader is being dragged */
    int16_t xf_from;             /* fader position when a morph started (for animation) */
    uint8_t _r2[2];
};
struct macro_page;                              /* macropage2.c */
_Static_assert(sizeof(struct macro_state) <= MACRO_BYTES, "inside its part of the permanent block (dyn.h DYN_END)");

/* macro2.c, bank 2, b2_live() only. mem = master_block() (0: no memory, the macros still feed, no morph) */
void macro_feed(uint8_t *engine, uint8_t *mem, uint32_t frames);           /* audio task, before fw_process (duck.c) */
void macro_cc_flush_b2(uint8_t *mem, void *midi_q);                        /* audio task, after fw_process (duck.c) */
struct macro_state *macro_state_of(uint8_t *mem);                  /* made ready once a boot; 0 without memory */
void macro_grab(uint8_t *mem, unsigned which);                     /* GUI: the knobs as they stand -> A (0) / B (1) */
void macro_recall(uint8_t *mem, unsigned which);                   /* GUI: the knobs -> A (0) / B (1), at once */
void macro_morph(uint8_t *mem, unsigned which, float beats);       /* later stage: glide to A (0) / B (1) */
int macro_snap(int i, unsigned which);                             /* macro2.c: A(0)/B(1) value, -1 if not grabbed */

/*
 * Macro Matrix (8 destinations per macro, 64 slots total).
 * SDRAM: 0x200 B at MACRO_MAT_OFFSET (0x43f00..0x44100, reclaimed from seqpage's unused tail; DYN_END unchanged).
 *   dst: 0 = Off, 1..16 = SEQ 1..16 (MIDI CC), 17 = FX1 (pad send), 18 = FX2 (pad send)
 *   num: 0..127 (CC number for SEQ 1..16) or 0..15 (Pad 1..16 for FX1/FX2)
 *   amt: 0..1000 (0..+100% unipolar for SEQ CC) or -1000..+1000 (-100%..+100% bipolar for FX1/FX2)
 */
#define MACRO_SLOTS       8
#define MACRO_MAT_OFFSET  (0x56800u + 0x43f00u)
#define MACRO_MAT_BYTES   0x200u
#define MACRO_MAT_MAGIC   0x4d4d4154u            /* "MMAT" */
#define MACRO_DST_OFF     0
#define MACRO_DST_SEQ1    1
#define MACRO_DST_SEQ16   16
#define MACRO_DST_FX1     17
#define MACRO_DST_FX2     18
#define MACRO_DST_COUNT   19

struct macro_slot {
    uint8_t dst;
    uint8_t num;
    int16_t amt;
};

struct macro_matrix {
    uint32_t magic;
    struct macro_slot slots[MACROS][MACRO_SLOTS];  /* 256 B */
    float fx_mod[2][16];                           /* 128 B: summed FX1/FX2 send offset per pad */
    int8_t cc_last[MACROS][MACRO_SLOTS];           /*  64 B: last sent 7-bit CC (-1 = unsent) */
    uint16_t fx_active_mask;                       /*   2 B: bit q = pad q has active FX1/FX2 mod */
    uint16_t fx_dirty_mask;                        /*   2 B: bit q = pad q needs base send restored */
    uint8_t open;                                  /*   1 B: matrix popup open */
    uint8_t mac;                                   /*   1 B: 0..7 active macro */
    uint8_t sel;                                   /*   1 B: 0..7 selected row */
    uint8_t want_info;                             /*   1 B: app -> GUI toggle request */
    int16_t acc[4];                                /*   8 B: knob accumulators while popup open */
};
_Static_assert(sizeof(struct macro_matrix) <= MACRO_MAT_BYTES, "macro_matrix must fit its 0x200 SDRAM slot");

struct macro_matrix *macro_matrix_of(uint8_t *mem);                        /* macro2.c, bank 2 */
void macro_fx_apply_b2(uint8_t *mem, uint8_t *pad, unsigned q, int cls);   /* macro2.c, bank 2 */
void macro_save_xml_b2(void *prn, uint8_t *mem);                           /* macro2.c, bank 2 */
void macro_load_xml_b2(const void *session, uint8_t *mem);                 /* macro2.c, bank 2 */

static inline void macro_stop(uint8_t *mem)                        /* dynmem.c: a preset load is about to start */
{
    struct macro_state *s = (struct macro_state *)(mem + MACRO_OFFSET);
    s->seen = s->req;
    s->run = 0;
    s->sel = 0;                                                    /* the next project: no snapshot picked yet */
    s->xfade = 500;                                                /* the crossfader: centre */
    s->xf_from = 500;
    s->xf_ok = 0;
    s->dirty = 1;
    struct macro_matrix *mm = (struct macro_matrix *)(mem + MACRO_MAT_OFFSET);
    if (mm->magic == MACRO_MAT_MAGIC) {
        mm->open = 0;
        mm->want_info = 0;
        mm->fx_active_mask = 0;
        for (int i = 0; i < MACROS; i++)
            for (int j = 0; j < MACRO_SLOTS; j++) {
                mm->slots[i][j].dst = 0;
                mm->slots[i][j].num = 0;
                mm->slots[i][j].amt = 0;
                mm->cc_last[i][j] = -1;
            }
    }
}

/* macropage2.c, bank 2, b2_live() only; mem = master_block(), never 0 */
int mp_fx_b2(uint8_t *mem, unsigned screen);                       /* FX key, app task: 1 = the page took it */
int mp_back_b2(uint8_t *mem, unsigned key);                        /* BACK/INFO, app task: 1 = the page took it */
void mp_tick_b2(uint8_t *mem, uint8_t *view, uint8_t *flags);      /* the EQ view's tick, after stock's */
int mp_note_b2(uint8_t *mem, uint8_t *view, const uint16_t *msg);  /* a knob: 1 = taken */
int mp_title_b2(uint8_t *mem, uint8_t *info, int on_eq);           /* the title bar's text; on_eq: the EQ view is up */

#endif
