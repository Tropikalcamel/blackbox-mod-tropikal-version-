/*
 * The Macros page (bank 2; macropage.c has the hooks). Roi's agreed layout, stock's pad page 0: a header A / B button
 * and "MACROS", eight dials in two groups of four (1 2 | 5 6 over 3 4 | 7 8), the strip GrabA | GrabB | Morph | Trns.
 * Stage 1 (2026-12-10): Morph and Trns are greyed and do nothing; the mod boxes are drawn empty and take no touch.
 *
 * One widget of ours, a child of the EQ view in front, over the whole page: it draws everything and takes every touch.
 * While it is up stock's own children are hidden (the analyser stops by itself), and put back as they were.
 *   base pass     the still part, only when something in it changed
 *   overlay pass  every frame (stock asks for it on this screen): pointers, values, the group's outline, the A / B list
 * Touch: a dial = its group goes on the four knobs (as the stock pad page); GrabA / GrabB = the snapshot; the header
 * button = the list, A or B there = the knobs switch to it at once (macro_recall).
 * Calls stock firmware and bank 2 only.
 */
#include <stdint.h>

#define STRIP_B2
#include "macro.h"
#include "mix.h"
#include "strip.h"

#define FN(addr) ((addr) | 1u)
typedef void (*fill_fn)(const int32_t *rect, int colour, void *canvas);
typedef void (*text_fn)(const char *s, const int32_t *rect, int colour, void *canvas);
typedef void (*line_fn)(const int32_t *from, const int32_t *to, int colour, void *canvas);
typedef void (*pix_fn)(void *canvas, unsigned x, unsigned y, int colour);
typedef float (*trig_fn)(float);
typedef void (*ctor_fn)(void *w);
typedef void (*child_fn)(void *view, void *w);
typedef int (*get_fn)(const void *store, unsigned param);
typedef void (*set_fn)(void *store, unsigned param, int value);
#define fw_fill       ((fill_fn)FN(0x0808ea22))
#define fw_text_small ((text_fn)FN(0x0808f23c))
#define fw_text_big   ((text_fn)FN(0x0808ee54))
#define fw_line       ((line_fn)FN(0x0808ea7e))
#define fw_pix        ((pix_fn)FN(0x0808f524))
#define fw_cos        ((trig_fn)FN(0x080c7958))      /* as stock's dial: x */
#define fw_sin        ((trig_fn)FN(0x080c7f4c))
#define fw_widget     ((ctor_fn)FN(0x080aec08))
#define fw_add_child  ((child_fn)FN(0x080aec44))
#define fw_get        ((get_fn)FN(0x08093e9c))
#define fw_set        ((set_fn)FN(0x08093ecc))
#define DIAL_BITS     ((const uint8_t *)0x080f05b4u) /* stock's dial: 24 rows of 28 bits in 4 bytes, the top one first */

#define SCREEN_EQ     0x36
#define SEEN_MS       150                            /* on screen this long after its last frame */
#define MSG_KNOB      0x32
#define COUNTS        12                             /* knob counts per 0.1 %: a full sweep as GTE's (about 12700) */
#define W_CHILD       0x18                           /* a view's first child; a child's next is + 0x20 */
#define W_NEXT        0x20
#define GUI_PTR       (*(uint8_t *const volatile *)0x24002e6cu)
#define GUI_HOLDER    0x280                          /* + 0x38 / + 0x39: redraw / full redraw wanted (theme.c) */

enum { C_NONE = 0, C_BAR = 1, C_BG = 2, C_TEXT = 3, C_PICK = 4, C_LIT = 5, C_DIM = 9, C_DIAL = 15 };

/* y goes up; the page is y 0 .. 219 */
#define STRIP_TOP     37                             /* the strip: y 0 .. 36, as stock's tabs */
#define HEAD_Y        182
#define HEAD_H        38
#define AB_W          62
#define MID_Y         40
#define MID_H         141
#define CELL_W        80
#define CELL_H        70

static const uint16_t val_id[MACROS] = {P_MACRO1, P_MACRO2, P_MACRO3, P_MACRO4,
                                        P_MACRO5, P_MACRO6, P_MACRO7, P_MACRO8};
static const char *const strip_names_mp[4] = {"GrabA", "GrabB", "Morph", "Trns"};
static const uint8_t knob_macro[4] = {0, 2, 1, 3};   /* stock's knob order: top-left, bottom-left, top-right, bottom-right */

static void box(int x, int y, int w, int h, int c, void *cv)
{
    int32_t r[4] = {x, y, w, h};
    if (w > 0 && h > 0)
        fw_fill(r, c, cv);
}

static void frame(int x, int y, int w, int h, int t, int c, void *cv)
{
    box(x, y, w, t, c, cv);
    box(x, y + h - t, w, t, c, cv);
    box(x, y, t, h, c, cv);
    box(x + w - t, y, t, h, c, cv);
}

static int len(const char *s)
{
    int n = 0;
    while (s[n])
        n++;
    return n;
}

static void big(const char *s, int cx, int y, int c, void *cv)
{
    int n = len(s) * 12;
    int32_t r[4] = {cx - n / 2, y, n, 16};
    fw_text_big(s, r, c, cv);
}

static void small(const char *s, int cx, int y, int c, void *cv)
{
    int n = len(s) * 6;
    int32_t r[4] = {cx - n / 2, y, n, 8};
    fw_text_small(s, r, c, cv);
}

static int value(int i)
{
    int v = fw_get(MIX_CELL, val_id[i]);
    return v < MACRO_MIN ? MACRO_MIN : v > MACRO_MAX ? MACRO_MAX : v;
}

/* macro i's cell: the left edge and the bottom */
static int cell_x(int i) { return (i & 1) * CELL_W + (i >> 2) * 2 * CELL_W; }
static int cell_y(int i) { return i & 2 ? MID_Y + 1 : MID_Y + 1 + CELL_H; }

static void draw_still(const struct macro_state *s, void *cv)
{
    static const char ab[3][4] = {"A/B", "A", "B"};
    box(0, 0, 320, HEAD_Y + HEAD_H, C_NONE, cv);     /* 0 = the page's own background, as stock clears */
    box(0, HEAD_Y, AB_W, HEAD_H, C_BAR, cv);
    box(AB_W + 1, HEAD_Y, 320 - AB_W - 1, HEAD_H, C_BAR, cv);
    big(ab[s->sel < 3 ? s->sel : 0], AB_W / 2, HEAD_Y + 11, C_TEXT, cv);
    big("MACROS", 160, HEAD_Y + 11, C_TEXT, cv);
    for (int i = 0; i < MACROS; i++) {
        char name[8] = {'M', 'A', 'C', 'R', 'O', ' ', (char)('1' + i), 0};
        int x = cell_x(i), y = cell_y(i);
        small(name, x + 40, y + 54, C_TEXT, cv);
        for (int row = 0; row < 24; row++)           /* stock's dial, pixel for pixel: its top row at the centre + 18 */
            for (int b = 0; b < 28; b++)
                if (DIAL_BITS[row * 4 + (b >> 3)] & (0x80u >> (b & 7)))
                    fw_pix(cv, (unsigned)(x + 26 + b), (unsigned)(y + 52 - row), C_DIAL);
        for (int k = 0; k < 3; k++)
            box(x + 60, y + 24 + 8 * k, 10, 7, C_BAR, cv);
    }
    for (int k = 0; k < 4; k++) {
        box(k * CELL_W, 0, CELL_W - (k < 3), STRIP_TOP, s->lit == k + 1 ? C_LIT : C_BAR, cv);
        big(strip_names_mp[k], k * CELL_W + 40, 10, k < 2 ? C_TEXT : C_DIM, cv);
    }
}

static void draw_live(const struct macro_state *s, void *cv)
{
    for (int i = 0; i < MACROS; i++) {
        int v = value(i), x = cell_x(i) + 40, y = cell_y(i) + 38, n = 0;
        float a = (1.0f - (float)v * (1.0f / MACRO_MAX)) * 4.712389f - 0.785398f;     /* stock's: 225 deg .. -45 deg */
        float c = fw_cos(a), d = fw_sin(a);
        int32_t from[2] = {x + (int)(14.0f * c), y + (int)(14.0f * d)}, to[2] = {x + (int)(4.0f * c), y + (int)(4.0f * d)};
        fw_line(from, to, C_DIAL, cv);
        char t[8];
        if (v >= 1000)
            t[n++] = '1';
        if (v >= 100)
            t[n++] = (char)('0' + v / 100 % 10);
        t[n++] = (char)('0' + v / 10 % 10);
        t[n++] = '.';
        t[n++] = (char)('0' + v % 10);
        t[n++] = '%';
        t[n] = 0;
        small(t, x, cell_y(i) + 18, C_TEXT, cv);
    }
    frame(s->right ? 160 : 0, MID_Y, 160, MID_H, 2, C_PICK, cv);
    if (s->list) {                                   /* under its button */
        box(0, HEAD_Y - 62, AB_W, 62, C_LIT, cv);
        for (int k = 0; k < 2; k++) {
            box(1, HEAD_Y - 31 - 30 * k, AB_W - 2, 29, s->sel == k + 1 ? C_LIT : C_BG, cv);
            big(k ? "B" : "A", AB_W / 2, HEAD_Y - 24 - 30 * k, C_TEXT, cv);
        }
    }
}

static struct macro_state *of(uint8_t *w)
{
    return (struct macro_state *)(void *)(w - __builtin_offsetof(struct macro_state, widget));
}

static void mp_draw(uint8_t *w, uint8_t *dc)         /* dc: base pass, overlay pass, canvas at + 4 */
{
    void *cv = *(void **)(void *)(dc + 4);
    if (dc[0])
        draw_still(of(w), cv);
    if (dc[1])
        draw_live(of(w), cv);
}

static uint8_t *mem_of(struct macro_state *s)
{
    return (uint8_t *)s - MACRO_OFFSET;
}

static void mp_down(uint8_t *w, const int32_t *pt)
{
    struct macro_state *s = of(w);
    int x = pt[0], y = pt[1];
    if (s->list) {                                   /* a pick, or a touch beside it shuts it */
        if (x < AB_W && y >= HEAD_Y - 61 && y < HEAD_Y) {
            s->sel = y >= HEAD_Y - 31 ? 1 : 2;
            macro_recall(mem_of(s), s->sel - 1u);
        }
        s->list = 0;
        s->dirty = 1;
        return;
    }
    if (y >= HEAD_Y) {
        s->list = x < AB_W;
    } else if (y >= MID_Y) {
        s->right = x >= 160;
        s->acc[0] = s->acc[1] = s->acc[2] = s->acc[3] = 0;
    } else if (y < STRIP_TOP && x < 2 * CELL_W) {
        unsigned k = x >= CELL_W;
        macro_grab(mem_of(s), k);
        s->sel = (uint8_t)(k + 1);                   /* the knobs are that snapshot now */
        s->lit = (uint8_t)(k + 1);
        s->dirty = 1;
    }
}

static void mp_up(uint8_t *w)
{
    struct macro_state *s = of(w);
    if (s->lit) {
        s->lit = 0;
        s->dirty = 1;
    }
}

static void nothing(void) {}
static int yes(void) { return 1; }

/* the widget's own methods over stock's base widget (0x080f0a38 read from a container's table: same slots) */
#define STOCK(a) ((const void *)FN(a))
static const void *const mp_vtable[18] = {
    (const void *)nothing, (const void *)mp_draw, (const void *)nothing, STOCK(0x080aebaa),       /* tick, draw, -, inside? */
    (const void *)mp_down, (const void *)nothing, (const void *)mp_up, (const void *)yes,         /* down, move, up, takes touch */
    STOCK(0x080a3714), STOCK(0x080a3316), STOCK(0x080aeb5e), STOCK(0x080a331a),                   /* rect, id, find, hide */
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

static void show(struct macro_state *s, uint8_t *view, int on)
{
    uint8_t *me = (uint8_t *)s->widget;
    unsigned bit = 0;
    if (on)
        s->kids = 0;
    for (uint8_t *c = *(uint8_t **)(void *)(view + W_CHILD); c && bit < 32; c = *(uint8_t **)(void *)(c + W_NEXT)) {
        if (c == me)
            continue;
        if (on && !c[W_HIDDEN]) {
            s->kids |= 1u << bit;
            strip_hide(c, 1);
        } else if (!on && s->kids >> bit & 1) {
            strip_hide(c, 0);
        }
        bit++;
    }
    me[W_HIDDEN] = !on;
    s->shown = (uint8_t)on;
    s->list = s->lit = 0;
    s->dirty = (uint8_t)on;
    redraw_all();
}

void mp_tick_b2(uint8_t *mem, uint8_t *view, uint8_t *flags)
{
    struct macro_state *s = macro_state_of(mem);
    uint32_t now = strip_now();
    uint8_t *me = (uint8_t *)s->widget;
    if (s->view != view) {
        fw_widget(me);
        s->widget[0] = (uint32_t)mp_vtable;
        int32_t *r = (int32_t *)(void *)(me + 4);
        r[0] = r[1] = 0;
        r[2] = 320;
        r[3] = HEAD_Y + HEAD_H;
        me[W_HIDDEN] = 1;
        fw_add_child(view, me);
        strip_front(view, me);
        s->view = view;
    }
    if (now - s->seen_ms > SEEN_MS && s->shown)      /* EQ again after another screen: EQ first, as stock */
        s->open = 0;
    s->seen_ms = now;
    if (s->open != s->shown)
        show(s, view, s->open);
    if (s->shown && s->dirty) {
        s->dirty = 0;
        flags[0] = 1;
    }
}

static int up(const struct macro_state *s)
{
    return s->view && s->open && strip_now() - s->seen_ms <= SEEN_MS;
}

int mp_fx_b2(uint8_t *mem, unsigned screen)
{
    struct macro_state *s = macro_state_of(mem);
    if (screen != SCREEN_EQ || !s->view || strip_now() - s->seen_ms > SEEN_MS)
        return 0;
    if (s->open)
        return 0;                                    /* on to stock's next screen; the next EQ tick shuts the page */
    s->open = 1;
    return 1;
}

int mp_back_b2(uint8_t *mem)
{
    struct macro_state *s = macro_state_of(mem);
    if (!up(s))
        return 0;
    if (s->list)
        s->list = 0;
    else
        s->open = 0;
    return 1;
}

int mp_note_b2(uint8_t *mem, uint8_t *view, const uint16_t *msg)
{
    struct macro_state *s = macro_state_of(mem);
    unsigned k = msg[6];
    if (msg[0] != MSG_KNOB || s->view != view || !s->shown || k > 3)
        return 0;
    int acc = s->acc[k] + (int16_t)msg[8], steps = acc / COUNTS;
    s->acc[k] = (int16_t)(acc - steps * COUNTS);
    if (steps) {
        int i = knob_macro[k] + (s->right ? 4 : 0), v = value(i) + steps;
        fw_set(MIX_CELL, val_id[i], v < MACRO_MIN ? MACRO_MIN : v > MACRO_MAX ? MACRO_MAX : v);
    }
    return 1;
}

int mp_title_b2(uint8_t *mem, uint8_t *info, int on_eq)
{
    static const char t[] = "Macros";
    struct macro_state *s = macro_state_of(mem);
    if (!on_eq || !s->shown)
        return 0;
    for (unsigned n = 0; n < sizeof t; n++)
        info[8 + n] = (uint8_t)t[n];
    return 1;
}
