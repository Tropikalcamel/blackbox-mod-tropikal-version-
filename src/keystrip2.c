/*
 * The Keys screen's strip (SEQ 0l, batch 3), bank 2 half: four buttons along the bottom, ARP | Latch | Clear | Chords,
 * and one box that lists either the arp's settings or the chord shapes.
 *   ARP     tap: the arp on / off (lit while on). Long press: the arp strip, ARP | GTE | OCT | SPD (the type, gate,
 *           octaves and speed); ARP held there again: back.
 *   Latch   tap: on / off (lit): the keys let go keep playing (keystrip.c holds their key-ups back) until the next
 *           press after every key is up, or Latch off. SEQ 0n.2: with ARP off, Latch replays the held keys together
 *           at its rate (the arp engine, type Chord), as a sample does not hold like a synth: long notes build a
 *           drone. Long press: the rates' list (1/4, 1/2, 1 bar, 2 bars; 1/4 at boot; not saved). With ARP on the
 *           arp steps the latched keys at its own SPD.
 *   U Scale tap (or long press): the User scale's editor (SCL 2b, Roi 2026-12-08; the button was Clear, which never
 *           cleared from Keys on the unit, 0l .. 0n.3). The keys are hidden; 12 squares in two rows of 6, named from
 *           the root (root .. root + 5 on top), are the User scale's notes, lit = in; a tap toggles one (the root
 *           stays in). A bar above them: "Edit User: tap a note". The strip: Clear (the root alone) | Major | Minor |
 *           Done; BACK is Done too. Each change is the global setting userscale (0x111, scales.h), posted as 0x6e on
 *           the global cell 0x40, so the app saves settings.tml (FUN_0809fa50 -> FUN_08090cbc, from disassembly);
 *           scales2.c copies it into the User slot (32) on the next frame. The scale itself is not changed.
 *   Chords  tap = chord mode (the grid's squares named as chords, see "chord mode" below; knob 1 the inversion, knob
 *           2 row 4's voicing, each shown a moment in the middle box); long press = the box of chord.c's shapes.
 * INFO (key 0x0c; 0l had it as 7, which is BACK on the unit): the INFO strip; again: back. BACK (key 7) closes what is
 * open, then goes back to the main strip.
 * The number box and the list are marked for drawing every frame they are up: the piano repaints its keys each
 * frame, and on the unit its black keys covered the box (0l, GTE / OCT / SPD).
 * The arp strip: ARP lists the types (stock's menu, four rows, scrolled, centred over the keys as Fold's is; a type
 * tapped is picked and the list closes). GTE (0 .. 127), OCT (0 .. 3) and SPD (the sequencer's Step Len values) are a
 * number alone in a box in the middle.
 * The INFO strip: Ratch | Chance | - | -, each a number in the middle box (Ratch Off, 2 .. 8; Chance 0 .. 100 % in
 * tens), Ratch's up as it opens. The arp's N : D are the sequence's own Ratio, not set here.
 * Knobs as the user names them (stock's index: 0 top-left, 1 bottom-left, 2 top-right, 3 bottom-right; the user's
 * "knob 3" is the bottom-right one, as on Follow and the piano roll's menus; KNOB_NUMBER, KNOB_LIST):
 *   knob 3  (bottom-right) a number: on the main strip (grid page) the scale, as stock's scale list sets it (0x6e, cell 0x233,
 *           param 0x89); on the arp strip GTE / OCT / SPD (the one open, else the last one, opened).
 *   knob 4  (top-right) the choice in the arp types' list (opened if shut), taken as it turns.
 *   knobs 1, 2 on the piano: stock's (its four scroll the keys). SEQ 0m .. 0n.2 had them set the sequence's Length
 *           and Step Mode (0x6e, the piano's cell); removed in 0n.3 at the user's call (it did not change the
 *           sequence on the unit).
 * The arp's engine is the next build: here its settings are kept (not yet saved with the project) and shown.
 *
 * Stock pieces: the Keys view (ctor FUN_080ae1a0, GUI + 0x6ebe8, vtable 0x080f0978: tick slot 0, messages slot 12
 * FUN_080adaac, notifications slot 13 FUN_080adf4c). Its two key grids (+ 0x34 the keyboard, + 0xe30 a slicer's
 * slices) are 320 x 182 at 0, 0; the header row (+ 0x1c34) is 182 .. 220. A grid lays its keys out from its own rect
 * (FUN_080ad03e, base note at + 0xc64), so the strip takes the bottom 32 px by giving both grids {0, 32, 320, 150}.
 * The view's cell (the pad, 0x100 | row << 4 | col) is at + 0x1c30: Clear and Undo go up with it through FUN_080aed14
 * (tag 0x080cfba4, cell at + 8). Clear is the message the sequence view FUN_080c0a40 posts for EDIT's Clear Seq
 * (0x080c0f5a): type 0x25, + 0xc the pattern | 0x100, + 0x10 its value; the app's FUN_0809f820 (any screen but
 * Pads) reads the current pattern (param 0xc0 of pattern A's store) itself, snapshots (FUN_08098254) and clears it.
 * KEYS shows the piano first (pressed again: this grid view), a view of its own (GUI + 0x57780, ctor FUN_080af910,
 * vtable 0x080f0c48, cell at + 0x38, pad overlay + 0xce0): the same strip moves there (stock's remove / add child) with its settings, and the
 * piano's keys, laid out 182 tall by stock on every scroll, are fitted above it each frame.
 * Bank 2: calls only the firmware and strip2.c (strip.h under STRIP_B2). GUI task.
 */
#include "scales.h"
#include "keystrip.h"
#include "rack.h"
#include "lotar.h"
#include "seqmod.h"                               /* SEQ 0n: P_ARP_*, the arp's settings per sequence */

#define FN(addr) ((addr) | 1u)

typedef int (*post_fn)(uint8_t *w, const uint16_t *msg);
typedef void (*layout_fn)(uint8_t *grid, int base);
#define fw_post     ((post_fn)FN(0x080aed14))
#define fw_layout   ((layout_fn)FN(0x080ad03e))

#define TAG         0x080cfba4u
#define MSG_PRESS   1
#define MSG_RELEASE 2
#define MSG_KNOB    0x32
#define CELL_GLOBAL 0x40                          /* the global settings' cell (Tools; master.c's) */
#define SETTINGS    ((const void *)(0x24020088u + 0x8c90u))   /* app: global settings store */
#define P_KEYROOT   0x8a                          /* the Keys root: index 0 = A */
#define USERSCALE_MINOR 0x5ad                     /* 0 2 3 5 7 8 10 */
#define P_PATTERN   0xc0                          /* pattern A's store: the sequence's current pattern */
#define SEQ_STORES  ((const uint8_t *)0x24021c88u)   /* app + 0x1c00: a sequence's pattern A store, + row x 0x370 + col x 0xb0 */
typedef int (*setting_fn)(const void *store, int param);
#define fw_setting  ((setting_fn)FN(0x08093e9c))
#define W_ID        0x14
#define VIEW_CELL   0x1c30
#define GRID_KEYS   0x34
#define GRID_SLICES 0xe30
#define GRID_BASE   0xc64
#define KV_PADS     0x2080                        /* the pad overlay (vtable 0x080f09b8; its SEQ button id 0x104) */
#define KV_ROOTS    0x2d64                        /* the root list, stock's pop-up menu (id 0x142) */
#define KV_SCALES   0x4118                        /* the scale list (id 0x143) */
/* the piano (the first Keys page): its own view, GUI + 0x57780, ctor FUN_080af910 */
#define PIANO_VT    0x080f0c48u
#define PV_CELL     0x38
#define PV_PADS     0xce0                         /* its pad overlay, as the grid view's */
#define PV_KEYBOARD 0x3b4                         /* the keyboard (vtable 0x080f0c08, layout FUN_080af610) */
#define KB_KEYS     0x34                          /* its keys: 0x38 bytes each, + 0x740 of them */
#define KB_KEY_SIZE 0x38
#define KB_COUNT    0x740
#define KB_FULL     182                           /* stock's key heights: white the page, black its top half */
#define KB_BLACK    91
#define W_SET_RECT  0x20                          /* vtable slot: set the rect (stock's own, laying out the label) */
#define W_BG_LAYER  0x38                          /* a button's vtable slot (FUN_080a3772): + 0x97 / + 0x86, drawn in
                                                     the background pass, as stock's menu makes its rows (0x080bd618) */
#define W_DIRTY_BG  0x32                          /* + 0x32: the background pass is due (the tick ors it into ctx[1]) */
typedef void (*layer_fn)(uint8_t *w, int on);

typedef void (*child_fn)(uint8_t *parent, uint8_t *child);
typedef void (*rect_fn)(uint8_t *w, const int32_t *r);
#define fw_add_child ((child_fn)FN(0x080aec44))
#define fw_remove    ((child_fn)FN(0x080aec62))
#define fw_to_front  ((child_fn)FN(0x080aec90))

static int piano(const uint8_t *view)
{
    return *(const uint32_t *)view == PIANO_VT;
}
#define PAGE_W      320
#define PAGE_H      182                           /* under the header row */
#define COUNTS      400                           /* a knob's counts a step: chord.c's feel */
#define KNOB_NUMBER 3                             /* "knob 3" (bottom-right): a number (the scale, GTE / OCT / SPD) */
#define KNOB_LIST   2                             /* "knob 4" (top-right): the choice in a list (the arp types) */
#define KNOB_INV    0                             /* "knob 1" (top-left): chord mode's inversion */
#define KNOB_VOICING 1                            /* "knob 2" (bottom-left): chord mode's row-4 voicing */
#define MSG_EDIT    0x6e                          /* a setting to the app: cell + 8, param + 0xc, value + 0x10 */
#define KEYS_CELL   0x233                         /* the Keys settings' cell (stock's root / scale) */
#define P_SCALE     0x89
#define VIEW_SLICES 0x4550                        /* the grid shows a slicer's slices: no scale */
#define LINE        12                            /* a row's characters: 12 x 12 px, 6 px each side */
#define COL_W       (LINE * 12 + 12)
#define BOX_W       (COL_W + 8)
#define BOX_H       (KS_SHOWN * STRIP_ROW_H + 4)
#define VAL_W       120                           /* the number box, in the middle of the keys */
#define VAL_H       40

typedef int (*param_get_fn)(uint8_t *app, const void *ctx, unsigned param, unsigned *out);
typedef unsigned (*param_count_fn)(unsigned param);
#define fw_param_get   ((param_get_fn)FN(0x08099504))
#define fw_param_count ((param_count_fn)FN(0x0808e2a4))
#define APP            ((uint8_t *)0x24020088u)

static const char *const names[KS_BUTTONS] = {"ARP", "Latch", "UScale", "Chords"};
static const char *const user_names[KS_BUTTONS] = {"Clear", "Major", "Minor", "Done"};
static const char *const arp_names[KS_BUTTONS] = {"ARP", "GTE", "OCT", "SPD"};
static const uint8_t param_row[KS_BUTTONS] = {[KS_P_ARP] = ARP_TYPE, [KS_P_GTE] = ARP_GATE, [KS_P_OCT] = ARP_OCT,
                                              [KS_P_SPD] = ARP_RATE};
/* the INFO strip: the arp's ratchets (its N : D are the sequence's own); two buttons, two blank */
static const char *const info_names[KS_BUTTONS] = {"Ratch", "Chance", "", ""};
static const uint8_t info_row[KS_BUTTONS] = {[KS_P_RATCH] = ARP_RATCH, [KS_P_CHANCE] = ARP_CHANCE};
#define INFO_SHOWN  2
static const char *const blank[KS_SHOWN] = {"", "", "", ""};

/* MicroMonsta 2's directions in its order, then the others agreed on (2026-12-02) */
static const char *const types[] = {"Up", "3 Up", "Down", "3 Down", "Up/Dn", "Random", "Played", "Dn/Up", "Conv",
                                    "Diverg", "Thumb", "Pinky", "Walk", "Chord"};
/* SPD: the sequencer's own Step Len values, stock's names (8 bars .. 1/64; the beats are the floats at 0x080eca6c) */
#define STEP_NAMES  ((const char *const *)0x080eca30u)
#define STEP_COUNT  15
#define STEP_1_16   10
#define N_OF(a) ((int)(sizeof a / sizeof a[0]))

enum { SHOW_NAME, SHOW_NUM, SHOW_PLUS1, SHOW_TENS, SHOW_RATCH };
static const struct row {
    const char *label;
    const char *const *names;
    uint8_t count, def, show, counts;             /* counts: a knob's counts a step (0: COUNTS) */
} rows[ARP_ROWS] = {
    [ARP_TYPE] = {"Type", types, N_OF(types), 0, SHOW_NAME},
    [ARP_RATE] = {"SPD", STEP_NAMES, STEP_COUNT, STEP_1_16, SHOW_NAME, 0},   /* the sequencer's Step Len values */
    [ARP_OCT] = {"OCT", 0, 4, 0, SHOW_NUM, 0},                       /* 0 .. 3 octaves above */
    [ARP_GATE] = {"GTE", 0, 128, 64, SHOW_NUM, 100},                 /* 0 .. 127: finer counts, 100 a step */
    [ARP_RATCH] = {"Ratch", 0, 8, 0, SHOW_RATCH},                    /* Off, 2 .. 8 */
    [ARP_CHANCE] = {"RChance", 0, 11, 10, SHOW_TENS},                /* 0 .. 100 %: how often a step ratchets */
    [ARP_N] = {"N", 0, 16, 0, SHOW_PLUS1},                           /* the sequencer's Ratio N : D, 1 .. 16 */
    [ARP_D] = {"D", 0, 16, 0, SHOW_PLUS1},
};

/* SEQ 0n.2: Latch's repeat rates, as Step Len indices (stock's names: 0x080eca30) */
static const uint8_t latch_rates[] = {6, 4, 3, 2};   /* 1/4, 1/2, 1 bar, 2 bars */
#define LATCH_RATES ((int)(sizeof latch_rates / sizeof latch_rates[0]))
#define T_CHORD_TYPE 13                           /* arp.c's Chord: every held note at once, each step */

/* the arp setting a strip button stands for, on the strip showing */
static int row_of(const struct keystrip *k, int p)
{
    return (k->mode == KS_INFO_STRIP ? info_row : param_row)[p];
}

/* chord.c's shapes, named in full (its own names are three characters for the root button) */
static const char *const chords[] = {"Off", "Triad", "7th", "9th", "Sus2", "Sus4", "6th", "Add9", "Power", "Octave",
                                     "Open", "Shell", "Quartal", "m7 par", "m9 par", "Maj7 par"};

/* ---- text ---- */

static int put(char *s, int n, const char *t)
{
    while (*t && n < LINE)
        s[n++] = *t++;
    return n;
}

static int put_num(char *s, int n, int v)
{
    char d[4];
    int k = 0;
    do {
        d[k++] = (char)('0' + v % 10);
        v /= 10;
    } while (v && k < 4);
    while (k && n < LINE)
        s[n++] = d[--k];
    return n;
}

/* one of a setting's values, as its list shows it */
static void value_text(int r, int v, char *s)
{
    const struct row *w = &rows[r];
    int n;
    if (w->show == SHOW_NAME)
        n = put(s, 0, w->names[v]);
    else if (w->show == SHOW_NUM)
        n = put_num(s, 0, v);
    else if (w->show == SHOW_PLUS1)
        n = put_num(s, 0, v + 1);
    else if (w->show == SHOW_TENS)
        n = put(s, put_num(s, 0, v * 10), "%");
    else
        n = v ? put_num(s, 0, v + 1) : put(s, 0, "Off");
    s[n] = 0;
}

static void chord_text(int r, char *s)
{
    int n = r < N_OF(chords) ? put(s, 0, chords[r]) : put_num(s, put(s, 0, "Shape "), r);
    s[n] = 0;
}

/* ---- the box ---- */

static int count(const struct keystrip *k)
{
    return k->kind == KS_BOX_ARP ? rows[row_of(k, k->param)].count : k->kind == KS_BOX_LATCH ? LATCH_RATES : k->shapes;
}

static void fill(struct keystrip *k)
{
    char s[LINE + 1];
    int n = count(k);
    if (k->sel >= n)
        k->sel = (uint8_t)(n ? n - 1 : 0);
    if (k->sel < k->top)
        k->top = k->sel;
    if (k->sel >= k->top + KS_SHOWN)
        k->top = (uint8_t)(k->sel - KS_SHOWN + 1);
    if (k->top + KS_SHOWN > n)
        k->top = (uint8_t)(n > KS_SHOWN ? n - KS_SHOWN : 0);
    for (int i = 0; i < KS_SHOWN; i++) {
        int r = k->top + i;
        s[0] = 0;
        if (r < n) {
            if (k->kind == KS_BOX_ARP)
                value_text(row_of(k, k->param), r, s);
            else if (k->kind == KS_BOX_LATCH)
                s[put(s, 0, STEP_NAMES[latch_rates[r]])] = 0;
            else
                chord_text(r, s);
        }
        strip_label(k->box + 0x34 + i * 0xa0, s);
    }
    strip_box_current(k->box, KS_SHOWN, k->sel - k->top);
}

static void lights(struct keystrip *k)
{
    if (k->mode != KS_MAIN) {                     /* the arp / INFO strip: the parameter whose list or number is up */
        for (int i = 0; i < KS_BUTTONS; i++)
            strip_pressed(k->btn[i], (k->kind == KS_BOX_ARP || k->kind == KS_NUMBER) && k->param == i);
        k->lit_shape = k->shape;
        return;
    }
    strip_pressed(k->btn[KS_ARP], k->arp_on);
    strip_pressed(k->btn[KS_LATCH], k->latch || k->kind == KS_BOX_LATCH);
    strip_pressed(k->btn[KS_CHORDS], k->chord_on || k->shape != 0 || k->kind == KS_BOX_CHORDS);
    k->lit_shape = k->shape;
}

static uint8_t *box_btn(struct keystrip *k)
{
    return k->btn[k->kind == KS_BOX_ARP ? k->param : k->kind == KS_BOX_LATCH ? KS_LATCH : KS_CHORDS];
}

static void close_box(struct keystrip *k)
{
    if (k->kind == KS_NUMBER || k->kind == KS_READOUT)
        strip_hide(k->val, 1);
    else if (k->kind != KS_CLOSED)
        strip_box_show(k->box, box_btn(k), 0);
    k->kind = KS_CLOSED;
    lights(k);
}

/* the number box: GTE / OCT / SPD's (INFO: Ratch / Chance's) value, alone in the middle; knob 3 turns it */
static void show_number(struct keystrip *k)
{
    char s[LINE + 1];
    int r = row_of(k, k->param);
    value_text(r, k->arp[r], s);
    strip_label(k->val, s);
}

static void open_number(struct keystrip *k, int p)
{
    close_box(k);
    k->kind = KS_NUMBER;
    k->param = (uint8_t)p;
    if (k->mode == KS_INFO_STRIP)
        k->info_number = (uint8_t)p;
    else
        k->number = (uint8_t)p;
    show_number(k);
    strip_pressed(k->val, 1);
    strip_hide(k->val, 0);
    lights(k);
}

/* the chord box, or the arp strip's parameter p's values, the one in use lit */
static void open_box(struct keystrip *k, int kind, int p)
{
    close_box(k);
    k->kind = (uint8_t)kind;
    k->param = (uint8_t)p;
    k->top = 0;
    k->sel = kind == KS_BOX_CHORDS ? k->shape : kind == KS_BOX_LATCH ? k->latch_rate : k->arp[row_of(k, p)];
    fill(k);
    strip_box_show(k->box, box_btn(k), 1);
    lights(k);
}

static void set_mode(struct keystrip *k, int mode)
{
    close_box(k);
    k->mode = (uint8_t)mode;
    for (int i = 0; i < KS_BUTTONS; i++)
        strip_label(k->btn[i], (mode == KS_ARP_STRIP    ? arp_names
                                : mode == KS_INFO_STRIP ? info_names
                                : mode == KS_USER_STRIP ? user_names
                                                        : names)[i]);
    lights(k);
}

/* ---- chord mode: the grid's squares named as chords (the plan's target 1, modelled on Scaler) ----
   The scale grid: rows of octaves, columns the scale's degrees (I .. VII, then I an octave up). In chord mode each
   square is a chord built on its own note from the scale's notes: rows, bottom to top, the triad, its parallel
   (major <-> minor), the 7th, the 7th in row 4's voicing (knob 2). The bottom row also names the degree (I, ii ..),
   the top row the voicing. Scales of 3 .. 8 notes; chromatic stays stock. Named only (the playing is next). */
#define CELL_FIRST  0x34                          /* the grid's squares: 52 of 0x3c from + 0x34, note at + 0x38 */
#define CELL_SIZE   0x3c
#define CELL_COUNT  52
#define CELL_NOTE   0x38
#define CELL_NUMBER 0x37                          /* the slice's number is drawn */
#define GRID_COUNT  0xc74                         /* how many slices */
#define fw_keys_show ((void (*)(uint8_t *))((0x080ad978) | 1u))        /* one of the two grids, by VIEW_SLICES */
#define fw_cell_note ((void (*)(uint8_t *, int))((0x080ad8ac) | 1u))   /* a square's note; ends the one it held */
#define CELL_LIT    0x35                          /* stock lights a held square only with this set */
#define CHORD_ROWS  4
#define SCALES      ((const uint8_t *)0x24015a38u) /* stock's scale table: 0x1c each, offsets at + 1, count + 0x10 */
#define SCALE_SIZE  0x1c
#define SCALE_TABLE 24
#define COL_TEXT    0x0e                          /* stock's label colours: on a square, on a lit square */
#define COL_TEXT_LIT 0x0f
#define RO_MS       1500                          /* a knob's value shows this long */

typedef int (*held_fn)(int note);
typedef void (*text_fn)(const char *s, const int32_t *at, int colour, void *canvas);
#define fw_note_held  ((held_fn)FN(0x080ba3fc))
#define fw_text_small ((text_fn)FN(0x0808f23c))   /* 6 x 8, from {x, y}, clipped to its w, h (a rect, as stock's) */
#define fw_text_big   ((text_fn)FN(0x0808ee54))   /* 12 x 16, in {x, y, w, h} */

static const char *const note_names[12] = {"C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B"};
static const char *const romans[7] = {"I", "II", "III", "IV", "V", "VI", "VII"};
static const char *const inv_names[4] = {"Root", "1st inv", "2nd inv", "3rd inv"};
static const char *const voicing_names[5] = {"Close", "Drop 2", "Open", "Spread", "Shell"};
static const char *const voicing_tags[5] = {"Cls", "Dr2", "Opn", "Spr", "Shl"};
enum { Q_MAJ, Q_MIN, Q_DIM, Q_AUG, Q_OTHER };
#define NAME_FITS 6                               /* small letters a square holds */

/* stage 2a: the 106-slot copy in the same block as k (scales.h) once scales2.c has built it, else stock's 24 */
static const uint8_t *scale_of(const struct keystrip *k, int *n)
{
    const struct scales *s = (const struct scales *)((const uint8_t *)k - (0x56800u + 0x44110u) + SCALES_OFFSET);
    int big = s->magic == SCALES_MAGIC;
    const uint8_t *t = big ? s->e[0] : SCALES;
    const uint8_t *e = t + (k->scale_now < (big ? SCALE_SLOTS : SCALE_TABLE) ? k->scale_now : 0) * SCALE_SIZE;
    *n = e[0x10];
    return e + 1;
}

/* a degree's note above the scale's root, d past the top wrapping into the octaves above */
static int degree(const uint8_t *off, int n, int d)
{
    return off[d % n] + 12 * (d / n);
}

static int quality(int third, int fifth)
{
    if (fifth == 7 && (third == 4 || third == 3))
        return third == 4 ? Q_MAJ : Q_MIN;
    return fifth == 6 && third == 3 ? Q_DIM : fifth == 8 && third == 4 ? Q_AUG : Q_OTHER;
}

/* the chord's name after its root, spelled from its intervals: m, 7 / M7 / 6, s2 / s4, b5 / #5.
   seventh < 0: the triad alone. Odd scales (Hijaz Kar's E G# Bb) come out as E(b5), E7b5 */
static int suffix(char *s, int third, int fifth, int seventh)
{
    int m = 0;
    if (third == 3 && fifth == 6 && seventh != 10)
        return put(s, 0, seventh == 9 ? "o7" : seventh == 11 ? "oM7" : "o");
    if (third == 4 && fifth == 8)
        return put(s, 0, seventh == 10 ? "+7" : seventh == 11 ? "+M7" : "+");
    if (third == 3)
        m = put(s, m, "m");
    m = put(s, m, seventh == 11 ? "M7" : seventh == 10 ? "7" : seventh == 9 ? "6" : "");
    m = put(s, m, third == 2 ? "s2" : third == 5 ? "s4" : third == 3 || third == 4 ? "" : "?");
    const char *f = fifth == 6 ? "b5" : fifth == 8 ? "#5" : fifth == 7 ? "" : "?";
    if (m == 0 && *f) {                           /* E(b5), not Eb5, which reads as E flat */
        m = put(s, m, "(");
        m = put(s, m, f);
        return put(s, m, ")");
    }
    return put(s, m, f);
}

/* the square's row and column in the grid; 0 if it is not one of the chord grid's */
static int place(const struct keystrip *k, const uint8_t *cell, int *row, int *col)
{
    const uint8_t *g = k->view + GRID_KEYS;
    unsigned at = (unsigned)(cell - (g + CELL_FIRST));
    if (at >= CELL_COUNT * CELL_SIZE || at % CELL_SIZE)
        return 0;
    const int32_t *gr = (const int32_t *)(g + 4), *cr = (const int32_t *)(cell + 4);
    if (cr[2] <= 0 || cr[3] <= 0)
        return 0;
    *col = (cr[0] - gr[0]) / cr[2];
    *row = (cr[1] - gr[1]) / cr[3];
    return *row >= 0 && *row < CHORD_ROWS;
}

/* The drum rack on Keys: the slice grid with the eight slots only, two rows as on the rack's page (1 to 4 on top), on the white
   keys from C2. -> the rack's memory if this grid view shows the rack pad */
static unsigned keys_cell(const uint8_t *view);

#define KEYS_OFFSET (0x56800u + 0x44110u)          /* keystrip.c's */

static uint8_t *rack_keys(const struct keystrip *k, const uint8_t *view)
{
    uint8_t *mem = (uint8_t *)k - KEYS_OFFSET;
    if (!view || piano(view))
        return 0;
    unsigned c = keys_cell(view), row = c >> 4, col = c & 15u;
    return row < 4u && col < 4u && kit_of(mem, row * 4u + col) ? mem : 0;
}

static uint8_t *lotar_keys(const struct keystrip *k, const uint8_t *view)
{
    uint8_t *mem = (uint8_t *)k - KEYS_OFFSET;
    if (!view || piano(view))
        return 0;
    unsigned c = keys_cell(view), row = c >> 4, col = c & 15u;
    return row < 4u && col < 4u && DYN_LXR_VOICE(mem)[row * 4u + col] == LOTAR_MODEL ? mem : 0;
}

static int lotar_square(const struct keystrip *k, const uint8_t *cell)
{
    if (!lotar_keys(k, k->view) || !k->view[VIEW_SLICES])
        return -1;
    unsigned at = (unsigned)(cell - (k->view + GRID_SLICES + CELL_FIRST));
    return at < 12u * CELL_SIZE && at % CELL_SIZE == 0 ? (int)(at / CELL_SIZE) : -1;
}

/* the slot a square stands for, -1 = none */
static int rack_square(const struct keystrip *k, const uint8_t *cell)
{
    if (!rack_keys(k, k->view) || !k->view[VIEW_SLICES])
        return -1;
    unsigned at = (unsigned)(cell - (k->view + GRID_SLICES + CELL_FIRST));
    return at < RACK_SLOTS * CELL_SIZE && at % CELL_SIZE == 0 ? (int)(at / CELL_SIZE) : -1;
}

int kc_ours_b2(const struct keystrip *k, const uint8_t *cell)
{
    if (rack_square(k, cell) >= 0 || lotar_square(k, cell) >= 0)
        return 1;
    int n, row, col;
    if (!k->chord_on || !k->view || piano(k->view) || k->view[VIEW_SLICES])
        return 0;
    scale_of(k, &n);
    return n >= 3 && n <= 8 && place(k, cell, &row, &col) && col <= n;
}

/* the square's chord name (s) and, in the bottom row the degree, in the top row the voicing (tag) */
static void chord_of(const struct keystrip *k, const uint8_t *cell, char *s, char *tag)
{
    int n, row, col;
    const uint8_t *off = scale_of(k, &n);
    place(k, cell, &row, &col);
    int d = col % n, r0 = degree(off, n, d);
    int third = degree(off, n, d + 2) - r0, fifth = degree(off, n, d + 4) - r0;
    int q = quality(third, fifth);
    int m = put(s, 0, note_names[*(const int32_t *)(cell + CELL_NOTE) % 12]);
    if (row == 1 && q != Q_OTHER)                 /* the parallel: major <-> minor */
        m = put(s, m, q == Q_MAJ || q == Q_AUG ? "m" : "");
    else if (row < 2 || m + suffix(s + m, third, fifth, degree(off, n, d + 6) - r0) > NAME_FITS)
        m += suffix(s + m, third, fifth, -1);     /* a 7th past a square's width (G#6s2b5): the triad's name */
    else
        m += suffix(s + m, third, fifth, degree(off, n, d + 6) - r0);
    s[m] = 0;
    tag[0] = 0;
    if (row == 0 && n == 7) {                     /* the degree: upper case major, lower case minor */
        m = put(tag, 0, romans[d]);
        if (q == Q_MIN || q == Q_DIM)
            for (int i = 0; i < m; i++)
                tag[i] = (char)(tag[i] + 'a' - 'A');
        tag[put(tag, m, q == Q_DIM ? "o" : q == Q_AUG ? "+" : "")] = 0;
    } else if (row == CHORD_ROWS - 1) {
        tag[put(tag, 0, voicing_tags[k->voicing])] = 0;
    }
}

/* ---- chord mode playing: the square's chord as notes (the app task asks, through keystrip.c) ---- */

void kc_press_b2(struct keystrip *k, const uint8_t *cell)
{
    int row, col, note = *(const int32_t *)(cell + CELL_NOTE);
    if (note < 0 || note > 127)
        return;
    k->press[note] = kc_ours_b2(k, cell) && place(k, cell, &row, &col) ? (uint8_t)(0x80 | row << 4 | col) : 0;
}

/* row 4's voicing of a root-position 7th {0, 3rd, 5th, 7th} */
static void voice(int *iv, int *c, int v)
{
    int t = iv[1], f = iv[2], s = iv[3];
    if (v == 1) {                                 /* Drop 2: the 5th an octave down */
        iv[2] = f - 12;
    } else if (v == 2) {                          /* Open: drop 2 and 4 */
        iv[0] = -12;
        iv[2] = f - 12;
    } else if (v == 3) {                          /* Spread: root, 5th, then the 3rd and 7th an octave up */
        iv[1] = t + 12;
        iv[3] = s + 12;
    } else if (v == 4) {                          /* Shell: root, 3rd, 7th */
        iv[2] = s;
        *c = 3;
    }
}

/* knob 1's inversion: the lowest note up an octave, inv times */
static void invert(int *iv, int c, int inv)
{
    for (int j = 0; j < inv % c; j++) {
        int lo = 0;
        for (int i = 1; i < c; i++)
            if (iv[i] < iv[lo])
                lo = i;
        iv[lo] += 12;
    }
}

int kc_notes_b2(const struct keystrip *k, unsigned note, uint8_t *out)
{
    int n, c = 3, iv[4];
    if (note > 127 || !k->chord_on || !(k->press[note] & 0x80))
        return 0;
    const uint8_t *off = scale_of(k, &n);
    if (n < 3 || n > 8)
        return 0;
    int row = (k->press[note] >> 4) & 7, d = (k->press[note] & 0xf) % n, r0 = degree(off, n, d);
    int third = degree(off, n, d + 2) - r0, fifth = degree(off, n, d + 4) - r0;
    int q = quality(third, fifth);
    if (row == 1 && q != Q_OTHER) {               /* the parallel, as its name: major <-> minor */
        third = q == Q_MAJ || q == Q_AUG ? 3 : 4;
        fifth = 7;
    }
    iv[0] = 0;
    iv[1] = third;
    iv[2] = fifth;
    if (row >= 2) {
        iv[3] = degree(off, n, d + 6) - r0;
        c = 4;
    }
    if (row == CHORD_ROWS - 1)
        voice(iv, &c, k->voicing);
    invert(iv, c, k->inv);
    int m = 0;
    for (int i = 0; i < c; i++) {
        int v = (int)note + iv[i];
        if (v >= 0 && v <= 127)
            out[m++] = (uint8_t)v;
    }
    return m;
}

static int text_len(const char *s)
{
    int n = 0;
    while (s[n])
        n++;
    return n;
}

void kc_draw_b2(const struct keystrip *k, const uint8_t *cell, const uint8_t *ctx)
{
    char s[LINE + 1], tag[LINE + 1];
    if (!ctx[0])
        return;
    void *canvas = *(void *const *)(ctx + 4);
    const int32_t *r = (const int32_t *)(cell + 4);
    int note = *(const int32_t *)(cell + CELL_NOTE);
    int colour = cell[CELL_LIT] && fw_note_held(note) ? COL_TEXT_LIT : COL_TEXT;
    int slot = rack_square(k, cell);
    int lsq = slot < 0 ? lotar_square(k, cell) : -1;
    if (lsq >= 0) {
        unsigned c = keys_cell(k->view);
        uint8_t *mem = (uint8_t *)k - KEYS_OFFSET;
        const struct lotar_patch *lp = lotar_patch_of(mem, (c >> 4) * 4u + (c & 15u));
        uint8_t nm[6], op[6];
        lotar_scale_notes(lp, nm, op);
        uint8_t m_note = nm[lsq % 6];
        int m = put(s, 0, note_names[m_note % 12]);
        s[m++] = (char)('0' + m_note / 12 - 1);
        s[m] = 0;
        tag[put(tag, 0, lsq < 6 ? "PLUCK" : "STRUM")] = 0;
    } else if (slot >= 0) {                              /* its name, and the key it is on */
        unsigned c = keys_cell(k->view);
        s[put(s, 0, kit_name((uint8_t *)k - KEYS_OFFSET, (c >> 4) * 4u + (c & 15u), (unsigned)slot))] = 0;
        int m = put(tag, 0, note_names[note % 12]);
        tag[m++] = (char)('0' + note / 12 - 1);
        tag[m] = 0;
    } else {
        chord_of(k, cell, s, tag);
    }
    int len = text_len(s);
    if (len * 12 <= r[2] - 2) {                   /* big when it fits */
        int32_t at[4] = {r[0] + (r[2] - len * 12) / 2, r[1] + (r[3] - 16) / 2, len * 12, 16};
        fw_text_big(s, at, colour, canvas);
    } else {
        int dx = (r[2] - len * 6) / 2, dy = (r[3] - 8) / 2;
        int32_t at[4] = {r[0] + dx, r[1] + dy, r[2] - dx, r[3] - dy};
        fw_text_small(s, at, colour, canvas);
    }
    if (tag[0]) {
        int32_t at[4] = {r[0] + 2, r[1] + 1, r[2] - 2, r[3] - 1};   /* where stock puts its note label */
        fw_text_small(tag, at, colour, canvas);
    }
}

static void redraw_grid(uint8_t *view)
{
    if (!piano(view))
        strip_hide(view + GRID_KEYS, view[GRID_KEYS + W_HIDDEN]);
}

/* a chord-mode knob's value in the middle box for a moment */
static void readout(struct keystrip *k, const char *s)
{
    if (k->kind != KS_READOUT)
        close_box(k);
    k->kind = KS_READOUT;
    strip_label(k->val, s);
    strip_pressed(k->val, 1);
    strip_hide(k->val, 0);
    k->ro_until = k->seen + RO_MS;
}

/* ---- SCL 2b: the U Scale editor (the header of this file) ---- */
#define SQ_W        48                            /* the squares: two rows of 6 over the keys' 320 x 150 */
#define SQ_H        54
#define SQ_STEP     52
#define BAR_Y       150

static struct ks_edit *edit_of(struct keystrip *k)
{
    return (struct ks_edit *)((uint8_t *)k + KS_EDIT_GAP);
}

/* the root as the squares name it: semitones above C (stock's root index 0 = A) */
static unsigned root_now(void)
{
    uint32_t ctx[2];
    unsigned v = 0;
    ctx[0] = 0;
    ctx[1] = KEYS_CELL;
    fw_param_get(APP, ctx, P_KEYROOT, &v);
    return (v + 9) % 12;
}

/* the User scale's notes as scales2.c reads them: 12 bits, the root always in, 0 (never set) = Major */
static unsigned user_now(void)
{
    unsigned m = (unsigned)fw_setting(SETTINGS, P_USERSCALE) & 0xfffu;
    return m ? m | 1u : USERSCALE_MAJOR;
}

static void edit_show(struct keystrip *k)
{
    struct ks_edit *e = edit_of(k);
    for (int i = 0; i < KS_NOTES; i++) {
        strip_label(e->sq[i], note_names[(k->edit_root + i) % 12]);
        strip_pressed(e->sq[i], k->umask >> i & 1);
    }
}

/* a new mask: shown at once, and up to the app as the global setting (saved in settings.tml) */
static void edit_set(struct keystrip *k, unsigned mask)
{
    uint32_t m[6];
    k->umask = (uint16_t)((mask & 0xfffu) | 1u);
    m[0] = MSG_EDIT;
    m[1] = TAG;
    m[2] = CELL_GLOBAL;
    m[3] = P_USERSCALE;
    m[4] = k->umask;
    m[5] = 0;
    fw_post(k->view, (const uint16_t *)m);
    edit_show(k);
}

/* the keys hidden (their flags kept) or put back */
static void edit_keys(struct keystrip *k, int hide)
{
    uint8_t *w[2] = {k->view + GRID_KEYS, k->view + GRID_SLICES};
    if (piano(k->view)) {
        w[0] = k->view + PV_KEYBOARD;
        w[1] = 0;
    }
    for (int i = 0; i < 2; i++) {
        if (!w[i])
            continue;
        if (hide) {
            k->hid[i] = w[i][W_HIDDEN];
            strip_hide(w[i], 1);
        } else {
            strip_hide(w[i], k->hid[i]);
        }
    }
}

static void edit_open(struct keystrip *k)
{
    struct ks_edit *e = edit_of(k);
    set_mode(k, KS_USER_STRIP);
    k->edit_root = (uint8_t)root_now();
    k->umask = (uint16_t)user_now();
    edit_keys(k, 1);
    edit_show(k);
    strip_hide_all(e->sq, KS_NOTES, 0);
    strip_hide(e->bar, 0);
    k->editing = 1;
}

static void edit_close(struct keystrip *k)
{
    struct ks_edit *e = edit_of(k);
    if (!k->editing)
        return;
    k->editing = 0;
    strip_hide_all(e->sq, KS_NOTES, 1);
    strip_hide(e->bar, 1);
    edit_keys(k, 0);
    if (!piano(k->view)) {                        /* the User scale may have other notes now: laid out again */
        uint8_t *g = k->view + GRID_KEYS;
        fw_layout(g, *(int32_t *)(g + GRID_BASE));
        redraw_grid(k->view);
    }
    set_mode(k, KS_MAIN);
}

static void edit_build(struct keystrip *k, uint8_t *view)
{
    struct ks_edit *e = edit_of(k);
    for (int i = 0; i < KS_NOTES; i += KS_SHOWN)
        strip_buttons(view, &e->sq[i], KS_SHOWN, KS_EDIT_ID + i, blank);
    for (int i = 0; i < KS_NOTES; i++) {
        int row = i / 6, col = i % 6;             /* the root's six on top */
        strip_rect(e->sq[i], (struct rect){(PAGE_W - 5 * SQ_STEP - SQ_W) / 2 + col * SQ_STEP,
                                            row ? STRIP_H + 2 : STRIP_H + 4 + SQ_H + 4, SQ_W, SQ_H});
    }
    strip_buttons(view, &e->bar, 1, KS_BAR_ID, blank);
    strip_rect(e->bar, (struct rect){4, BAR_Y, PAGE_W - 8, PAGE_H - BAR_Y - 2});
    strip_label(e->bar, "Edit User: tap a note");
    strip_hide_all(e->sq, KS_NOTES, 1);
    strip_hide(e->bar, 1);
    k->editing = 0;
}

/* the editor's buttons follow the strip when KEYS swaps the piano and the grid view */
static void edit_move(struct keystrip *k, uint8_t *view)
{
    struct ks_edit *e = edit_of(k);
    for (int i = 0; i < KS_NOTES; i++) {
        fw_remove(k->view, e->sq[i]);
        fw_add_child(view, e->sq[i]);
    }
    fw_remove(k->view, e->bar);
    fw_add_child(view, e->bar);
}

/* ---- the page ---- */

/* The piano lays its keys out 182 tall from its own y (white the whole height, black the top 91), on every scroll
   (FUN_080af610): fit each key it laid out into the 150 above the strip, white 150, black the top 75. */
static void shrink_piano(uint8_t *view)
{
    uint8_t *kb = view + PV_KEYBOARD;
    int32_t *r = (int32_t *)(kb + 4);
    int moved = 0;
    if (r[1] != STRIP_H || r[3] != PAGE_H - STRIP_H) {
        r[0] = 0;
        r[1] = STRIP_H;
        r[2] = PAGE_W;
        r[3] = PAGE_H - STRIP_H;
        moved = 1;
    }
    int n = *(int32_t *)(kb + KB_COUNT);
    for (int i = 0; i < n && i < 32; i++) {
        uint8_t *key = kb + KB_KEYS + i * KB_KEY_SIZE;
        const int32_t *kr = (const int32_t *)(key + 4);
        int32_t to[4] = {kr[0], STRIP_H, kr[2], PAGE_H - STRIP_H};
        if (kr[3] == KB_BLACK) {
            to[3] = (PAGE_H - STRIP_H) / 2;
            to[1] = PAGE_H - to[3];
        } else if (kr[3] != KB_FULL) {
            continue;                             /* fitted already */
        }
        (*(rect_fn *)(*(uint8_t **)key + W_SET_RECT))(key, to);
        moved = 1;
    }
    if (moved)
        strip_hide(kb, kb[W_HIDDEN]);             /* drawn again */
}

/* both grids in the space above the strip; a grid given another rect (or its first one) is laid out again */
static void shrink(uint8_t *view)
{
    static const uint16_t at[2] = {GRID_KEYS, GRID_SLICES};
    if (piano(view)) {
        shrink_piano(view);
        return;
    }
    for (int i = 0; i < 2; i++) {
        uint8_t *g = view + at[i];
        int32_t *r = (int32_t *)(g + 4);
        if (r[1] == STRIP_H && r[3] == PAGE_H - STRIP_H)
            continue;
        r[0] = 0;
        r[1] = STRIP_H;
        r[2] = PAGE_W;
        r[3] = PAGE_H - STRIP_H;
        fw_layout(g, *(int32_t *)(g + GRID_BASE));
        strip_hide(g, g[W_HIDDEN]);                   /* drawn again, hidden or not as it was */
    }
}

static void lotar_grid(struct keystrip *k, uint8_t *view)
{
    uint8_t *mem = lotar_keys(k, view);
    if (!mem)
        return;
    uint8_t *g = view + GRID_SLICES, *cell = g + CELL_FIRST;
    unsigned c = keys_cell(view), q = (c >> 4) * 4u + (c & 15u);
    const struct lotar_patch *lp = lotar_patch_of(mem, q);
    uint8_t nm[6], op[6];
    lotar_scale_notes(lp, nm, op);
    int root = nm[0];
    int first_note = 60 + (nm[0] - root);
    int second_note = 60 + (nm[1] - root);
    if (view[VIEW_SLICES] && *(int32_t *)(g + GRID_COUNT) == 12 && !cell[CELL_NUMBER]
        && *(int32_t *)(cell + CELL_NOTE) == first_note
        && *(int32_t *)(cell + CELL_SIZE + CELL_NOTE) == second_note)
        return;
    view[VIEW_SLICES] = 1;
    fw_keys_show(view);
    *(int32_t *)(g + GRID_COUNT) = 12;
    fw_layout(g, 48);
    ((void (*)(uint8_t *, const char *))FN(0x080a3dec))(view + 0x2cc4u, "LOTAR");
    const int32_t *gr = (const int32_t *)(g + 4);
    for (unsigned i = 0; i < 12u; i++, cell += CELL_SIZE) {
        unsigned col = i % 6u, top = i < 6u;
        int32_t x0 = gr[0] + (int)(col * (unsigned)gr[2] / 6u);
        int32_t x1 = gr[0] + (int)((col + 1u) * (unsigned)gr[2] / 6u);
        int32_t to[4] = {x0, gr[1] + (top ? gr[3] / 2 : 0), x1 - x0, gr[3] / 2};
        (*(rect_fn *)(*(uint8_t **)cell + W_SET_RECT))(cell, to);
        int semi = (int)nm[col] - root;
        fw_cell_note(cell, top ? (60 + semi) : (semi == 12 ? 12 : 48 + semi));
        cell[CELL_NUMBER] = 0;
    }
    strip_hide(g, 0);
}

/* stock gives the rack its scale grid (its message 0x63 sets the kind again on every way in): the slots instead */
static void rack_grid(struct keystrip *k, uint8_t *view)
{
    if (lotar_keys(k, view)) {
        lotar_grid(k, view);
        return;
    }
    uint8_t *g = view + GRID_SLICES, *cell = g + CELL_FIRST;
    if (!rack_keys(k, view))
        return;
    if (view[VIEW_SLICES] && *(int32_t *)(g + GRID_COUNT) == (int)RACK_SLOTS && !cell[CELL_NUMBER]
        && *(int32_t *)(cell + CELL_SIZE + CELL_NOTE) == rack_note(1))
        return;
    view[VIEW_SLICES] = 1;
    fw_keys_show(view);
    *(int32_t *)(g + GRID_COUNT) = (int)RACK_SLOTS;
    fw_layout(g, rack_note(0));
    ((void (*)(uint8_t *, const char *))FN(0x080a3dec))(view + 0x2cc4u, "DRUM");    /* stock's text here: SLICE */
    const int32_t *gr = (const int32_t *)(g + 4);
    for (unsigned i = 0; i < RACK_SLOTS; i++, cell += CELL_SIZE) {
        int32_t to[4] = {gr[0] + (int)(i & 3u) * gr[2] / 4, gr[1] + (i < 4u ? gr[3] / 2 : 0), gr[2] / 4, gr[3] / 2};
        (*(rect_fn *)(*(uint8_t **)cell + W_SET_RECT))(cell, to);
        fw_cell_note(cell, rack_note(i));
        cell[CELL_NUMBER] = 0;                    /* stock's slice number: the note - 35 */
    }
    strip_hide(g, 0);
}

static void build(struct keystrip *k, uint8_t *view)
{
    k->view = view;
    for (int i = 0; i < KS_BUTTONS; i++)
        k->tap[i].down = k->tap[i].last = 0;
    for (int i = 0; i < 4; i++)
        k->acc[i] = 0;
    for (int r = 0; r < ARP_ROWS; r++)
        k->arp[r] = rows[r].def;
    k->kind = KS_CLOSED;
    k->top = k->sel = 0;
    k->arp_on = k->latch = 0;
    k->latch_rate = 0;                            /* 1/4 */
    k->arp_cell = 0;
    k->close = 0;
    k->pick = KS_NO_PICK;
    k->mode = KS_MAIN;
    k->param = KS_P_ARP;
    k->number = KS_P_GTE;
    k->info = 0;
    k->info_number = KS_P_RATCH;
    k->chord_on = k->inv = k->voicing = 0;
    k->scale_now = 0;
    k->ro_until = 0;
    edit_build(k, view);                          /* 2b: before the strip, which stays last in the list */
    strip_buttons(view, k->btn, KS_BUTTONS, KS_ID, names);   /* at the end of the list: stock's pop-ups cover them */
    strip_place(k->btn, KS_BUTTONS, 0, 0);
    strip_box_at(view, k->box, blank, KS_SHOWN, KS_ROW_ID,
                 (struct rect){(PAGE_W - BOX_W) / 2, STRIP_H + (PAGE_H - STRIP_H - BOX_H) / 2, BOX_W, BOX_H}, COL_W);
    *(int32_t *)(k->box + W_ID) = KS_BOX_ID;
    strip_buttons(view, &k->val, 1, KS_VAL_ID, blank);
    strip_rect(k->val, (struct rect){(PAGE_W - VAL_W) / 2, STRIP_H + (PAGE_H - STRIP_H - VAL_H) / 2, VAL_W, VAL_H});
    (*(layer_fn *)(*(uint8_t **)k->val + W_BG_LAYER))(k->val, 1);   /* 0n.3: drawn in the pass the keys fill in */
    strip_hide(k->val, 1);
    strip_front(view, k->val);
    k->magic = KS_MAGIC;
    lights(k);
}

/* stock's own pop-ups on the Keys screen: the pad overlay (the top-left grid icon or SEQ: pads 1 .. 16 and the SEQ
   mode button, the Blackbox 3 Keys page), the root list and the scale list. Our box is at the front, so it closes
   when one of these opens rather than drawing over it. */
static int stock_popup(const uint8_t *view)
{
    if (piano(view))
        return !view[PV_PADS + W_HIDDEN];
    return !view[KV_PADS + W_HIDDEN] || !view[KV_ROOTS + W_HIDDEN] || !view[KV_SCALES + W_HIDDEN];
}

/* KEYS swaps the piano (first) and the grid view: the one strip moves to the view on screen, settings kept */
static void move(struct keystrip *k, uint8_t *view)
{
    edit_close(k);                                /* the old view's keys put back first */
    close_box(k);
    edit_move(k, view);
    for (int i = 0; i < KS_BUTTONS; i++) {
        fw_remove(k->view, k->btn[i]);
        fw_add_child(view, k->btn[i]);            /* at the end of the list, as built */
        strip_hide(k->btn[i], 0);
    }
    fw_remove(k->view, k->box);
    fw_add_child(view, k->box);
    fw_to_front(view, k->box);
    fw_remove(k->view, k->val);
    fw_add_child(view, k->val);
    fw_to_front(view, k->val);
    k->view = view;
}

static void arp_load(struct keystrip *k, unsigned cell);
static void arp_save(struct keystrip *k, int row);
static void arp_publish(struct keystrip *k);
static void replace_deletes(struct keystrip *k);
static unsigned keys_cell(const uint8_t *view);

void ks_tick_b2(struct keystrip *k, uint8_t *view, uint32_t now)
{
    if (k->magic != KS_MAGIC)
        build(k, view);
    else if (k->view != view)
        move(k, view);
    uint8_t *bp = *(uint8_t **)(k->box + 0x2cu);
    if (bp != view || *(int32_t *)(k->box + W_ID) != KS_BOX_ID) {
        if (bp)
            fw_remove(bp, k->box);
        strip_box_at(view, k->box, blank, KS_SHOWN, KS_ROW_ID,
                     (struct rect){(PAGE_W - BOX_W) / 2, STRIP_H + (PAGE_H - STRIP_H - BOX_H) / 2, BOX_W, BOX_H}, COL_W);
        *(int32_t *)(k->box + W_ID) = KS_BOX_ID;
        k->kind = KS_CLOSED;
    }
    if (keys_cell(view) != k->arp_cell || now - k->seen > 150)
        arp_load(k, keys_cell(view));             /* SEQ 0n: another sequence on Keys, or the page back: its arp */
    k->seen = now;
    arp_publish(k);
    replace_deletes(k);
    shrink(view);
    rack_grid(k, view);
    if (k->close) {                               /* BACK: the box, else the arp strip */
        k->close = 0;
        if (k->editing)
            edit_close(k);                        /* 2b: BACK is the editor's Done */
        else if (k->kind != KS_CLOSED)
            close_box(k);
        else
            set_mode(k, KS_MAIN);
    }
    if (!piano(view)) {                           /* the scale the chord grid is named in */
        uint32_t ctx[2];
        unsigned v = 0;
        ctx[0] = 0;
        ctx[1] = KEYS_CELL;
        fw_param_get(APP, ctx, P_SCALE, &v);
        if (v != k->scale_now) {
            k->scale_now = (uint8_t)v;
            if (k->chord_on)
                redraw_grid(view);
        }
    }
    if (k->kind == KS_READOUT && (int32_t)(now - k->ro_until) >= 0)
        close_box(k);
    if (k->info) {                                /* INFO: its strip, Ratch's (or the last) number up; again: back */
        k->info = 0;
        if (k->editing) {
            /* 2b: not while the U Scale editor is open (Done or BACK first) */
        } else if (k->mode == KS_INFO_STRIP) {
            set_mode(k, KS_MAIN);
        } else {
            set_mode(k, KS_INFO_STRIP);
            open_number(k, k->info_number);
        }
    }
    if (stock_popup(view)) {                      /* stock's pad overlay / root / scale list came up */
        edit_close(k);
        close_box(k);
    }
    if (k->editing && root_now() != k->edit_root) {   /* the root turned: the squares named again */
        k->edit_root = (uint8_t)root_now();
        edit_show(k);
    }
    if (!k->val[W_HIDDEN]) {                      /* drawn again over the keys' own redraws: on the unit the piano */
        k->val[W_DIRTY] = 1;                      /* repaints its keys each frame, the black ones over the box (0l) */
        k->val[W_DIRTY_BG] = 1;
    }
    if (!k->box[W_HIDDEN])
        k->box[W_DIRTY] = 1;
    if (k->lit_shape != k->shape) {               /* the top-right knob stepped the shape */
        if (k->kind == KS_BOX_CHORDS) {
            k->sel = k->shape;
            fill(k);
        }
        lights(k);
    }
}

static void row_tapped(struct keystrip *k, int r)
{
    if (r >= count(k))
        return;
    if (k->kind == KS_BOX_CHORDS) {
        k->pick = (uint8_t)r;                     /* bank 1 hands it to chord.c */
        k->shape = (uint8_t)r;
    } else if (k->kind == KS_BOX_LATCH) {
        k->latch_rate = (uint8_t)r;
    } else {
        k->arp[row_of(k, k->param)] = (uint8_t)r;
        arp_save(k, row_of(k, k->param));
    }
    close_box(k);                                 /* picked, as Fold's */
}

static void released(struct keystrip *k, uint8_t *view, int b, int held)
{
    if (k->mode == KS_USER_STRIP) {               /* 2b: the U Scale editor's strip */
        if (b == KS_U_CLEAR)
            edit_set(k, 1);
        else if (b == KS_U_MAJOR)
            edit_set(k, USERSCALE_MAJOR);
        else if (b == KS_U_MINOR)
            edit_set(k, USERSCALE_MINOR);
        else
            edit_close(k);
        return;
    }
    if (k->mode == KS_INFO_STRIP) {
        if (b >= INFO_SHOWN)
            return;                               /* the blank two */
        if (k->kind != KS_CLOSED && k->param == b)
            close_box(k);
        else
            open_number(k, b);                    /* Ratch / Chance: a number */
        return;
    }
    if (k->mode == KS_ARP_STRIP) {
        if (b == KS_P_ARP && held)
            set_mode(k, KS_MAIN);                 /* ARP held again: back */
        else if (k->kind != KS_CLOSED && k->param == b)
            close_box(k);
        else if (b == KS_P_ARP)
            open_box(k, KS_BOX_ARP, b);           /* the types: a list */
        else
            open_number(k, b);                    /* GTE / OCT / SPD: a number */
        return;
    }
    switch (b) {
    case KS_ARP:
        if (held) {
            set_mode(k, KS_ARP_STRIP);
            open_box(k, KS_BOX_ARP, KS_P_ARP);
        } else {
            k->arp_on ^= 1;
            arp_save(k, -1);
        }
        break;
    case KS_LATCH:                                /* tap: on / off; long press: the rates' box (again: shut) */
        if (k->kind == KS_BOX_LATCH)
            close_box(k);
        else if (held)
            open_box(k, KS_BOX_LATCH, 0);
        else
            k->latch ^= 1;
        break;
    case KS_USCALE:                               /* 2b: tap or long press, the User scale's editor */
        close_box(k);
        edit_open(k);
        return;
    case KS_CHORDS:                               /* tap: chord mode on / off; long press: the shapes' box */
        if (k->kind == KS_BOX_CHORDS) {
            close_box(k);
        } else if (held) {
            open_box(k, KS_BOX_CHORDS, 0);
        } else {
            k->chord_on ^= 1;
            redraw_grid(view);
        }
        break;
    }
    lights(k);
}

int ks_msg_b2(struct keystrip *k, uint8_t *view, const uint16_t *msg, uint32_t now)
{
    if (k->magic != KS_MAGIC || k->view != view || (msg[0] != MSG_PRESS && msg[0] != MSG_RELEASE))
        return 0;
    unsigned id = msg[6];
    if (id >= KS_ID && id < KS_ID + KS_BUTTONS) {
        int b = (int)(id - KS_ID);
        if (msg[0] == MSG_PRESS)
            strip_down(&k->tap[b], now);
        else
            released(k, view, b, strip_long(&k->tap[b], now));
        return 1;
    }
    if (id == KS_VAL_ID) {
        if (msg[0] == MSG_RELEASE)
            close_box(k);                         /* the number tapped: done */
        return 1;
    }
    if (id >= KS_EDIT_ID && id <= KS_BAR_ID) {    /* 2b: a note square toggles (the root stays in); the bar: nothing */
        int n = (int)(id - KS_EDIT_ID);
        if (msg[0] == MSG_RELEASE && k->editing && n > 0 && n < KS_NOTES)
            edit_set(k, k->umask ^ (1u << n));
        return 1;
    }
    if (id >= KS_ROW_ID && id < KS_ROW_ID + KS_SHOWN) {
        if (msg[0] == MSG_RELEASE && k->kind != KS_CLOSED)
            row_tapped(k, k->top + (int)(id - KS_ROW_ID));
        return 1;
    }
    return 0;
}

/* knob 3 on the grid page: the next / previous scale, posted as stock's scale list posts it (the app sets it, the page
   refreshes on the cell's change) */
static void scale_step(uint8_t *view, int steps)
{
    uint32_t ctx[2], m[6];                        /* word by word: no memset (the cave) */
    unsigned v = 0, n = fw_param_count(P_SCALE);
    ctx[0] = 0;
    ctx[1] = KEYS_CELL;
    fw_param_get(APP, ctx, P_SCALE, &v);
    int s = (int)v + steps;
    s = s < 0 ? 0 : s > (int)n - 1 ? (int)n - 1 : s;
    if (s == (int)v)
        return;
    m[0] = MSG_EDIT;
    m[1] = TAG;
    m[2] = KEYS_CELL;
    m[3] = P_SCALE;
    m[4] = (uint32_t)s;
    m[5] = 0;
    fw_post(view, (const uint16_t *)m);
}

static int clamp(int v, int n)
{
    return v < 0 ? 0 : v > n - 1 ? n - 1 : v;
}

/* ---- SEQ 0n: the arp's settings are the sequence's (seqmod.h P_ARP_*, one per sequence in pattern A's store) ---- */
static const uint16_t arp_params[ARP_ROWS] = {[ARP_TYPE] = P_ARP_TYPE, [ARP_RATE] = P_ARP_SPD, [ARP_OCT] = P_ARP_OCT,
                                              [ARP_GATE] = P_ARP_GATE, [ARP_RATCH] = P_ARP_RATCH,
                                              [ARP_CHANCE] = P_ARP_CHANCE};
#define P_RATIO_N   0x166                          /* seqmod.c: the sequence's Ratio N:D */
#define P_RATIO_D   0x16b

static unsigned keys_cell(const uint8_t *view)
{
    return *(const uint16_t *)(view + (piano(view) ? PV_CELL : VIEW_CELL));
}

/* the arp as the Keys sequence has it, read when the Keys sequence changes (or the page comes back) */
static void arp_load(struct keystrip *k, unsigned cell)
{
    unsigned r = (cell >> 4) & 0xfu, c = cell & 0xfu;
    k->arp_cell = (uint16_t)cell;
    if ((cell & 0x1f00u) != 0x100u || r > 3 || c > 4)
        return;
    const uint8_t *store = SEQ_STORES + r * 0x370u + c * 0xb0u;
    k->arp_on = fw_setting(store, P_ARP_ON) == 1;
    for (int i = 0; i < ARP_ROWS; i++)
        if (arp_params[i]) {
            int v = fw_setting(store, arp_params[i]);
            k->arp[i] = (uint8_t)(v >= 0 && v < rows[i].count ? v : rows[i].def);
        }
    int n = fw_setting(store, P_RATIO_N), d = fw_setting(store, P_RATIO_D);  /* the arp's grid is the sequence's */
    k->arp[ARP_N] = (uint8_t)(n >= 1 && n <= 16 ? n - 1 : 0);
    k->arp[ARP_D] = (uint8_t)(d >= 1 && d <= 16 ? d - 1 : 0);
}

/* every Keys frame: the arp as the audio task's live keys play it (arp.c arp_live_*); its state is 0x2000 behind
   ours in master.c's block (KEYS_OFFSET 0x44110, ARP_OFFSET 0x46110) */
static void arp_publish(struct keystrip *k)
{
    arp_state_t *a = arp_state((uint8_t *)k - (0x56800u + 0x44110u));
    if (!a)
        return;
    a->live.n = (uint8_t)(k->arp[ARP_N] + 1u);
    a->live.d = (uint8_t)(k->arp[ARP_D] + 1u);
    a->live.arp[ARP_S_TYPE] = k->arp[ARP_TYPE];
    a->live.arp[ARP_S_SPD] = k->arp[ARP_RATE];
    a->live.arp[ARP_S_OCT] = k->arp[ARP_OCT];
    a->live.arp[ARP_S_GATE] = k->arp[ARP_GATE];
    a->live.arp[ARP_S_RATCH] = k->arp[ARP_RATCH];
    a->live.arp[ARP_S_CHANCE] = k->arp[ARP_CHANCE];
    a->live.arp[ARP_ON] = k->arp_on;              /* 0n.1: a pad's Keys too (saved only for a sequence) */
    a->live.keys_cell = (uint16_t)keys_cell(k->view);   /* 0n.3: replace touches only this sequence */
    if (!k->arp_on && k->latch) {                 /* 0n.2, Latch alone: the held keys replay together at its rate */
        a->live.n = a->live.d = 1;
        a->live.arp[ARP_S_TYPE] = T_CHORD_TYPE;
        a->live.arp[ARP_S_SPD] = latch_rates[k->latch_rate < LATCH_RATES ? k->latch_rate : 0];
        a->live.arp[ARP_S_OCT] = 0;
        a->live.arp[ARP_S_GATE] = 127;
        a->live.arp[ARP_S_RATCH] = 0;
        a->live.arp[ARP_S_CHANCE] = 10;
        a->live.arp[ARP_ON] = 1;
    }
}

/* SEQ 0n.3, replace while recording with the live arp: the old notes the audio task skipped (arp.c arp_replace) are
   deleted in the app as the piano roll deletes one (0xdb: cell + 8, note id + 0xc; FUN_08098110, from the cell's
   edit pattern). Only while that is the pattern the note came from (else the id could be another pattern's note). */
#define MSG_DEL_NOTE 0xdb
#define DELS_A_FRAME 8

static void replace_deletes(struct keystrip *k)
{
    arp_state_t *a = arp_state((uint8_t *)k - (0x56800u + 0x44110u));
    if (!a)
        return;
    volatile struct arp_live *L = &a->live;
    for (int n = 0; n < DELS_A_FRAME && L->del_r != L->del_w; n++) {
        __asm volatile("dmb" ::: "memory");
        volatile struct arp_del *d = &L->del[L->del_r & (ARP_DELS - 1)];
        unsigned cell = d->cell, r = (cell >> 4) & 0xfu, c = cell & 0xfu;
        if ((cell & 0x1f00u) == 0x100u && r <= 3 && c <= 4
            && (unsigned)(fw_setting(SEQ_STORES + r * 0x370u + c * 0xb0u, P_PATTERN) & 0xff) == d->pat) {
            uint32_t m[6];
            m[0] = MSG_DEL_NOTE;
            m[1] = TAG;
            m[2] = cell;
            m[3] = d->id;
            m[4] = m[5] = 0;
            fw_post(k->view, (const uint16_t *)m);
        }
        L->del_r = (uint8_t)(L->del_r + 1);
    }
}

/* one arp setting changed here: to the sequence (the app stores it in pattern A's store and tells the engine) */
static void arp_save(struct keystrip *k, int row)
{
    uint32_t m[6];                                /* word by word: no memset (the cave) */
    m[0] = MSG_EDIT;
    m[1] = TAG;
    m[2] = keys_cell(k->view);
    m[3] = row < 0 ? P_ARP_ON : arp_params[row];
    m[4] = row < 0 ? k->arp_on : k->arp[row];
    m[5] = 0;
    if (m[3] && (m[2] & 0x1f00u) == 0x100u)        /* a sequence's cell (not a pad's, nor none) */
        fw_post(k->view, (const uint16_t *)m);
}

/* the knobs: knob 3 a number (the scale on the main strip, GTE / OCT / SPD on the arp strip), knob 4 the arp types'
   list; every knob the chord while the chord box is open. 1 = ours; the rest go to stock (the root, the piano). */
int ks_note_b2(struct keystrip *k, uint8_t *view, const uint16_t *msg)
{
    if (k->magic != KS_MAGIC || k->view != view || msg[0] != MSG_KNOB)
        return 0;
    int knob = (int16_t)msg[6] & 3;
    int arp = k->mode == KS_ARP_STRIP && (knob == KNOB_NUMBER || knob == KNOB_LIST);
    int info = k->mode == KS_INFO_STRIP && knob == KNOB_NUMBER;
    int quiet = k->kind == KS_CLOSED || k->kind == KS_READOUT;
    int grid = k->mode == KS_MAIN && quiet && !piano(view) && !view[VIEW_SLICES];
    int scale = grid && knob == KNOB_NUMBER;
    int voice = grid && k->chord_on && (knob == KNOB_INV || knob == KNOB_VOICING);
    int boxed = k->kind == KS_BOX_CHORDS || k->kind == KS_BOX_LATCH;   /* a main-strip list up: every knob scrolls it */
    if (!arp && !info && !scale && !voice && !boxed)
        return 0;
    if (info && k->kind != KS_NUMBER)
        open_number(k, k->info_number);
    if (arp && knob == KNOB_NUMBER && k->kind != KS_NUMBER)
        open_number(k, k->number);                /* the last number up, before its counts are read */
    else if (arp && knob == KNOB_LIST && k->kind != KS_BOX_ARP)
        open_box(k, KS_BOX_ARP, KS_P_ARP);
    int per = COUNTS, r = 0;
    if (k->kind == KS_NUMBER) {
        r = row_of(k, k->param);
        if (rows[r].counts)
            per = rows[r].counts;
    }
    int acc = k->acc[knob] + (int16_t)msg[8], steps = acc / per;
    k->acc[knob] = (int16_t)(acc - steps * per);
    if (!steps)
        return 1;
    if (scale) {
        scale_step(view, steps);
        return 1;
    }
    if (voice) {                                  /* knob 1 the inversion, knob 2 row 4's voicing */
        uint8_t *v = knob == KNOB_INV ? &k->inv : &k->voicing;
        int c = clamp(*v + steps, knob == KNOB_INV ? 4 : 5);
        if (c == *v)
            k->acc[knob] = 0;
        *v = (uint8_t)c;
        readout(k, knob == KNOB_INV ? inv_names[c] : voicing_names[c]);
        if (knob == KNOB_VOICING)
            redraw_grid(view);                    /* the top row's tag */
        return 1;
    }
    if (k->kind == KS_NUMBER) {
        int v = clamp(k->arp[r] + steps, rows[r].count);
        if (v == k->arp[r])
            k->acc[knob] = 0;                     /* at an end: no backlog to unwind */
        if (v != k->arp[r]) {
            k->arp[r] = (uint8_t)v;
            arp_save(k, r);
        }
        show_number(k);
        return 1;
    }
    int s = clamp(k->sel + steps, count(k));
    if (s == k->sel)
        k->acc[knob] = 0;
    k->sel = (uint8_t)s;
    if (k->kind == KS_BOX_CHORDS) {
        if (k->shape != s) {
            k->pick = (uint8_t)s;                 /* chosen as it turns: the keys play it */
            k->shape = (uint8_t)s;
            lights(k);
        }
    } else if (k->kind == KS_BOX_LATCH) {
        k->latch_rate = (uint8_t)s;               /* taken as it turns */
    } else {
        if (k->arp[ARP_TYPE] != s) {
            k->arp[ARP_TYPE] = (uint8_t)s;        /* taken as it turns */
            arp_save(k, ARP_TYPE);
        }
    }
    fill(k);
    return 1;
}
