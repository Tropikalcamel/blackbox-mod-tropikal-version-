/*
 * The GEN page, Rhythm tab (bank 2; the hooks are pianostrip.c's). Roi's layout (mock gen-tab1-v5), y up, 320 x 220:
 *   header:  Coupling button | DYN fader
 *   grid:    D / T / C lanes, one cell per step (Dum teal, Tak blue, Clap orange); low = chance below 100, dots = repeats
 *   info:    meter, grouping, length
 *   rows:    Dum Dens / Sprd / Rot / Drive; Tak Dens / Sprd / Rot / Life; Clap / Grid / Grouping / N:D
 *            the four knobs move the outlined row; a tap on a row picks it
 *   tabs:    RHY | PIT | PIT2 | SETUP (only RHY in build 1)
 * The engine (gen_engine.c) runs on the GUI stack (~1.8 KB with its output) only when a value changed; the grid keeps a
 * 192-byte summary. Bank 2 only: calls stock and bank 2, never the cave.
 */
#include <stdint.h>

#define STRIP_B2
#include "strip.h"
#include "genrep.h"
#include "gen.h"
#include "gen_engine.h"
#include "gen_pitch.h"
#include "genpage.h"
#include "mutui.h"
#include "scales.h"

#pragma GCC optimize("Os", "no-tree-loop-distribute-patterns")

#define FN(addr) ((addr) | 1u)
typedef void (*fill_fn)(const int32_t *rect, int colour, void *canvas);
typedef void (*text_fn)(const char *s, const int32_t *rect, int colour, void *canvas);
typedef void (*ctor_fn)(void *w);
typedef void (*child_fn)(void *view, void *w);
typedef uint8_t *(*cell_fn)(uint8_t *app, const void *ref, unsigned layer);
typedef uint32_t (*cell_param_fn)(const uint8_t *cell, unsigned param);
#define fw_fill       ((fill_fn)FN(0x0808ea22))
#define fw_text_small ((text_fn)FN(0x0808f23c))
#define fw_text_big   ((text_fn)FN(0x0808ee54))
#define fw_widget     ((ctor_fn)FN(0x080aec08))
#define fw_add_child  ((child_fn)FN(0x080aec44))
#define fw_cell       ((cell_fn)FN(0x08097ce8))
#define fw_cell_param ((cell_param_fn)FN(0x08093e9c))
typedef void (*list_fn)(void *list, void *event);
typedef void (*list_del_fn)(void *list, uint32_t id);
typedef void (*eng_add_fn)(uint8_t *engine, uint32_t seq, const void *event, uint32_t zero, unsigned layer);
typedef void (*eng_del_fn)(uint8_t *engine, uint32_t seq, uint32_t id, unsigned layer);
typedef void (*post_fn)(uint8_t *queue, const void *msg);
#define fw_list_insert ((list_fn)FN(0x08063b28))         /* stock's add-note (0x08097f1c) inserts with this ... */
#define fw_list_remove ((list_del_fn)FN(0x08063c08))
#define fw_eng_add     ((eng_add_fn)FN(0x0804c798))      /* ... then tells the engine */
#define fw_eng_del     ((eng_del_fn)FN(0x0804c7e8))
#define fw_app_post    ((post_fn)FN(0x080b5758))
#define ENGINE         ((uint8_t *)0x2400a9c0u)
typedef void (*store_set_fn)(void *store, int param, int value);
typedef void (*send_fn)(void *engine, uint32_t cell, int param, int value, int zero, unsigned layer);
#define fw_store_set   ((store_set_fn)FN(0x08093ecc))
#define fw_send        ((send_fn)FN(0x0804c59c))         /* app -> engine: one param of one cell layer */
#define P_RFMT         0x192                     /* pattern A's store: 1 = the ratio is per pattern (seqmod.c) */

#define APP           ((uint8_t *)0x24020088u)
#define VIEW_SEQ      0xb490                     /* the shown sequence: struct ref (ratchetui2.c) */
#define P_LAYER       0xc0                       /* the pattern being edited */
#define P_STEPS       0x86                       /* Step Count */
#define P_RATIO_N     0x166
#define P_RATIO_D     0x16b
#define P_SEQ_MODE    0xb7                       /* layer 0: 0 PADS, 1 KEYS, 2 MIDI */

#define MAGIC         0x47504731u                /* "GPG1" */
#define SEEN_MS       150
#define MSG_KNOB      0x32
#define COUNTS        400                        /* encoder counts a detent (as stock's integer knobs) */

#define W_CHILD       0x18
#define W_NEXT        0x20
#define GUI_PTR       (*(uint8_t *const volatile *)0x24002e6cu)
#define GUI_HOLDER    0x280

/* Blue LCD: 20 yellow (Tak), 1 navy bar, 2 dark ground, 3 white, 4 orange, 5 blue, 9 dim, 16 cell ground, 23 teal, 26 mid blue */
enum { C_BAR = 1, C_BG = 2, C_TEXT = 3, C_ORANGE = 4, C_BLUE = 5, C_DIM = 9, C_CELL = 16, C_TEAL = 23, C_TRACK = 26, C_YELLOW = 20, C_OFF = 14 };

#define TAB_H     20                                         /* small text: the room goes to the faders */
#define ROW_H     35
#define ROW_Y(r)  (TAB_H + 1 + (2 - (r)) * (ROW_H + 1))    /* row 0 on top */
#define INFO_Y    131
#define LANE_H    14
#define LANE_Y(l) (176 - (l) * 17)                           /* D, T, C */
#define GRID_X    16
#define GRID_W    300
#define HEAD_Y    196
#define HEAD_H    22
#define CPL_W     80
#define SCALES_AT (0x56800u + 0x49c10u)                         /* scales.h SCALES_OFFSET: magic, user, spare, e[106][0x1c] */
#define SCALE_N   106
#define POP_W     216                                        /* the pop-ups (Coupling, Grouping): centred, a title, */
#define POP_X     ((320 - POP_W) / 2)                        /* one row a choice, a help line under them */
#define POP_ROW   16
#define POP_H(n)  (((n) + 3) * POP_ROW)
#define POP_BOT(n) (110 - POP_H(n) / 2)
#define POP_Y(n, i) (POP_BOT(n) + POP_H(n) - (i + 2) * POP_ROW - 4)   /* row i's bottom (title on top) */
enum { POP_NONE, POP_CPL, POP_GRP, POP_ND };
enum { FLASH_NONE, FLASH_SCALE, FLASH_ROOT, FLASH_BAKE, FLASH_PADS };
#define GEN_LEFT_OPEN 2                                      /* bit 1 of gen_knobs.used: the roll was left with this GEN page up */
#define FLASH_MS  1500                                       /* as stock's one-line setting box: up while it turns */

static const char *const cpl_names[GEN_CPL_COUNT] = {
    "Interlock", "Independ", "GhostRply", "Gap Fill", "UnisonCad", "Cadence", "Call&Answ"};
static const char *const cpl_long[GEN_CPL_COUNT] = {
    "Interlock", "Independent", "Ghost reply", "Gap fill", "Unison cadence", "Cadence", "Call & Answer"};
static const char *const cpl_help[GEN_CPL_COUNT] = {
    "Tak never plays on a Dum hit", "Dum and Tak ignore each other", "Tak ghosts reply to Dum",
    "Tak fills the gaps in Dum", "Both hit on the cell heads", "Tak leans to the phrase ends",
    "Tak answers in the gaps after Dum"};
static const char *const grp_names[3] = {"Default", "Alt 1", "Alt 2"};
static const char *const row_names[3][4] = {
    {"DUM DENS", "DUM SPRD", "DUM ROT", "DUM DRIVE"},
    {"TAK DENS", "TAK SPRD", "TAK ROT", "TAK LIFE"},
    {"CLAP", "GRID", "GROUPING", "N : D"}};
static const uint8_t lane_colour[3] = {C_TEAL, C_YELLOW, C_ORANGE};
static const char lane_letter[3][2] = {"D", "T", "C"};

/* ---- drawing ---- */

static void box(int x, int y, int w, int h, int c, void *cv)
{
    int32_t r[4] = {x, y, w, h};
    if (w > 0 && h > 0)
        fw_fill(r, c, cv);
}

static void frame(int x, int y, int w, int h, int c, void *cv)
{
    box(x, y, w, 2, c, cv);
    box(x, y + h - 2, w, 2, c, cv);
    box(x, y, 2, h, c, cv);
    box(x + w - 2, y, 2, h, c, cv);
}

static int len(const char *s)
{
    int n = 0;
    while (s[n])
        n++;
    return n;
}

static void small(const char *s, int x, int y, int c, void *cv)       /* left at x */
{
    int32_t r[4] = {x, y, len(s) * 6, 8};
    fw_text_small(s, r, c, cv);
}

static void small_r(const char *s, int right, int y, int c, void *cv)  /* right at right */
{
    small(s, right - len(s) * 6, y, c, cv);
}

static void big(const char *s, int cx, int y, int c, void *cv)
{
    int n = len(s) * 12;
    int32_t r[4] = {cx - n / 2, y, n, 16};
    fw_text_big(s, r, c, cv);
}

static char *num(char *p, int v)
{
    char t[12];
    int n = 0;
    unsigned u = v < 0 ? (unsigned)-v : (unsigned)v;
    if (v < 0)
        *p++ = '-';
    do { t[n++] = (char)('0' + u % 10u); u /= 10u; } while (u);
    while (n)
        *p++ = t[--n];
    *p = 0;
    return p;
}

/* option k's cells as "3+3+2" into t; 0 = no such option for this meter */
static int grp_label(int meter, int k, char *t)
{
    uint8_t c[8];
    int n = gen_group_cells((uint8_t)meter, k, c);
    char *p = t;
    for (int i = 0; i < n; i++) {
        if (i)
            *p++ = '+';
        p = num(p, c[i]);
    }
    *p = 0;
    return n;
}

static int grp_count(int meter)
{
    char t[24];
    return 1 + (grp_label(meter, 1, t) > 0) + (grp_label(meter, 2, t) > 0);
}

/* ---- the knobs: value, range, how it reads ---- */

static int16_t *slot(struct gen_knobs *g, int row, int col, int *lo, int *hi, int *step)
{
    *lo = 0;
    *hi = 1000;
    *step = 10;
    if (row < 2) {
        struct gen_rhy *l = row ? &g->tak : &g->dum;
        if (col == 2) {
            *lo = -32;
            *hi = 32;
            *step = 1;
            return &l->rotation;
        }
        return (int16_t *)(col == 0 ? &l->density : col == 1 ? &l->spread : &l->perf);
    }
    return (int16_t *)(col == 0 ? &g->clap_macro : &g->grid);
}

static int value_of(struct gen_knobs *g, int row, int col, int *lo, int *hi)
{
    int step;
    if (row == 2 && col >= 2) {
        *lo = 0;
        *hi = 2;
        return col == 2 ? g->grouping : 0;
    }
    int16_t *v = slot(g, row, col, lo, hi, &step);
    return *lo < 0 ? *v : *(uint16_t *)v;
}

enum { SK_NOTE, SK_SEED, SK_PAD };                    /* SETUP row kinds: 1 pad: notes, seeds. 4 pads: pads, notes, seeds */
static int su_kind(int padm, int row)
{
    return !padm ? (row ? SK_SEED : SK_NOTE) : row == 0 ? SK_PAD : row == 1 ? SK_NOTE : SK_SEED;
}
static void output_tap(struct gen_page *pg, struct gen_pset *ps);
static struct gen_pset *pset_of(const struct gen_page *pg);
static void pit_turn(struct gen_page *pg, int col, int steps);                 /* the PIT and PIT2 tabs (below draw_setup) */
static void pit_fader(struct gen_page *pg, int row, int col, int x);
static void pit_tap(struct gen_page *pg, struct gen_knobs *g, int row, int col);

static void knob_turn(struct gen_page *pg, struct gen_knobs *g, int col, int steps)
{
    int lo, hi, step, row = pg->row;
    if (row == 3) {                                     /* the top row: Coupling, DYN, Scale, Root */
        int v;
        if (col == 0) {
            v = g->coupling + steps;
            g->coupling = (uint8_t)(v < 0 ? 0 : v >= GEN_CPL_COUNT ? GEN_CPL_COUNT - 1 : v);
        } else if (col == 1) {
            v = g->dyn + steps * 5;
            g->dyn = (uint8_t)(v < 0 ? 0 : v > 100 ? 100 : v);
        } else if (col == 2) {
            v = g->scale + steps;
            g->scale = (uint8_t)(v < 0 ? 0 : v >= SCALE_N ? SCALE_N - 1 : v);
            pg->flash = FLASH_SCALE;
            pg->flash_ms = strip_now();
        } else {
            g->root = (uint8_t)(((g->root + steps) % 12 + 12) % 12);
            pg->flash = FLASH_ROOT;
            pg->flash_ms = strip_now();
        }
        pg->stale = pg->dirty = 1;
        return;
    }
    if (pg->tab == 1 || pg->tab == 2) {
        pit_turn(pg, col, steps);
        return;
    }
    if (pg->tab == 3) {                                 /* SETUP: row 0 the three notes, row 1 the two seeds */
        uint8_t *nv[3] = {&g->dum_note, &g->tak_note, &g->clp_note};
        struct gen_pset *ps = pset_of(pg);
        int padm = ps && (ps->flags & GEN_PSET_PADS), kind = su_kind(padm, row);
        if (kind == SK_PAD) {
            int v = (int)GEN_PSET_PAD(ps, col) + steps;
            GEN_PSET_PAD_SET(ps, col, v < 0 ? 0 : v > 15 ? 15 : v);
        } else if (kind == SK_SEED && col == 2) {
            if (ps && steps)
                output_tap(pg, ps);
        } else if (kind == SK_NOTE && col < 3) {
            uint8_t *np = nv[col];
            int v = *np + steps;
            *np = (uint8_t)(v < 0 ? 0 : v > 127 ? 127 : v);
        } else if (kind == SK_SEED && col < 2) {
            struct gen_rhy *l = col ? &g->tak : &g->dum;
            l->seed += (uint32_t)steps;
            pg->stale = 1;
        }
        pg->dirty = 1;
        return;
    }
    if (row == 2 && col == 3)
        return;                                         /* N:D comes from the sequence (Ratio, Step Count) */
    if (row == 2 && col == 2) {
        int v = g->grouping + steps, hi = grp_count(pg->meter) - 1;
        g->grouping = (uint8_t)(v < 0 ? 0 : v > hi ? hi : v);
    } else {
        int16_t *p = slot(g, row, col, &lo, &hi, &step);
        int v = (lo < 0 ? *p : *(uint16_t *)p) + steps * step;
        v = v < lo ? lo : v > hi ? hi : v;
        *p = (int16_t)v;
    }
    pg->stale = pg->dirty = 1;
}

static void draw_row(struct gen_page *pg, struct gen_knobs *g, int row, void *cv)
{
    int y = ROW_Y(row);
    int c = row == 0 ? C_TEAL : row == 1 ? C_YELLOW : C_TEXT;
    for (int col = 0; col < 4; col++) {
        int x = col * 80, lo, hi;
        char t[16];
        if (row == 2 && col >= 2) {                     /* the two buttons */
            box(x + 4, y + 3, 72, ROW_H - 6, C_BAR, cv);
            small(row_names[2][col], x + 40 - len(row_names[2][col]) * 3, y + 19, C_TEXT, cv);
            if (col == 2) {
                grp_label(pg->meter, g->grouping, t);
                small(t, x + 40 - len(t) * 3, y + 5, C_TEXT, cv);
            } else {
                char *p = num(t, pg->ratio_n);
                *p++ = ' ';
                *p++ = ':';
                *p++ = ' ';
                num(p, pg->ratio_d);
                small(t, x + 40 - len(t) * 3, y + 5, C_TEXT, cv);
            }
            continue;
        }
        int v = value_of(g, row, col, &lo, &hi);
        int lc = row == 2 && col == 0 ? C_ORANGE : c;
        small(row_names[row][col], x + 4, y + 22, lc, cv);
        num(t, lo < 0 ? v : (v + 5) / 10);
        small_r(t, x + 76, y + 22, C_TEXT, cv);
        int tx = x + 4, tw = 68, at = tx + (v - lo) * tw / (hi - lo);
        box(tx, y + 9, tw, 3, C_TRACK, cv);
        int from = lo < 0 ? tx + tw / 2 : tx;           /* Rot fills from its middle (0) */
        box(at < from ? at : from, y + 9, at < from ? from - at : at - from, 3, lc, cv);
        box(at - 2, y + 3, 4, 15, C_TEXT, cv);
    }
    if (row == pg->row)
        frame(0, y, 320, ROW_H, C_ORANGE, cv);
}

static void centre(const char *s, int y, int c, void *cv)
{
    small(s, POP_X + POP_W / 2 - len(s) * 3, y, c, cv);
}

static void draw_nd(struct gen_page *pg, void *cv)
{
    char t[24], *p;
    int bot = POP_BOT(3), h = POP_H(3);                 /* title, N, D, Length, help (mock gen-popup-nd-v2) */
    box(POP_X - 2, bot - 2, POP_W + 4, h + 4, C_BLUE, cv);
    box(POP_X, bot, POP_W, h, C_BAR, cv);
    centre("RATIO N : D", bot + h - 14, C_TEXT, cv);
    p = t;
    for (const char *s = "N   "; *s; s++)
        *p++ = *s;
    num(p, pg->ratio_n);
    centre(t, POP_Y(3, 0), C_TEXT, cv);
    p = t;
    for (const char *s = "D   "; *s; s++)
        *p++ = *s;
    num(p, pg->ratio_d);
    centre(t, POP_Y(3, 1), C_TEXT, cv);
    p = t;
    for (const char *s = "Length "; *s; s++)
        *p++ = *s;
    p = num(p, pg->len);
    for (const char *s = "  (locked)"; *s; s++)
        *p++ = *s;
    *p = 0;
    centre(t, POP_Y(3, 2), C_DIM, cv);
    centre("knob 1 N, knob 2 D, live", bot + 6, C_TEXT, cv);
}

static void draw_popup(struct gen_page *pg, struct gen_knobs *g, void *cv)
{
    int cpl = pg->popup == POP_CPL, n = cpl ? GEN_CPL_COUNT : grp_count(pg->meter), cur = cpl ? g->coupling : g->grouping;
    int bot = POP_BOT(n), h = POP_H(n);
    char t[40];
    box(POP_X - 2, bot - 2, POP_W + 4, h + 4, C_BLUE, cv);   /* a 2 px light-blue frame, as the mock */
    box(POP_X, bot, POP_W, h, C_BAR, cv);
    if (cpl) {
        centre("COUPLING", bot + h - 14, C_TEXT, cv);
    } else {
        char *p = t;
        for (const char *s = "GROUPING ("; *s; s++)
            *p++ = *s;
        p = num(p, pg->meter);
        *p++ = '/';
        p = num(p, pg->meter);
        *p++ = ')';
        *p = 0;
        centre(t, bot + h - 14, C_TEXT, cv);
    }
    for (int i = 0; i < n; i++) {
        int y = POP_Y(n, i);
        if (i == cur)
            box(POP_X + 4, y - 3, POP_W - 8, POP_ROW - 2, C_BLUE, cv);
        if (cpl) {
            centre(cpl_long[i], y, C_TEXT, cv);
        } else {
            char *p = t;
            for (const char *s = grp_names[i]; *s; s++)
                *p++ = *s;
            while (p - t < 9)
                *p++ = ' ';
            grp_label(pg->meter, i, p);
            centre(t, y, C_TEXT, cv);
        }
    }
    centre(cpl ? cpl_help[cur < GEN_CPL_COUNT ? cur : 0] : "knob 2 picks, BACK closes", bot + 6, C_TEXT, cv);
}

static const char root_names[12][3] = {"A", "A#", "B", "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#"};  /* stock: 0 = A */

/* a slot's 4-letter tag from the scale table (scales2.c builds it in SDRAM; "----" before it is built) */
static void scale_tag(const struct gen_page *pg, const struct gen_knobs *g, char *t)
{
    const uint8_t *mem = (const uint8_t *)pg - GEN_PAGE_OFFSET;
    const uint32_t *magic = (const uint32_t *)(const void *)(mem + SCALES_AT);
    const uint8_t *e = mem + SCALES_AT + 8 + g->scale * 0x1c + 0x14;
    int i = 0;
    if (*magic == 0x314c4353u)
        for (; i < 4 && e[i] >= ' '; i++)
            t[i] = (char)e[i];
    if (!i)
        for (; i < 4; i++)
            t[i] = '-';
    t[i] = 0;
}

static void draw_head(struct gen_page *pg, struct gen_knobs *g, void *cv)
{
    int y = HEAD_Y;
    char t[8];
    box(4, y + 2, 72, HEAD_H - 4, C_BAR, cv);                      /* Coupling: its pop-up */
    small(cpl_names[g->coupling < GEN_CPL_COUNT ? g->coupling : 0], 40 - len(cpl_names[g->coupling < GEN_CPL_COUNT ? g->coupling : 0]) * 3, y + 7, C_TEXT, cv);
    small("DYN", 84, y + 12, C_TEXT, cv);                          /* DYN: a fader as the rows', smaller */
    num(t, g->dyn);
    small_r(t, 156, y + 12, C_TEXT, cv);
    int tx = 84, tw = 72, at = tx + g->dyn * tw / 100;
    box(tx, y + 5, tw, 2, C_TRACK, cv);
    box(tx, y + 5, at - tx, 2, C_BLUE, cv);
    box(at - 1, y + 2, 3, 8, C_TEXT, cv);
    box(164, y + 2, 72, HEAD_H - 4, C_BAR, cv);                    /* SCALE */
    small("SCALE", 172, y + 7, C_DIM, cv);
    scale_tag(pg, g, t);
    small_r(t, 228, y + 7, C_TEXT, cv);
    box(244, y + 2, 72, HEAD_H - 4, C_BAR, cv);                    /* ROOT */
    small("ROOT", 252, y + 7, C_DIM, cv);
    small_r(root_names[g->root % 12], 308, y + 7, C_TEXT, cv);
    if (pg->row == 3)
        frame(0, y, 320, HEAD_H, C_ORANGE, cv);
}


/* ---- SETUP tab (Roi's mock gen-tab4-setup-v3): Bake to / Mode, the three note rows, seeds, BAKE, Reseed all ---- */

#define SU_BTN_Y   166
#define SU_BTN_H   24
#define SU_INFO_Y  153
#define SU_NOTE_Y  114                                       /* row 0: DUM / TAK / CLP NOTE */
#define SU_SEED_Y  78                                        /* row 1: DUM / TAK SEED */
#define SU_BIG_Y   24
#define SU_BIG_H   50

static void note_name(int n, char *t)
{
    static const char nm[12][3] = {"C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B"};
    for (const char *s = nm[n % 12]; *s; s++)
        *t++ = *s;
    num(t, n / 12 - 1);                                      /* 36 = C2, as the mock */
}

static void slider(int x, int y, const char *lab, const char *val, int v, int hi, int c, void *cv)
{
    int tx = x + 4, tw = 68, at = tx + v * tw / hi;
    small(lab, x + 4, y + 22, c, cv);
    small_r(val, x + 76, y + 22, C_TEXT, cv);
    box(tx, y + 9, tw, 3, C_TRACK, cv);
    box(tx, y + 9, at - tx, 3, c, cv);
    box(at - 2, y + 3, 4, 15, C_TEXT, cv);
}

static void button2(int x, int y, int w, int h, const char *a, const char *b, void *cv)
{
    box(x, y, w, h, C_BAR, cv);
    small(a, x + w / 2 - len(a) * 3, y + h / 2 + 1, C_TEXT, cv);
    small(b, x + w / 2 - len(b) * 3, y + h / 2 - 9, C_TEXT, cv);
}

static void live_button(int x, int y, int w, int h, int on, void *cv)    /* GEN 1e: the LIVE toggle, the 4th slot of the note row */
{
    box(x, y, w, h, on ? C_BLUE : C_BAR, cv);
    small("LIVE", x + w / 2 - 12, y + h / 2 + 1, on ? C_BG : C_TEXT, cv);
    small(on ? "On" : "Off", x + w / 2 - (on ? 6 : 9), y + h / 2 - 9, on ? C_BG : C_TEXT, cv);
}

static int bake_pat(const struct gen_page *pg)
{
    return pg->bake_to <= 3 ? pg->bake_to : pg->layer;
}

static struct gen_pset *pset_of(const struct gen_page *pg);

static int su_padm(const struct gen_page *pg)
{
    const struct gen_pset *ps = pset_of(pg);
    return ps && (ps->flags & GEN_PSET_PADS);
}
/* rows (y up): row r of the SETUP tab is at SU_NOTE_Y - r x 36; the 4-pads layout has three and a short BAKE row */
static int su_big_y(const struct gen_page *pg) { return su_padm(pg) ? 22 : SU_BIG_Y; }
static int su_big_h(const struct gen_page *pg) { return su_padm(pg) ? 18 : SU_BIG_H; }
static int su_hit(const struct gen_page *pg, int y)      /* the row at y, or -1 */
{
    int n = su_padm(pg) ? 3 : 2;
    for (int r = 0; r < n; r++)
        if (y >= SU_NOTE_Y - r * (ROW_H + 1) && y < SU_NOTE_Y - r * (ROW_H + 1) + ROW_H + 1)
            return r;
    return -1;
}

static void pads_toggle(struct gen_pset *ps)         /* PADS output on / off; the first time the engines get pads 1 .. 4 */
{
    ps->flags ^= GEN_PSET_PADS;
    if ((ps->flags & GEN_PSET_PADS) && !ps->pad[0] && !(ps->pad[1] & 15u)) {
        for (int e = 0; e < 4; e++)
            GEN_PSET_PAD_SET(ps, e, e);
    }
}

static void output_tap(struct gen_page *pg, struct gen_pset *ps)
{
    pads_toggle(ps);
    pg->flash = (ps->flags & GEN_PSET_PADS) && pg->seq_mode ? FLASH_PADS : FLASH_NONE;
    pg->flash_ms = strip_now();
}

static void draw_setup(struct gen_page *pg, struct gen_knobs *g, void *cv)
{
    static const struct gen_pset zero_ps = {.flags = 0};
    struct gen_pset *ps = pset_of(pg);
    if (!ps)
        ps = (struct gen_pset *)&zero_ps;
    int padm = (ps->flags & GEN_PSET_PADS) != 0;
    char t[40], *p;
    int nd = 0, nt = 0, nc = 0, len_ = pg->len ? pg->len : 16;
    for (int s = 0; s < len_ && s < GEN_STEPS; s++) {
        nd += pg->lane[0][s] & GP_HIT;
        nt += pg->lane[1][s] & GP_HIT;
        nc += pg->lane[2][s] & GP_HIT;
    }
    p = t;
    for (const char *s = "Pattern "; *s; s++)
        *p++ = *s;
    *p++ = (char)('A' + bake_pat(pg));
    *p = 0;
    button2(4, SU_BTN_Y, 152, SU_BTN_H, "Bake to", t, cv);
    button2(164, SU_BTN_Y, 152, SU_BTN_H, "Mode", pg->bake_mode ? "Merge" : "Replace", cv);
    p = num(t, nd);
    for (const char *s = " Dum "; *s; s++)
        *p++ = *s;
    p = num(p, nt);
    for (const char *s = " Tak "; *s; s++)
        *p++ = *s;
    p = num(p, nc);
    for (const char *s = " Clap -> "; *s; s++)
        *p++ = *s;
    p = num(p, len_);
    for (const char *s = " steps"; *s; s++)
        *p++ = *s;
    *p = 0;
    small(t, 8, SU_INFO_Y, C_TEXT, cv);
    int by = su_big_y(pg), bh = su_big_h(pg);
    for (int r = 0; r < (padm ? 3 : 2); r++) {
        int y = SU_NOTE_Y - r * (ROW_H + 1), kind = su_kind(padm, r);
        if (kind == SK_PAD) {                           /* PADS output: each engine's pad (engines may share one) */
            static const char *const pl[3] = {"DUM PAD", "TAK PAD", "CLP PAD"};
            static const uint8_t pc_[3] = {C_TEAL, C_YELLOW, C_ORANGE};
            for (int i = 0; i < 3; i++) {
                int pd = (int)GEN_PSET_PAD(ps, i);
                num(t, pd + 1);
                slider(i * 80, y, pl[i], t, pd, 15, pc_[i], cv);
            }
        } else if (kind == SK_NOTE) {                   /* the note a hit plays (a Slicer pad: its slice) */
            const uint8_t *nv4[3] = {&g->dum_note, &g->tak_note, &g->clp_note};
            for (int i = 0; i < 3; i++) {
                static const char *const nl4[3] = {"DUM NOTE", "TAK NOTE", "CLP NOTE"};
                static const uint8_t nc4[3] = {C_TEAL, C_YELLOW, C_ORANGE};
                note_name(*nv4[i], t);
                slider(i * 80, y, nl4[i], t, *nv4[i], 127, nc4[i], cv);
            }
            live_button(244, y + 4, 72, 28, (g->used & GEN_LIVE) != 0, cv);
        } else {
            num(t, (int)(g->dum.seed % 1000u));
            slider(0, y, "DUM SEED", t, (int)(g->dum.seed % 1000u), 999, C_TEAL, cv);
            num(t, (int)(g->tak.seed % 1000u));
            slider(80, y, "TAK SEED", t, (int)(g->tak.seed % 1000u), 999, C_YELLOW, cv);
            if (padm && pg->seq_mode) {                 /* stock takes the pad from the note only in PADS mode (0x0805cf1a) */
                box(164, y + 4, 72, 28, C_ORANGE, cv);
                small("3 pads", 182, y + 19, C_BG, cv);
                small("needs PADS", 170, y + 9, C_BG, cv);
            } else {
                button2(164, y + 4, 72, 28, "OUTPUT", padm ? "3 pads" : "1 pad", cv);
            }
        }
    }
    if (pg->row < (padm ? 3 : 2))
        frame(0, SU_NOTE_Y - pg->row * (ROW_H + 1), 320, ROW_H, C_ORANGE, cv);
    box(4, by, 152, bh, C_BLUE, cv);
    big("BAKE", 80, by + bh / 2 - 8, C_TEXT, cv);
    button2(164, by, 152, bh, "Reseed all", bh < 30 ? "" : "[ new seeds ]", cv);
}


/* ---- PIT and PIT2 tabs (PITCH stage 3; mocks gen-tab2-pitch-v5 and gen-tab3-pit2-v4) ----
   The settings are the cell's struct gen_pset (gen.h). Three rows of four, as the RHY tab: the knobs move the outlined row,
   a tap on a row picks it, a tap on a button / mode cycles it. PIT: faders, the pitch On button, Reseed pitch.
   PIT2: mode buttons, Chords, Follow, the three octaves, Reseed rhy / all. */

static struct gen_pset *pset_of(const struct gen_page *pg)
{
    return gen_pset((uint8_t *)pg - GEN_PAGE_OFFSET, gen_cell_index(pg->seq));
}

static const char *const pit_names[2][4] = {{"STABILITY", "EVOLVE", "RANGE", "GRAVITY"}, {"WIRE", "ORNAMENT", "INTIQAL", ""}};
static const char *const evo_names[3] = {"1 Mutate", "2 Select", "3 vs Seed"};
static const char *const rng_names[5] = {"1 Width", "2 Split", "3 Leap", "4 Arch", "5 Jumps"};
static const char *const dir_names[3] = {"Down", "Off", "Up"};
static const char *const mot_names[3] = {"1 Seeded", "2 Root+5th", "3 Dyn roll"};
static const char *const phr_names[3] = {"Off", "Clap ends", "Call&echo"};

/* fader (row 0..1, col) -> its byte, range; 0 = not a fader */
static int pit_fader_of(struct gen_pset *ps, int row, int col, int *lo, int *hi, int8_t **sp, uint8_t **up)
{
    static const uint8_t off[2][4] = {{1, 2, 3, 8}, {4, 5, 6, 0}};   /* byte offsets in struct gen_pset (flags 0 ... grav 8) */
    if (row > 1 || (row == 1 && col == 3) || !ps)
        return 0;
    *lo = 0;
    *hi = 100;
    *sp = 0;
    *up = 0;
    if (row == 0 && col == 3) {
        *lo = -100;
        *sp = &ps->grav;
    } else {
        *up = (uint8_t *)ps + off[row][col];
    }
    return 1;
}

static int pit_get(struct gen_pset *ps, int row, int col, int *lo, int *hi)
{
    int8_t *sp;
    uint8_t *up;
    if (row == 2 && col <= 2) {
        *lo = 0; *hi = 100;
        return col == 2 ? (int)GEN_PSET_LEN(ps) * 5 : col ? 100 - ps->thin : ps->lock;
    }
    if (!pit_fader_of(ps, row, col, lo, hi, &sp, &up))
        return 0;
    return sp ? *sp : *up;
}

static void pit_set(struct gen_pset *ps, int row, int col, int v)
{
    int lo = 0, hi = 100;
    int8_t *sp;
    uint8_t *up;
    if (row == 2 && col == 2) {                         /* LENGTH, in steps of 5 */
        v = v < 0 ? 0 : v > 100 ? 100 : v;
        GEN_PSET_LEN_SET(ps, v / 5);
        return;
    }
    if (row == 2 && col == 1) {                         /* CHANCE, kept as what it takes away */
        ps->thin = (uint8_t)(v < 0 ? 100 : v > 100 ? 0 : 100 - v);
        return;
    }
    if (row == 2 && col == 0) {
        up = &ps->lock;
    } else if (!pit_fader_of(ps, row, col, &lo, &hi, &sp, &up)) {
        return;
    } else if (sp) {
        *sp = (int8_t)(v < lo ? lo : v > hi ? hi : v);
        return;
    }
    *up = (uint8_t)(v < 0 ? 0 : v > 100 ? 100 : v);
}

/* the first look at PIT / PIT2: all-zero knobs would play one flat note, so they start at the values Roi heard in PIT 2b */
static void pit_start(struct gen_page *pg)
{
    struct gen_pset *ps = pset_of(pg);
    if (!ps || (ps->flags & GEN_PSET_INIT))
        return;
    ps->flags |= GEN_PSET_INIT;
    ps->stab = 60;
    ps->evolve = 30;
    ps->range = 50;
    ps->lock = 50;
}

static void pit_btn(int x, int y, const char *a, const char *b, int on, void *cv)    /* a label over a value, as the mock's boxes */
{
    box(x + 4, y + 3, 72, ROW_H - 6, on ? C_BLUE : C_BAR, cv);
    box(x + 4, y + ROW_H - 5, 72, 2, C_BLUE, cv);
    small(a, x + 40 - len(a) * 3, y + 19, on ? C_BG : C_TEXT, cv);
    small(b, x + 40 - len(b) * 3, y + 5, on ? C_BG : C_TEXT, cv);
}

static void oct_text(int v, char *t)
{
    t[0] = v < 0 ? '-' : '+';
    t[1] = (char)('0' + (v < 0 ? -v : v));
    t[2] = 0;
}

static void draw_pit(struct gen_page *pg, void *cv)
{
    struct gen_pset *ps = pset_of(pg);
    static const struct gen_pset none_ps = {.flags = 0};
    if (!ps)
        ps = (struct gen_pset *)&none_ps;
    for (int r = 0; r < 3; r++) {
        int y = ROW_Y(r);
        for (int c = 0; c < 4; c++) {
            int x = c * 80, lo, hi, v;
            char t[16];
            if (r == 1 && c == 3) {
                pit_btn(x, y, "PITCH", (ps->flags & GEN_PSET_ON) ? "On" : "Off", (ps->flags & GEN_PSET_ON) != 0, cv);
            } else if (r == 2 && c == 3) {
                pit_btn(x, y, "Reseed pitch", "[ new seed ]", 0, cv);
            } else if ((r == 2 && c <= 2) || r < 2) {
                v = pit_get(ps, r, c, &lo, &hi);
                const char *nm = r == 2 ? (c == 2 ? "LENGTH" : c ? "CHANCE" : "LOCK") : pit_names[r][c];
                small(nm, x + 4, y + 22, C_TEXT, cv);
                num(t, v);
                small_r(t, x + 76, y + 22, C_TEXT, cv);
                int tx = x + 4, tw = 68, at = tx + (v - lo) * tw / (hi - lo);
                int from = lo < 0 ? tx + tw / 2 : tx;
                box(tx, y + 9, tw, 3, C_TRACK, cv);
                box(at < from ? at : from, y + 9, at < from ? from - at : at - from, 3, C_BLUE, cv);
                box(at - 2, y + 3, 4, 15, C_TEXT, cv);
            }
        }
        if (r == pg->row)
            frame(0, y, 320, ROW_H, C_ORANGE, cv);
    }
}

static void draw_pit2(struct gen_page *pg, void *cv)
{
    struct gen_pset *ps = pset_of(pg);
    static const struct gen_pset none_ps = {.flags = 0};
    char t[8];
    if (!ps)
        ps = (struct gen_pset *)&none_ps;
    const char *lab[3][4] = {{"Evolve mode", "Range mode", "Direction", "Motif"}, {"Phrase", "Chords", "Follow", "Dum octave"}, {"Reseed rhy", "Reseed all", "Tak octave", "Clap octave"}};
    for (int r = 0; r < 3; r++) {
        int y = ROW_Y(r);
        for (int c = 0; c < 4; c++) {
            const char *v = "";
            int on = 0;
            if (r == 0)
                v = c == 0 ? evo_names[((ps->mode >> 6) & 3) % 3] : c == 1 ? rng_names[GEN_PSET_RNG(ps)] : c == 2 ? dir_names[(GEN_PSET_GDIR(ps->flags) + 1) % 3] : mot_names[(ps->mode & 3) % 3];
            else if (r == 1 && c == 0)
                v = phr_names[((ps->mode >> 2) & 3) % 3];
            else if (r == 1 && c == 1) {
                on = (ps->flags & GEN_PSET_CHORD) != 0;
                v = on ? "On" : "Off";
            } else if (r == 1 && c == 2)
                v = (ps->flags & GEN_PSET_SCALE) ? "Scale" : "Maqam";
            else if (r == 1 || (r == 2 && c >= 2)) {
                oct_text(GEN_PSET_OCT(ps, r == 1 ? 0 : c - 1), t);
                v = t;
            } else
                v = "[ new seed ]";
            pit_btn(c * 80, y, lab[r][c], v, on, cv);
        }
        if (r == pg->row)
            frame(0, y, 320, ROW_H, C_ORANGE, cv);
    }
}

/* PIT2: the slot (row, col) one step on (steps may be negative: a knob), wrapping the modes, clamping the octaves */
static void pit2_step(struct gen_page *pg, struct gen_pset *ps, struct gen_knobs *g, int row, int col, int steps)
{
    int v;
    if (row == 0 && col == 3) {
        v = ((ps->mode & 3) + steps % 3 + 3) % 3;
        ps->mode = (uint8_t)((ps->mode & ~3u) | (unsigned)v);
    } else if (row == 0 && col == 0) {
        v = (((ps->mode >> 6) & 3) + steps % 3 + 3) % 3;
        ps->mode = (uint8_t)((ps->mode & ~0xc0u) | ((unsigned)v << 6));
    } else if (row == 0 && col == 1) {
        v = ((int)GEN_PSET_RNG(ps) + steps % 5 + 5) % 5;
        GEN_PSET_RNG_SET(ps, v);
    } else if (row == 0 && col == 2) {
        v = (GEN_PSET_GDIR(ps->flags) + 1 + steps % 3 + 3) % 3;
        GEN_PSET_GDIR_SET(ps, v - 1);
    } else if (row == 1 && col == 0) {
        v = (((ps->mode >> 2) & 3) + steps % 3 + 3) % 3;
        ps->mode = (uint8_t)((ps->mode & ~0xcu) | ((unsigned)v << 2));
    } else if (row == 1 && col == 1) {
        if (steps)
            ps->flags ^= GEN_PSET_CHORD;
    } else if (row == 1 && col == 2) {
        if (steps)
            ps->flags ^= GEN_PSET_SCALE;
    } else if ((row == 1 && col == 3) || (row == 2 && col >= 2)) {
        int l = row == 1 ? 0 : col - 1;
        v = GEN_PSET_OCT(ps, l) + steps;
        GEN_PSET_OCT_SET(ps, l, v < -3 ? -3 : v > 3 ? 3 : v);
    } else if (row == 2 && col < 2 && steps) {          /* Reseed rhy / all: new rhythm seeds (all: the pitch seed too) */
        g->dum.seed = gen_xor32(g->dum.seed ^ strip_now());
        g->tak.seed = gen_xor32(g->tak.seed ^ (strip_now() << 7) ^ 0x9e3779b9u);
        if (col)
            ps->pseed = (uint8_t)(ps->pseed + 1 + (strip_now() & 0x7f));
        pg->stale = 1;
    }
    pg->dirty = 1;
}

static void pit_turn(struct gen_page *pg, int col, int steps)
{
    struct gen_pset *ps = pset_of(pg);
    struct gen_knobs *g = gen_get((uint8_t *)pg - GEN_PAGE_OFFSET, pg->seq);
    int row = pg->row;
    if (!ps || !g || row > 2)
        return;
    if (pg->tab == 2) {
        pit2_step(pg, ps, g, row, col, steps);
        return;
    }
    if (row == 1 && col == 3) {
        if (steps)
            ps->flags ^= GEN_PSET_ON;
    } else if (row == 2 && col == 3) {
        if (steps)
            ps->pseed = (uint8_t)(ps->pseed + 1 + (strip_now() & 0x7f));
    } else if (row < 2 || (row == 2 && col <= 2)) {
        int lo, hi, v = pit_get(ps, row, col, &lo, &hi);
        pit_set(ps, row, col, v + steps * 5);
    }
    pg->dirty = 1;
}

static void pit_fader(struct gen_page *pg, int row, int col, int x)
{
    struct gen_pset *ps = pset_of(pg);
    int lo, hi, f = x - (col * 80 + 4);
    f = f < 0 ? 0 : f > 68 ? 68 : f;
    if (!ps || pg->tab != 1 || !((row < 2 && !(row == 1 && col == 3)) || (row == 2 && col <= 2)))
        return;
    pit_get(ps, row, col, &lo, &hi);
    pit_set(ps, row, col, lo + ((f * (hi - lo) + 34) / 68 + 2) / 5 * 5);
    pg->dirty = 1;
}

static void pit_tap(struct gen_page *pg, struct gen_knobs *g, int row, int col)   /* a tap on a button / mode */
{
    struct gen_pset *ps = pset_of(pg);
    if (!ps)
        return;
    if (pg->tab == 2) {
        int l = row == 1 && col == 3 ? 0 : row == 2 && col >= 2 ? col - 1 : -1;
        pit2_step(pg, ps, g, row, col, l >= 0 && GEN_PSET_OCT(ps, l) >= 3 ? -6 : 1);   /* an octave tapped past +3 starts again at -3 */
    } else if (row == 1 && col == 3) {
        ps->flags ^= GEN_PSET_ON;
    } else if (row == 2 && col == 3) {
        ps->pseed = (uint8_t)(ps->pseed + 1 + (strip_now() & 0x7f));
    }
    pg->dirty = 1;
}

static void draw(struct gen_page *pg, void *cv)
{
    struct gen_knobs *g = gen_get((uint8_t *)pg - GEN_PAGE_OFFSET, pg->seq);
    box(0, 0, 320, 220, C_BG, cv);
    if (!g) {
        big("Not a sequence", 160, 110, C_TEXT, cv);
        return;
    }
    /* header: the top knob row (row 3): Coupling | DYN | SCALE | ROOT */
    draw_head(pg, g, cv);
    char t[24];
    if (pg->tab == 3) {
        draw_setup(pg, g, cv);
        goto tabs;
    }
    /* grid */
    int len_ = pg->len ? pg->len : 16;
    int n = len_ <= 16 ? 16 : len_ <= 32 ? 32 : 64, gap = GRID_W / n >= 4 ? 1 : 0;   /* Roi: a 16, 32 or 64 view */
    for (int l = 0; l < 3; l++) {
        int y = LANE_Y(l);
        small(lane_letter[l], 4, y + 3, lane_colour[l], cv);
        for (int s = 0; s < n; s++) {
            int x = GRID_X + s * GRID_W / n, cw = GRID_X + (s + 1) * GRID_W / n - x, f = pg->lane[l][s];
            int in = cw - gap > 3 ? 1 : 0;                  /* the hit's inset (none in narrow cells) */
            if (s >= len_) {
                box(x, y, cw - gap, LANE_H, C_OFF, cv);     /* past the length: a dark slot */
                continue;
            }
            box(x, y, cw - gap, LANE_H, C_CELL, cv);
            if (!(f & GP_HIT))
                continue;
            if (f & GP_SOFT)
                box(x + in, y, cw - gap - 2 * in, LANE_H / 2, C_DIM, cv);
            else
                box(x + in, y + 1, cw - gap - 2 * in, LANE_H - 2, lane_colour[l], cv);
            if (f & GP_RATCH)
                box(x + cw / 2 - 1, y + LANE_H + 1, 2, 2, C_TEXT, cv);
        }
    }
    /* info */
    char *p = num(t, pg->meter);
    *p++ = '/';
    p = num(p, pg->meter);
    *p++ = ' ';
    *p++ = ' ';
    *p++ = 'l';
    *p++ = 'e';
    *p++ = 'n';
    *p++ = ' ';
    num(p, len_);
    small(t, GRID_X, INFO_Y, C_TEXT, cv);
    /* rows */
    if (pg->tab == 1)
        draw_pit(pg, cv);
    else if (pg->tab == 2)
        draw_pit2(pg, cv);
    else
        for (int r = 0; r < 3; r++)
            draw_row(pg, g, r, cv);
tabs:;
    static const char *const tabs[4] = {"RHY", "PIT", "PIT2", "SETUP"};
    for (int i = 0; i < 4; i++) {
        box(i * 80, 0, 79, TAB_H, i == pg->tab ? C_BLUE : C_BAR, cv);
        small(tabs[i], i * 80 + 40 - len(tabs[i]) * 3, 6, i == pg->tab || i == 3 ? C_TEXT : C_DIM, cv);
    }
#ifdef GEN_PITCH_PROBE
    if (pg->tab == 0) {                                 /* test build: the stack room the pitch call had (bytes; the engine needs ~1,700) */
        char s[24];                                     /* y counts up from the bottom: INFO_Y is the free line beside "8/8 len 16" */
        gen_pitch_probe_text((const uint8_t *)pg - GEN_PAGE_OFFSET, s);
        small(s, 150, INFO_Y, C_TEXT, cv);
    }
#endif
    if (pg->popup == POP_ND)
        draw_nd(pg, cv);
    else if (pg->popup)
        draw_popup(pg, g, cv);                          /* over everything */
    if (pg->flash == FLASH_BAKE) {
        char s[40], *p = s;
        for (const char *k = "Baked "; *k; k++)
            *p++ = *k;
        p = num(p, pg->baked);
        for (const char *k = " notes"; *k; k++)
            *p++ = *k;
        *p = 0;
        box(20, 62, 280, 40, C_BAR, cv);
        big(s, 160, 74, C_TEXT, cv);
    } else if (pg->flash == FLASH_PADS) {               /* OUTPUT set to 3 pads on a sequence that cannot */
        box(14, 52, 292, 62, C_ORANGE, cv);
        box(16, 54, 288, 58, C_BAR, cv);
        big("3 pads needs PADS mode", 160, 88, C_TEXT, cv);
        small(pg->seq_mode == 1 ? "This sequence is in KEYS mode: all play one pad" : "This sequence is in MIDI mode: no pad plays", pg->seq_mode == 1 ? 19 : 31, 64, C_TEXT, cv);
    } else if (pg->flash) {                             /* stock's one-line box: "Scale: Hijaz Kar" / "Root: C" */
        char s[40], *p = s;
        const char *k = pg->flash == FLASH_SCALE ? "Scale: " : "Root: ";
        const char *v = pg->flash == FLASH_SCALE ? scale_name_b2(g->scale) : root_names[g->root % 12];
        while (*k)
            *p++ = *k++;
        while (*v && p - s < 22)
            *p++ = *v++;
        *p = 0;
        box(20, 62, 280, 40, C_BAR, cv);
        big(s, 160, 74, C_TEXT, cv);
    }
}

/* ---- the engine ---- */

static void fill_params(const struct gen_page *pg, const struct gen_knobs *g, struct gen_params *pp)
{
    struct gen_params p;
    p.dum = (struct gen_lane_p){g->dum.density, g->dum.spread, g->dum.rotation, g->dum.perf, g->dum.seed};
    p.tak = (struct gen_lane_p){g->tak.density, g->tak.spread, g->tak.rotation, g->tak.perf, g->tak.seed};
    p.grid = g->grid;
    p.clap_macro = g->clap_macro;
    p.coupling = g->coupling;
    p.dyn = g->dyn;
    p.meter = pg->meter;
    p.grouping = g->grouping;
    p.length = pg->len;
    *pp = p;
}

__attribute__((noinline)) static void run_engine(struct gen_page *pg, struct gen_knobs *g)
{
    struct gen_params p;
    struct gen_out o;
    fill_params(pg, g, &p);
    gen_eval(&p, 0, &o);
    gen_rep_marks(&p, 0, &o);
    gen_reps(&p, 0, &o, 0, 0);
    for (int s = 0; s < GEN_STEPS; s++) {
        int on = s < pg->len;
        const struct gen_lane_o *ls[2] = {&o.dum, &o.tak};
        for (int l = 0; l < 2; l++)
            pg->lane[l][s] = (uint8_t)(!on || !ls[l]->hits[s] ? 0 : GP_HIT | (ls[l]->prob[s] < 100 ? GP_SOFT : 0)
                                                                 | (ls[l]->ratchet[s] ? GP_RATCH : 0));
        pg->lane[2][s] = (uint8_t)(on && o.clap[s] ? GP_HIT | (o.clap_prob[s] < 100 ? GP_SOFT : 0) : 0);
    }
    pg->stale = 0;
}

/* the shown sequence: the edited pattern's store (A-D, Roi 2026-12-22), its Step Count and Ratio */
static void follow(struct gen_page *pg, uint8_t *view)
{
    struct { uint32_t tag; uint16_t id, r; } ref = {0, *(const uint16_t *)(view + VIEW_SEQ + 4), 0};
    unsigned id = ref.id;
    const void *seq = 0;
    int steps = 16, n = 1, d = 1, mode = 0;
    if ((id & 0xff) >> 4 <= 3 && (id & 0xf) <= 4) {
        uint8_t *a = fw_cell(APP, &ref, 0);
        unsigned layer = fw_cell_param(a, P_LAYER) & 0xff;
        uint8_t *c = layer <= 3 ? fw_cell(APP, &ref, layer) : a;
        seq = c;
        pg->layer = (uint8_t)(layer <= 3 ? layer : 0);
        steps = (int)fw_cell_param(c, P_STEPS);
        n = (int)fw_cell_param(c, P_RATIO_N);
        d = (int)fw_cell_param(c, P_RATIO_D);
        mode = (int)(fw_cell_param(a, P_SEQ_MODE) & 3u);
    }
    if (mode != pg->seq_mode) {
        pg->seq_mode = (uint8_t)mode;
        pg->dirty = 1;
    }
    pg->sid = (uint16_t)id;
    steps = steps < 1 ? 1 : steps > GEN_STEPS ? GEN_STEPS : steps;
    int meter = n >= 2 && n <= 16 ? n : 8;              /* Ratio 1:1 (stock's) reads as 8, as the mock */
    if (seq != pg->seq || steps != pg->len || meter != pg->meter || n != pg->ratio_n || d != pg->ratio_d) {
        pg->seq = seq;
        pg->len = (uint8_t)steps;
        pg->meter = (uint8_t)meter;
        pg->ratio_n = (uint8_t)n;
        pg->ratio_d = (uint8_t)d;
        pg->stale = pg->dirty = 1;
    }
}


/* ---- BAKE: the generated hits become notes in a pattern (stock's add-note path, FUN_08097F1C, traced 2026-12-22) ---- */

struct event {                   /* 0x18 bytes, as ratchetui2.c's */
    uint8_t type, cond;
    uint16_t chan;
    uint32_t start, length, id;
    uint16_t pitch, velocity;
    uint16_t ratchet, silayer;
};

struct ev_list {
    uint16_t *handles;           /* the low 14 bits index the pool */
    uint32_t count, index, _r;
    struct event **pool;
};

#define APP_ID_COUNTER 0xe808    /* the UI's note id counter, post-incremented by stock's add */
#define CELL_LIST      0x18
#define P_GLOBAL_GRID  0x88      /* stock reads it on the layer-0 cell: nonzero = plain 960 ticks a step */
#define P_STEP_UNIT    0x85      /* else a float table (0x080eca6c) by this index scales the step */
#define STEP_TABLE     ((const float *)0x080eca6cu)
#define MSG_REFRESH    0x66
#define EV_CHAN        0x100     /* every stock note has chan 256; the roll's rebuild (0x080bfeec) drops events whose high byte is not 1 */
#define MSG_TAG        0x080cfba4u
#define APP_DIRTY      0x8cc4
#define APP_ENG_ARG    0x8cbc
#define APP_QUEUE      0x30

struct ref { uint32_t tag; uint16_t id, _r; };
struct msg { uint16_t id, _r0; uint32_t tag; uint16_t seq, _r1; int32_t a, b, c; };

static int tick_per_step(uint8_t *a0, uint8_t *cell)
{
    if (fw_cell_param(a0, 0x88))
        return 960;
    float f = STEP_TABLE[fw_cell_param(cell, P_STEP_UNIT)] * 960.0f;
    return (int)((double)f + (f < 0 ? -0.5 : 0.5));
}

/* is there a note of this pitch at this start already? */
static int has_note(const struct ev_list *l, unsigned pitch, uint32_t start, unsigned chan)
{
    for (uint32_t i = 0; i < l->count; i++) {
        const struct event *e = &(*l->pool)[l->handles[i] & 0x3fff];
        if (e->type == 1 && e->pitch == pitch && e->start == start && e->chan == chan)
            return 1;
    }
    return 0;
}

__attribute__((noinline)) static int bake(struct gen_page *pg, struct gen_knobs *g)
{
    struct gen_params p;
    struct gen_out o;
    struct gen_pitch_out po;     /* PITCH 2: GUI task stack (1,178 B + the engine's ~1.6 KB): see the thread */
    struct ref ref = {0, pg->sid, 0};
    unsigned id = pg->sid, layer = (unsigned)bake_pat(pg);
    if ((id & 0xff) >> 4 > 3 || (id & 0xf) > 4 || layer > 3)
        return 0;
    uint8_t *a0 = fw_cell(APP, &ref, 0), *cell = fw_cell(APP, &ref, layer);
    struct ev_list *l = (struct ev_list *)(cell + CELL_LIST);
    uint32_t seq = (id & 0xf) | (id >> 8 & 0x1f) << 16 | (id >> 4 & 0xf) << 8;
    int unit = tick_per_step(a0, cell), n = 0, len_ = pg->len ? pg->len : 16;
    uint32_t last = 0;
    if (!pg->bake_mode)                                 /* Replace: the pattern's notes go (others, automation, stay) */
        for (int i = (int)l->count - 1; i >= 0; i--) {
            const struct event *e = &(*l->pool)[l->handles[i] & 0x3fff];
            if (e->type != 1)
                continue;
            uint32_t eid = e->id;
            fw_list_remove(l, eid);
            fw_eng_del(ENGINE, seq, eid, layer);
        }
    fill_params(pg, g, &p);
    gen_eval(&p, 0, &o);
    gen_rep_marks(&p, 0, &o);
    int pitched = gen_pitch_run((uint8_t *)pg - GEN_PAGE_OFFSET, gen_cell_index(pg->seq), g, &p, 0, &o, &po, 1);
    gen_reps(&p, 0, &o, pitched ? po.tfl : 0, 0);          /* as genlive.c: the notes get the REP field */
    const struct gen_pset *bps = gen_pset((uint8_t *)pg - GEN_PAGE_OFFSET, gen_cell_index(pg->seq));
    int padm = bps && (bps->flags & GEN_PSET_PADS);   /* PADS output: the genlive.c rules, the events carry chan 0x100 | pad */
    int steps = len_ < GEN_STEPS ? len_ : GEN_STEPS, total = 0;
    uint64_t hits[3] = {0, 0, 0};                       /* PIT 3e: the lanes' main hits, for LENGTH, the trills and the ghost hits' notes */
    for (int s = 0; s < steps; s++) {
        const uint8_t on[3] = {o.dum.hits[s], o.tak.hits[s], o.clap[s]};
        for (int k = 0; k < 3; k++)
            if (on[k]) {
                hits[k] |= (uint64_t)1 << s;
                total++;
            }
    }
    for (int s = 0; s < steps; s++)
        for (int k = 0; k < 3; k++) {
            const struct gen_lane_o *L = k == 0 ? &o.dum : &o.tak;
            int vel, gate = 1, prob = 100, rat = 0;
            unsigned pitch = k == 0 ? g->dum_note : k == 1 ? g->tak_note : g->clp_note;
            if (k == 2) {
                if (!o.clap[s])
                    continue;
                vel = 100;
                prob = pitched ? po.clap_prob[s] : o.clap_prob[s];
            } else if (L->hits[s]) {
                vel = 70 + L->weight[s] * 57 / 255;     /* the step weight is the accent */
                gate = L->gate[s] ? L->gate[s] : 1;
                prob = L->prob[s];
                rat = L->ratchet[s];
            } else if (L->orn[s]) {
                vel = L->orn[s];                        /* a ghost note: its own soft velocity */
                prob = L->prob[s];
            } else {
                continue;
            }
            prob = gen_chance(bps, prob);                /* CHANCE goes into the note's own PLAY value: it rolls every pass, as live */
            if (prob <= 0)
                continue;
            int main = k == 2 || L->hits[s], nx = gen_next(hits[k], s, steps), up = -1, trill = 0, hold = hits[k] != 0;
            if (pitched && (!padm || k == 1)) {
                int m = main ? gen_pitch_midi(g, &po, k, s, pitched)   /* the note the player would take; MUT works from it */
                             : gen_pitch_ghost(g, &po, s, (s + nx) % steps, pitched);
                if (!main && m != gen_pitch_midi(g, &po, 1, gen_prev(hits[1], s, steps), pitched))
                    hold = 0;                           /* as genlive.c: a ghost hit holds on only on the key of the note before */
                if (k == 1 && main && (po.tfl[s] & GEN_TF_TRILL) && !rat) {
                    up = gen_pitch_midi(g, &po, GEN_LANE_UP, s, pitched) + (padm ? (int)g->tak_note - 60 : 0);
                    up = up < 0 ? 0 : up > 127 ? 127 : up;
                    trill = nx;                         /* stock starts a stored note on a step only: a trill is a note a step, home and up */
                    if (trill > steps - s)
                        trill = steps - s;
                    if (trill > 8)
                        trill = 8;
                    if (trill < 3) {
                        trill = 0;                      /* no room: a quick repeat of the note */
                        rat = 3;
                    }
                }
                if (m >= 0) {
                    if (padm)
                        m = (int)g->tak_note + m - 60;
                    pitch = (unsigned)(m < 0 ? 0 : m > 127 ? 127 : m);
                }
                if (!rat)                               /* repeats fill the steps they were given */
                    gate = gate * gen_pitch_gate(&po, k, s) / 100;
                if (gate < 1)
                    gate = 1;
            }
            uint16_t chan = padm ? (uint16_t)(EV_CHAN + GEN_PSET_PAD(bps, k)) : EV_CHAN;
            int32_t ticks = gate * unit;
            if (hold && !rat)
                ticks = gen_length(bps ? GEN_PSET_LEN(bps) : 0u, ticks, nx * unit, steps * unit, total);
            for (int j = 0; j == 0 || j < trill; j++) { /* one note, or a trill's */
                int v = j ? vel * (j & 1 ? 60 : 75) / 100 : vel, at = s + j;
                unsigned note = j & 1 ? (unsigned)up : pitch;
                int32_t t = !trill ? ticks : j + 1 < trill ? unit : ticks > j * unit + unit ? ticks - j * unit : unit;
                struct event ev = {1, (uint8_t)(prob < 100 ? prob : 0), chan, (uint32_t)(at * unit), (uint32_t)t, 0,
                                   (uint16_t)note, (uint16_t)(v < 1 ? 1 : v), (uint16_t)rat, 0};
                if (has_note(l, note, ev.start, chan))
                    continue;                           /* stock's add would toggle it off: skip instead */
                ev.id = (*(uint32_t *)(APP + APP_ID_COUNTER))++;
                last = ev.id;
                fw_list_insert(l, &ev);
                fw_eng_add(ENGINE, seq, &ev, *(uint32_t *)(APP + APP_ENG_ARG), layer);
                n++;
            }
        }
    struct msg m = {MSG_REFRESH, 0, MSG_TAG, (uint16_t)id, 0, 0, (int32_t)last, 0};
    fw_app_post(APP + APP_QUEUE, &m);
    APP[APP_DIRTY] = 1;
    return n;
}

/* ---- the widget ---- */

static struct gen_page *of(uint8_t *w)
{
    return (struct gen_page *)(void *)(w - __builtin_offsetof(struct gen_page, widget));
}

static void gp_draw(uint8_t *w, uint8_t *dc)
{
    if (dc[0])
        draw(of(w), *(void **)(void *)(dc + 4));
}

static void dyn_at(struct gen_page *pg, int x)
{
    struct gen_knobs *g = gen_get((uint8_t *)pg - GEN_PAGE_OFFSET, pg->seq);
    int v = (x - 84) * 100 / 72;
    if (g) {
        g->dyn = (uint8_t)(v < 0 ? 0 : v > 100 ? 100 : v);
        pg->stale = pg->dirty = 1;
    }
}

/* N or D stepped from the pop-up: what stock's set handler plus seqmod_ui_set (seqmod.c) do for a Ratio edit, here
   in bank 2 (the cave is off limits): the pattern's store, the engine, pattern A's per-pattern flag, then Step Count
   snapped to a multiple of N / gcd(N, D) (seqmod_unit / seqmod_snap, copied: 1 .. 256). */
static void nd_step(struct gen_page *pg, struct gen_knobs *g, int which, int delta)
{
    struct ref ref = {0, pg->sid, 0};
    unsigned id = pg->sid, layer = pg->layer;
    if ((id & 0xff) >> 4 > 3 || (id & 0xf) > 4 || layer > 3)
        return;
    uint8_t *a0 = fw_cell(APP, &ref, 0), *st = fw_cell(APP, &ref, layer);
    int n = (int)fw_cell_param(st, P_RATIO_N), d = (int)fw_cell_param(st, P_RATIO_D);
    n = n < 1 ? 1 : n > 16 ? 16 : n;
    d = d < 1 ? 1 : d > 16 ? 16 : d;
    int *v = which ? &d : &n;
    *v += delta;
    *v = *v < 1 ? 1 : *v > 16 ? 16 : *v;
    uint32_t cell = (id & 0xfu) | (id >> 8 & 0x1fu) << 16 | (id >> 4 & 0xfu) << 8;
    unsigned param = which ? P_RATIO_D : P_RATIO_N;
    fw_store_set(a0, P_RFMT, 1);
    fw_store_set(st, (int)param, *v);
    fw_send(ENGINE, cell, (int)param, *v, 0, layer);
    int a = n, b = d;
    while (b) {
        int t = a % b;
        a = b;
        b = t;
    }
    int u = n / a, c = (int)fw_cell_param(st, P_STEPS);
    if (u > 1 && c > 0) {
        int top = 256 - 256 % u, sn = c / u * u;
        sn = sn < u ? u : sn > top ? top : sn;
        if (sn != c) {
            fw_store_set(st, P_STEPS, sn);
            fw_send(ENGINE, cell, P_STEPS, sn, 0, layer);
        }
    }
    g->grouping = 0;                                    /* a new meter: its default cells */
    pg->stale = pg->dirty = 1;
    APP[APP_DIRTY] = 1;
}

/* A finger on a fader: the x inside the track (x = col * 80 + 4, 68 wide, as drawn) sets the value, in the knob's own steps.
   drag = 2 + row * 4 + col while the finger is down (1 is DYN). Stock's touch faders do the same (Roi 2026-12-22: only DYN did). */
static void fader_at(struct gen_page *pg, struct gen_knobs *g, int row, int col, int x)
{
    int f = x - (col * 80 + 4);
    f = f < 0 ? 0 : f > 68 ? 68 : f;
    if (pg->tab == 1) {
        pit_fader(pg, row, col, x);
        return;
    }
    if (pg->tab == 2)
        return;
    if (pg->tab == 3) {
        struct gen_pset *ps = pset_of(pg);
        int padm = ps && (ps->flags & GEN_PSET_PADS), kind = su_kind(padm, row);
        if (kind == SK_PAD) {
            GEN_PSET_PAD_SET(ps, col, (f * 15 + 34) / 68);
        } else if (kind == SK_NOTE && col < 3) {
            uint8_t *nv[3] = {&g->dum_note, &g->tak_note, &g->clp_note};
            *nv[col] = (uint8_t)((f * 127 + 34) / 68);
        } else if (kind == SK_SEED && col < 2) {
            struct gen_rhy *l = col ? &g->tak : &g->dum;
            l->seed = l->seed - l->seed % 1000u + (uint32_t)((f * 999 + 34) / 68);
            pg->stale = 1;
        }
        pg->dirty = 1;
        return;
    }
    int lo, hi, step;
    int16_t *p = slot(g, row, col, &lo, &hi, &step);
    int v = lo + ((f * (hi - lo) + 34) / 68 + step / 2) / step * step;
    v = v < lo ? lo : v > hi ? hi : v;
    *p = (int16_t)v;
    pg->stale = pg->dirty = 1;
}

static void gp_down(uint8_t *w, const int32_t *pt)
{
    struct gen_page *pg = of(w);
    struct gen_knobs *g = gen_get((uint8_t *)pg - GEN_PAGE_OFFSET, pg->seq);
    int x = pt[0], y = pt[1];
    if (!g)
        return;
    if (y < TAB_H) {                                    /* the tabs: RHY | PIT | PIT2 | SETUP */
        pg->tab = (uint8_t)(x / 80 > 3 ? 3 : x / 80);
        if (pg->tab == 1 || pg->tab == 2)
            pit_start(pg);
        pg->stale = 1;
        pg->row = 0;
        pg->popup = 0;
        pg->dirty = 1;
        return;
    }
    if (pg->popup) {                                    /* a choice tapped, or a tap outside: the pop-up shuts */
        if (pg->popup == POP_ND) {                      /* N:D: knobs only; a tap shuts it */
            pg->popup = POP_NONE;
            pg->dirty = 1;
            return;
        }
        int cpl = pg->popup == POP_CPL, n = cpl ? GEN_CPL_COUNT : grp_count(pg->meter);
        pg->popup = POP_NONE;
        pg->dirty = 1;
        for (int i = 0; i < n; i++)
            if (x >= POP_X && x < POP_X + POP_W && y >= POP_Y(n, i) - 4 && y < POP_Y(n, i) - 4 + POP_ROW) {
                if (cpl)
                    g->coupling = (uint8_t)i;
                else
                    g->grouping = (uint8_t)i;
                pg->stale = 1;
            }
        return;
    }
    if (y >= HEAD_Y) {
        pg->row = 3;                                    /* the top row takes the knobs */
        pg->dirty = 1;
        if (x < CPL_W) {
            pg->popup = POP_CPL;
        } else if (x >= 160) {                          /* SCALE / ROOT tapped: its box, the knob turns it */
            pg->flash = x < 240 ? FLASH_SCALE : FLASH_ROOT;
            pg->flash_ms = strip_now();
        } else {
            pg->drag = 1;
            dyn_at(pg, x);
        }
        return;
    }
    if (pg->tab == 3) {
        if (y >= SU_BTN_Y) {                            /* Bake to: next pattern; Mode: the other one */
            if (x < 160)
                pg->bake_to = (uint8_t)((bake_pat(pg) + 1) & 3);
            else
                pg->bake_mode ^= 1;
        } else if (y >= SU_NOTE_Y - 2 * (ROW_H + 1) && y < SU_NOTE_Y + ROW_H + 1 && su_hit(pg, y) >= 0) {
            struct gen_pset *ps = pset_of(pg);
            int padm = ps && (ps->flags & GEN_PSET_PADS), r = su_hit(pg, y), kind = su_kind(padm, r), c = x / 80 > 3 ? 3 : x / 80;
            pg->row = (uint8_t)r;
            if (kind == SK_SEED) {
                if (x < 160) {
                    pg->drag = (uint8_t)(2 + r * 4 + c);
                    fader_at(pg, g, r, c, x);
                } else if (x < 240) {
                    if (ps)
                        output_tap(pg, ps);             /* OUTPUT: 1 pad / 3 pads */
                }
            } else if (x < 240) {
                pg->drag = (uint8_t)(2 + r * 4 + c);
                fader_at(pg, g, r, c, x);
            } else if (kind == SK_NOTE) {
                g->used ^= GEN_LIVE;                    /* GEN 1e: LIVE on / off (this pattern's GEN plays from the audio block) */
            }
        } else if (y >= su_big_y(pg) && y < su_big_y(pg) + su_big_h(pg)) {
            if (x < 160) {
                pg->bake_req = 1;                       /* BAKE: the next tick does it */
            } else {                                    /* Reseed all: new seeds from the clock */
                g->dum.seed = gen_xor32(g->dum.seed ^ strip_now());
                g->tak.seed = gen_xor32(g->tak.seed ^ (strip_now() << 7) ^ 0x9e3779b9u);
                pg->stale = 1;
            }
        }
        pg->acc[0] = pg->acc[1] = pg->acc[2] = pg->acc[3] = 0;
        pg->dirty = 1;
        return;
    }
    if (pg->tab == 1 || pg->tab == 2) {
        for (int r = 0; r < 3; r++)
            if (y >= ROW_Y(r) && y < ROW_Y(r) + ROW_H) {
                int col = x / 80 > 3 ? 3 : x / 80;
                pg->row = (uint8_t)r;
                pg->acc[0] = pg->acc[1] = pg->acc[2] = pg->acc[3] = 0;
                if (pg->tab == 1 && ((r < 2 && !(r == 1 && col == 3)) || (r == 2 && col <= 2))) {
                    pg->drag = (uint8_t)(2 + r * 4 + col);
                    fader_at(pg, g, r, col, x);
                } else {
                    pit_tap(pg, g, r, col);
                }
                pg->dirty = 1;
                return;
            }
        return;
    }
    for (int r = 0; r < 3; r++)
        if (y >= ROW_Y(r) && y < ROW_Y(r) + ROW_H) {
            if (r == 2 && x >= 160 && x < 240) {         /* Grouping: tap = next */
                pg->popup = POP_GRP;
            }
            if (r == 2 && x >= 240)
                pg->popup = POP_ND;
            pg->row = (uint8_t)r;
            pg->acc[0] = pg->acc[1] = pg->acc[2] = pg->acc[3] = 0;
            pg->dirty = 1;
            if (!(r == 2 && x >= 160)) {                 /* a fader: the finger sets it */
                pg->drag = (uint8_t)(2 + r * 4 + x / 80);
                fader_at(pg, g, r, x / 80, x);
            }
            return;
        }
}

static void gp_move(uint8_t *w, const int32_t *pt)
{
    struct gen_page *pg = of(w);
    if (pg->drag == 1) {
        dyn_at(pg, pt[0]);
    } else if (pg->drag >= 2) {
        struct gen_knobs *g = gen_get((uint8_t *)pg - GEN_PAGE_OFFSET, pg->seq);
        int d = pg->drag - 2;
        if (g)
            fader_at(pg, g, d / 4, d % 4, pt[0]);
    }
}

static void gp_up(uint8_t *w)
{
    of(w)->drag = 0;
}

static void nothing(void) {}
static int yes(void) { return 1; }

#define STOCK(a) ((const void *)FN(a))
static const void *const gp_vtable[18] = {
    (const void *)nothing, (const void *)gp_draw, (const void *)nothing, STOCK(0x080aebaa),
    (const void *)gp_down, (const void *)gp_move, (const void *)gp_up, (const void *)yes,
    STOCK(0x080a3714), STOCK(0x080a3316), STOCK(0x080aeb5e), STOCK(0x080a331a),
    STOCK(0x080aec04), STOCK(0x080a3320), (const void *)nothing, (const void *)nothing,
    (const void *)nothing, (const void *)nothing,
};

static void redraw_all(void)
{
    uint8_t *g = GUI_PTR;
    if (g) {
        g[GUI_HOLDER + 0x38] = 1;
        g[GUI_HOLDER + 0x39] = 1;
    }
}

static void show(struct gen_page *pg, uint8_t *view, int on)
{
    uint8_t *me = (uint8_t *)pg->widget;
    unsigned bit = 0;
    if (on)
        pg->kids = 0;
    for (uint8_t *c = *(uint8_t **)(void *)(view + W_CHILD); c && bit < 32; c = *(uint8_t **)(void *)(c + W_NEXT)) {
        if (c == me)
            continue;
        if (on && !c[W_HIDDEN]) {
            pg->kids |= 1u << bit;
            strip_hide(c, 1);
        } else if (!on && pg->kids >> bit & 1) {
            strip_hide(c, 0);
        }
        bit++;
    }
    me[W_HIDDEN] = !on;
    pg->shown = (uint8_t)on;
    pg->drag = pg->popup = pg->flash = 0;
    pg->dirty = (uint8_t)on;
    redraw_all();
}

static struct gen_page *page(uint8_t *mem)
{
    struct gen_page *pg = (struct gen_page *)(mem + GEN_PAGE_OFFSET);
    if (pg->magic != MAGIC) {
        pg->view = 0;
        pg->seq = 0;
        pg->open = pg->shown = pg->row = pg->popup = pg->flash = 0;
        pg->len = 0;
        pg->tab = pg->bake_mode = pg->bake_req = pg->layer = 0;
        pg->bake_to = 0xff;
        pg->magic = MAGIC;
    }
    return pg;
}

/* the page goes while its sequence is on GEN: that sequence comes back on GEN (RAM only) */
static void leave(uint8_t *mem, struct gen_page *pg, uint8_t *view)
{
    struct gen_knobs *o = gen_find(mem, pg->seq);
    if (o)
        o->used |= GEN_LEFT_OPEN;
    pg->open = 0;
    if (pg->view == view)
        show(pg, view, 0);                              /* the same roll: its children come back now, GEN may open below */
    else
        pg->shown = 0;
}

/* Euclid's or Drum's page is about to come up (euclidpage2.c, drumpage2.c): GEN hides the header too and gen_tick_b2 does
   not run under them, so it goes first. Without this the header stayed hidden on their page (unit, FEU 1c) */
void gen_aside(uint8_t *mem, uint8_t *view)
{
    struct gen_page *pg = page(mem);
    if (pg->shown)
        leave(mem, pg, view);
    pg->sid = 0xffff;                                   /* the next sequence GEN sees is a new one */
}

void gen_tick_b2(uint8_t *mem, uint8_t *view)
{
    struct gen_page *pg = page(mem);
    uint8_t *me = (uint8_t *)pg->widget;
    uint32_t now = strip_now();
    int away = now - pg->seen_ms > SEEN_MS;             /* a roll frame after a gap: the roll was (re)entered */
    if (away && pg->shown)                              /* it was left with GEN up */
        leave(mem, pg, view);
    /* another sequence without a gap: picked in the header's sequence box (unit, FEU 1c: it came up on KEYS) */
    int other = !pg->shown && !pg->open && *(const uint16_t *)(view + VIEW_SEQ + 4) != pg->sid;
    if (pg->view != view) {
        fw_widget(me);
        pg->widget[0] = (uint32_t)gp_vtable;
        int32_t *r = (int32_t *)(void *)(me + 4);
        r[0] = r[1] = 0;
        r[2] = 320;
        r[3] = 220;
        me[W_HIDDEN] = 1;
        fw_add_child(view, me);
        strip_front(view, me);
        pg->view = view;
        pg->shown = 0;
    }
    pg->seen_ms = now;
    if (away || other) {                                /* entering: a sequence last left on GEN opens on it again */
        follow(pg, view);
        struct gen_knobs *o = pg->seq ? gen_find(mem, pg->seq) : 0;
        if (o && (o->used & GEN_LEFT_OPEN)) {
            o->used &= (uint8_t)~GEN_LEFT_OPEN;
            pg->open = 1;
            pg->stale = pg->dirty = 1;
        }
    }
    if (pg->open != pg->shown)
        show(pg, view, pg->open);
    if (!pg->shown)
        return;
    follow(pg, view);
    if (pg->flash && now - pg->flash_ms > (pg->flash == FLASH_PADS ? 2u * FLASH_MS : FLASH_MS)) {
        pg->flash = FLASH_NONE;
        pg->dirty = 1;
    }
    struct gen_knobs *g = gen_find(mem, pg->seq);
    if (pg->bake_req) {
        pg->bake_req = 0;
        if (g) {
            pg->baked = (uint16_t)bake(pg, g);
            pg->flash = FLASH_BAKE;
            pg->flash_ms = now;
            pg->dirty = 1;
        }
    }
    if (pg->stale && g)
        run_engine(pg, g);
    if (pg->dirty) {
        pg->dirty = 0;
        me[W_DIRTY] = 1;
        redraw_all();
    }
}

int gen_open_b2(uint8_t *mem, uint8_t *view)
{
    struct gen_page *pg = page(mem);
    if (pg->view != view)
        return 0;                                       /* not built yet: stock's EDIT this once */
    follow(pg, view);
    if (!pg->seq || !gen_get(mem, pg->seq))
        return 0;                                       /* not a sequence cell (a Pads roll): stock's EDIT */
    gen_get(mem, pg->seq)->used |= GEN_LIVE;            /* GEN 1g: a sequence on GEN plays it (BACK to the roll ends it) */
    pg->open = 1;
    pg->stale = pg->dirty = 1;
    return 1;
}

int gen_back_b2(uint8_t *mem)
{
    struct gen_page *pg = page(mem);
    if (!pg->view || !pg->open || strip_now() - pg->seen_ms > SEEN_MS)
        return 0;
    if (pg->popup) {                                    /* BACK shuts the list first */
        pg->popup = 0;
        pg->dirty = 1;
        return 1;
    }
    struct gen_knobs *g = gen_find(mem, pg->seq);
    if (g)
        g->used &= (uint8_t)~GEN_LIVE;                  /* back on the roll: its own notes sound (a Bake's too) */
    pg->open = 0;
    return 1;
}

int drum_page_knob(uint8_t *mem, uint8_t *view, const uint16_t *msg);   /* drumpage2.c */
int dots_knob(uint8_t *mem, uint8_t *view, const uint16_t *msg);        /* pianostrip2.c: the "..." menu's */

int gen_note_b2(uint8_t *mem, uint8_t *view, const uint16_t *msg)
{
    if (dots_knob(mem, view, msg))                           /* the "..." menu is open: its knobs */
        return 1;
    if (drum_page_knob(mem, view, msg))                      /* batch 7: the drum view is up */
        return 1;
    if (mut_ui_knob(mem, view, msg))
        return 1;                                            /* MUT's box is open: knobs 3 and 4 */
    struct gen_page *pg = page(mem);
    unsigned k = *(const uint32_t *)(const void *)(msg + 6);         /* {0x32, tag, 0, knob, counts} */
    if (msg[0] != MSG_KNOB || pg->view != view || !pg->shown || k > 3)
        return 0;
    struct gen_knobs *g = gen_find(mem, pg->seq);
    int acc = pg->acc[k] + *(const int32_t *)(const void *)(msg + 8), steps = acc / COUNTS;
    pg->acc[k] = acc - steps * COUNTS;
    if (steps && g && pg->popup == POP_ND) {            /* N:D: knob 1 = N, knob 2 = D, live */
        if (k < 2)
            nd_step(pg, g, (int)k, steps);
    } else if (steps && g && pg->popup) {               /* knob 2 moves the pop-up's choice; the others wait */
        if (k == 1) {
            int cpl = pg->popup == POP_CPL, n = cpl ? GEN_CPL_COUNT : grp_count(pg->meter);
            int v = (cpl ? g->coupling : g->grouping) + steps;
            v = v < 0 ? 0 : v >= n ? n - 1 : v;
            if (cpl)
                g->coupling = (uint8_t)v;
            else
                g->grouping = (uint8_t)v;
            pg->stale = pg->dirty = 1;
        }
    } else if (steps && g) {
        knob_turn(pg, g, (int)k, steps);
    }
    return 1;
}
