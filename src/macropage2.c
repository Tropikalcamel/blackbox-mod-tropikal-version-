/*
 * The Macros page (bank 2; macropage.c has the hooks).  Roi's layout:
 *   header:  A/B button | "MACROS" | Trns box (top right)
 *   body:    eight dials in two groups of four
 *   strip:   GrabA | crossfader (A..B) | GrabB
 *
 * Stage 2 crossfader (2026-12-10):
 *   - Manual fader blends all 8 macros between snapshot A and B.
 *   - Trns box = auto-crossfade time (global setting, bars).
 *   - A/B header: instant recall; fader jumps to match.
 *   - Fader disabled until both A and B have been grabbed.
 *   - Auto-glide: A/B header pick starts timed fade via macro_morph; fader follows.
 *
 * One widget, child of EQ view.  Bank 2 only.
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
#define fw_cos        ((trig_fn)FN(0x080c7958))
#define fw_sin        ((trig_fn)FN(0x080c7f4c))
#define fw_widget     ((ctor_fn)FN(0x080aec08))
#define fw_add_child  ((child_fn)FN(0x080aec44))
#define fw_get        ((get_fn)FN(0x08093e9c))
#define fw_set        ((set_fn)FN(0x08093ecc))
#define DIAL_BITS     ((const uint8_t *)0x080f05b4u)
#define SETTINGS      ((void *)(0x24020088u + 0x8c90u))        /* app: global settings store */

#define SCREEN_EQ     0x36
#define SEEN_MS       150
#define MSG_KNOB      0x32
#define COUNTS        12
#define W_CHILD       0x18
#define W_NEXT        0x20
#define W_HIDDEN      0x30
#define GUI_PTR       (*(uint8_t *const volatile *)0x24002e6cu)
#define GUI_HOLDER    0x280

enum { C_NONE = 0, C_BAR = 1, C_BG = 2, C_TEXT = 3, C_PICK = 4, C_LIT = 5, C_DIM = 9, C_DIAL = 15 };

#define STRIP_TOP     37
#define HEAD_Y        182
#define HEAD_H        38
#define AB_W          62
#define TRNS_W        70
#define MID_Y         40
#define MID_H         141
#define CELL_W        80
#define CELL_H        70

/* Macro Matrix popup geometry (bottom-up coordinates: y=0 bottom, y=220 below title bar) */
#define MAT_W         248
#define MAT_HDR_H     18
#define MAT_ROW_H     22
#define MAT_H         (MAT_HDR_H + MACRO_SLOTS * MAT_ROW_H + 6)
#define MAT_X         ((320 - MAT_W) / 2)
#define MAT_Y         ((220 - MAT_H) / 2)

void strip_text_8x12(int x, int y, const char *s, int col, void *cv); /* strip2.c, bank 2 */

/* crossfader geometry inside the strip */
#define XF_X0         (CELL_W + 8)
#define XF_X1         (3 * CELL_W - 8)
#define XF_Y          (STRIP_TOP / 2)
#define XF_HW         6
#define XF_HH         12

/* Trns values: beats (8=2bar, 16=4bar, 32=8bar, 64=16bar, 128=32bar) */
#define TRNS_N        5
#define TRNS_DEF      2
static const uint8_t  trns_beats[TRNS_N]  __attribute__((used)) = {8, 16, 32, 64, 128};
static const char *const trns_labels[TRNS_N] = {"2bar", "4bar", "8bar", "16br", "32br"};

static const uint16_t val_id[MACROS] = {P_MACRO1, P_MACRO2, P_MACRO3, P_MACRO4,
                                        P_MACRO5, P_MACRO6, P_MACRO7, P_MACRO8};
static const uint8_t knob_macro[4] = {0, 2, 1, 3};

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

static int cell_x(int i) { return (i & 1) * CELL_W + (i >> 2) * 2 * CELL_W; }
static int cell_y(int i) { return i & 2 ? MID_Y + 1 : MID_Y + 1 + CELL_H; }

/* check whether both A and B have been grabbed at least once */
static void xf_check(struct macro_state *s)
{
    int a = macro_snap(0, 0);
    int b = macro_snap(0, 1);
    s->xf_ok = (a >= 0 && b >= 0) ? 1 : 0;
}

/* apply crossfader position: blend all 8 macros between A and B */
static void xf_apply(struct macro_state *s, int pos)
{
    if (!s->xf_ok)
        return;
    s->xfade = (int16_t)(pos < 0 ? 0 : pos > 1000 ? 1000 : pos);
    for (int i = 0; i < MACROS; i++) {
        int a = macro_snap(i, 0);
        int b = macro_snap(i, 1);
        if (a < 0 || b < 0)
            continue;
        int v = a + (b - a) * s->xfade / 1000;
        if (v < MACRO_MIN) v = MACRO_MIN;
        if (v > MACRO_MAX) v = MACRO_MAX;
        fw_set(MIX_CELL, val_id[i], v);
    }
}

/* fader handle x from xfade position (0..1000) */
static int xf_px(int pos)
{
    return XF_X0 + (XF_X1 - XF_X0) * pos / 1000;
}

static void draw_fader_handle(const struct macro_state *s, void *cv)
{
    if (!s->xf_ok)
        return;
    int hx = xf_px(s->xfade);
    box(hx - XF_HW, XF_Y - XF_HH, XF_HW * 2, XF_HH * 2, C_PICK, cv);
    frame(hx - XF_HW, XF_Y - XF_HH, XF_HW * 2, XF_HH * 2, 1, C_TEXT, cv);
}

static void draw_still(const struct macro_state *s, void *cv)
{
    static const char ab[3][4] = {"A/B", "A", "B"};
    box(0, 0, 320, HEAD_Y + HEAD_H, C_NONE, cv);

    /* header: A/B button | MACROS | Trns box */
    box(0, HEAD_Y, AB_W, HEAD_H, C_BAR, cv);
    box(AB_W + 1, HEAD_Y, 320 - AB_W - 1 - TRNS_W - 1, HEAD_H, C_BAR, cv);
    box(320 - TRNS_W, HEAD_Y, TRNS_W, HEAD_H, C_BAR, cv);
    big(ab[s->sel < 3 ? s->sel : 0], AB_W / 2, HEAD_Y + 11, C_TEXT, cv);
    big("MACROS", (AB_W + 320 - TRNS_W) / 2, HEAD_Y + 11, C_TEXT, cv);
    small("Trns", 320 - TRNS_W / 2, HEAD_Y + 5, C_DIM, cv);
    { unsigned ti = (unsigned)fw_get(SETTINGS, P_TRNS);
      small(trns_labels[ti < TRNS_N ? ti : TRNS_DEF], 320 - TRNS_W / 2, HEAD_Y + 22, C_TEXT, cv); }

    /* dials */
    for (int i = 0; i < MACROS; i++) {
        char name[8] = {'M', 'A', 'C', 'R', 'O', ' ', (char)('1' + i), 0};
        int x = cell_x(i), y = cell_y(i);
        small(name, x + 40, y + 54, C_TEXT, cv);
        for (int row = 0; row < 24; row++)
            for (int b = 0; b < 28; b++)
                if (DIAL_BITS[row * 4 + (b >> 3)] & (0x80u >> (b & 7)))
                    fw_pix(cv, (unsigned)(x + 26 + b), (unsigned)(y + 52 - row), C_DIAL);
        for (int k = 0; k < 3; k++)
            box(x + 60, y + 24 + 8 * k, 10, 7, C_BAR, cv);
    }

    /* strip: GrabA | fader track | GrabB */
    box(0, 0, CELL_W, STRIP_TOP, s->lit == 1 ? C_LIT : C_BAR, cv);
    big("GrabA", CELL_W / 2, 10, C_TEXT, cv);
    box(3 * CELL_W, 0, CELL_W, STRIP_TOP, s->lit == 2 ? C_LIT : C_BAR, cv);
    big("GrabB", 3 * CELL_W + CELL_W / 2, 10, C_TEXT, cv);

    /* fader track between GrabA and GrabB */
    box(CELL_W, 0, 2 * CELL_W, STRIP_TOP, C_BG, cv);
    if (s->xf_ok) {
        box(XF_X0, XF_Y - 1, XF_X1 - XF_X0, 2, C_DIM, cv);
        small("A", XF_X0 - 8, XF_Y - 4, C_DIM, cv);
        small("B", XF_X1 + 3, XF_Y - 4, C_DIM, cv);
    } else {
        small("A/B to enable", (XF_X0 + XF_X1) / 2, XF_Y - 4, C_DIM, cv);
    }
}

static void fmt_mat_row(char *buf, int row, const struct macro_slot *sl)
{
    /* 24 chars: "1: SEQ  1  CC 074   +65%" or "3: FX1     PAD  3   +80%" or "6: Off     ---        0%" */
    for (int i = 0; i < 24; i++)
        buf[i] = ' ';
    buf[24] = '\0';
    buf[0] = (char)('1' + row);
    buf[1] = ':';

    if (sl->dst == MACRO_DST_OFF) {
        buf[3] = 'O'; buf[4] = 'f'; buf[5] = 'f';
        buf[11] = '-'; buf[12] = '-'; buf[13] = '-';
    } else if (sl->dst >= MACRO_DST_SEQ1 && sl->dst <= MACRO_DST_SEQ16) {
        unsigned sq = sl->dst;
        buf[3] = 'S'; buf[4] = 'E'; buf[5] = 'Q';
        if (sq >= 10) buf[7] = (char)('0' + sq / 10);
        buf[8] = (char)('0' + sq % 10);
        unsigned cc = sl->num & 0x7fu;
        buf[11] = 'C'; buf[12] = 'C';
        buf[14] = (char)('0' + cc / 100);
        buf[15] = (char)('0' + (cc / 10) % 10);
        buf[16] = (char)('0' + cc % 10);
    } else {
        buf[3] = 'F'; buf[4] = 'X';
        buf[5] = (sl->dst == MACRO_DST_FX2) ? '2' : '1';
        unsigned pd = (sl->num & 15u) + 1u;
        buf[11] = 'P'; buf[12] = 'A'; buf[13] = 'D';
        if (pd >= 10) buf[15] = (char)('0' + pd / 10);
        buf[16] = (char)('0' + pd % 10);
    }

    int pct = sl->amt / 10;
    char tmp[8];
    int n = 0;
    if (pct > 0)
        tmp[n++] = '+';
    else if (pct < 0) {
        tmp[n++] = '-';
        pct = -pct;
    }
    if (pct >= 100) {
        tmp[n++] = (char)('0' + (pct / 100) % 10);
        tmp[n++] = (char)('0' + (pct / 10) % 10);
        tmp[n++] = (char)('0' + pct % 10);
    } else if (pct >= 10) {
        tmp[n++] = (char)('0' + pct / 10);
        tmp[n++] = (char)('0' + pct % 10);
    } else {
        tmp[n++] = (char)('0' + pct);
    }
    tmp[n++] = '%';
    int start = 24 - n;
    for (int i = 0; i < n; i++)
        buf[start + i] = tmp[i];
}

static void draw_matrix(const struct macro_matrix *mm, void *cv)
{
    box(MAT_X, MAT_Y, MAT_W, MAT_H, C_BG, cv);
    frame(MAT_X, MAT_Y, MAT_W, MAT_H, 2, C_LIT, cv);

    /* Header at top of popup (bottom-up: MAT_Y + MAT_H - 2 - MAT_HDR_H) */
    int hy = MAT_Y + MAT_H - 2 - MAT_HDR_H;
    box(MAT_X + 2, hy, MAT_W - 4, MAT_HDR_H, C_BAR, cv);
    box(MAT_X + 2, hy - 1, MAT_W - 4, 1, C_LIT, cv);
    char hdr[10] = "MACRO 1";
    hdr[6] = (char)('1' + (mm->mac & 7u));
    strip_text_8x12(MAT_X + 10, hy + 3, hdr, C_LIT, cv);
    strip_text_8x12(MAT_X + 82, hy + 3, "DST", C_DIM, cv);
    strip_text_8x12(MAT_X + 138, hy + 3, "NUM", C_DIM, cv);
    strip_text_8x12(MAT_X + 196, hy + 3, "AMT", C_DIM, cv);

    for (int i = 0; i < MACRO_SLOTS; i++) {
        int ry = hy - 1 - (i + 1) * MAT_ROW_H + 1;
        int rx = MAT_X + 4, rw = MAT_W - 8, rh = MAT_ROW_H - 2;
        const struct macro_slot *sl = &mm->slots[mm->mac & 7u][i];
        int is_sel = (i == (int)mm->sel);
        int bg = is_sel ? C_PICK : C_BAR;
        int fg = is_sel ? C_BG : (sl->dst == MACRO_DST_OFF ? C_DIM : C_TEXT);
        box(rx, ry, rw, rh, bg, cv);
        char line[26];
        fmt_mat_row(line, i, sl);
        int tx = rx + (rw - 24 * 8) / 2;
        int ty = ry + (rh - 12) / 2;
        strip_text_8x12(tx, ty, line, fg, cv);
    }
}

static void draw_live(const struct macro_state *s, void *cv)
{
    for (int i = 0; i < MACROS; i++) {
        int v = value(i), x = cell_x(i) + 40, y = cell_y(i) + 38, n = 0;
        float a = (1.0f - (float)v * (1.0f / MACRO_MAX)) * 4.712389f - 0.785398f;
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
    draw_fader_handle(s, cv);
    if (s->list) {
        box(0, HEAD_Y - 62, AB_W, 62, C_LIT, cv);
        for (int k = 0; k < 2; k++) {
            box(1, HEAD_Y - 31 - 30 * k, AB_W - 2, 29, s->sel == k + 1 ? C_LIT : C_BG, cv);
            big(k ? "B" : "A", AB_W / 2, HEAD_Y - 24 - 30 * k, C_TEXT, cv);
        }
    }
    const struct macro_matrix *mm = (const struct macro_matrix *)((const uint8_t *)s - MACRO_OFFSET + MACRO_MAT_OFFSET);
    if (mm->magic == MACRO_MAT_MAGIC && mm->open)
        draw_matrix(mm, cv);
}

static struct macro_state *of(uint8_t *w)
{
    return (struct macro_state *)(void *)(w - __builtin_offsetof(struct macro_state, widget));
}

static void mp_draw(uint8_t *w, uint8_t *dc)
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
    uint8_t *mem = mem_of(s);
    int x = pt[0], y = pt[1];
    struct macro_matrix *mm = macro_matrix_of(mem);

    if (mm && mm->open) {
        if (x >= MAT_X && x < MAT_X + MAT_W && y >= MAT_Y && y < MAT_Y + MAT_H) {
            int hy = MAT_Y + MAT_H - 2 - MAT_HDR_H;
            if (y < hy - 1) {
                int row = (hy - 2 - y) / MAT_ROW_H;
                if (row >= 0 && row < MACRO_SLOTS) {
                    mm->sel = (uint8_t)row;
                    s->dirty = 1;
                }
            }
        } else {
            mm->open = 0;
            s->dirty = 1;
        }
        return;
    }

    if (s->list) {
        if (x < AB_W && y >= HEAD_Y - 61 && y < HEAD_Y) {
            s->sel = y >= HEAD_Y - 31 ? 1 : 2;
            xf_check(s);
            s->xf_from = s->xfade;
            unsigned ti = (unsigned)fw_get(SETTINGS, P_TRNS);
            if (ti >= TRNS_N) ti = TRNS_DEF;
            macro_morph(mem, s->sel - 1u, (float)trns_beats[ti]);
        }
        s->list = 0;
        s->dirty = 1;
        return;
    }

    if (y >= HEAD_Y) {
        if (x < AB_W) {
            s->list = 1;
        } else if (x >= 320 - TRNS_W) {
            { unsigned ti = ((unsigned)fw_get(SETTINGS, P_TRNS) + 1) % TRNS_N;
              fw_set(SETTINGS, P_TRNS, (int)ti); }
            s->dirty = 1;
        }
    } else if (y >= MID_Y) {
        s->right = x >= 160;
        s->acc[0] = s->acc[1] = s->acc[2] = s->acc[3] = 0;
        if (mm) {
            int col = (x / CELL_W) & 1;
            int bot = y < MID_Y + 1 + CELL_H;
            mm->mac = (uint8_t)((s->right ? 4 : 0) + (bot ? 2 : 0) + col);
        }
    } else if (y < STRIP_TOP) {
        if (x < CELL_W) {
            macro_grab(mem, 0);
            s->sel = 1;
            s->lit = 1;
            xf_check(s);
            s->dirty = 1;
        } else if (x >= 3 * CELL_W) {
            macro_grab(mem, 1);
            s->sel = 2;
            s->lit = 2;
            xf_check(s);
            s->dirty = 1;
        } else if (s->xf_ok) {
            int px = x - XF_X0;
            int range = XF_X1 - XF_X0;
            int pos = px * 1000 / (range > 1 ? range : 1);
            if (pos < 0) pos = 0;
            if (pos > 1000) pos = 1000;
            s->xf_drag = 1;
            xf_apply(s, pos);
            s->dirty = 1;
        }
    }
}

static void mp_move(uint8_t *w, const int32_t *pt)
{
    struct macro_state *s = of(w);
    if (!s->xf_drag || !s->xf_ok)
        return;
    int x = pt[0];
    int px = x - XF_X0;
    int range = XF_X1 - XF_X0;
    int pos = px * 1000 / (range > 1 ? range : 1);
    if (pos < 0) pos = 0;
    if (pos > 1000) pos = 1000;
    xf_apply(s, pos);
    s->dirty = 1;
}

static void mp_up(uint8_t *w)
{
    struct macro_state *s = of(w);
    if (s->xf_drag) {
        s->xf_drag = 0;
        s->dirty = 1;
    }
    if (s->lit) {
        s->lit = 0;
        s->dirty = 1;
    }
}

static void nothing(void) {}
static int yes(void) { return 1; }

#define STOCK(a) ((const void *)FN(a))
static const void *const mp_vtable[18] = {
    (const void *)nothing, (const void *)mp_draw, (const void *)nothing, STOCK(0x080aebaa),
    (const void *)mp_down, (const void *)mp_move, (const void *)mp_up, (const void *)yes,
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
    s->xf_drag = 0;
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
    if (now - s->seen_ms > SEEN_MS && s->shown)
        s->open = 0;
    s->seen_ms = now;
    if (s->open != s->shown)
        show(s, view, s->open);
    if (s->shown && s->run && !s->xf_drag) {
        int target = s->sel == 1 ? 0 : 1000;
        int pos = s->xf_from + (int)((float)(target - s->xf_from) * s->pos);
        if (pos < 0) pos = 0;
        if (pos > 1000) pos = 1000;
        s->xfade = (int16_t)pos;
        if (s->pos >= 1.0f)
            s->xfade = (int16_t)target;
        flags[1] = 1;
    }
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
        return 0;
    s->open = 1;
    return 1;
}

int mp_back_b2(uint8_t *mem, unsigned key)
{
    struct macro_state *s = macro_state_of(mem);
    if (!up(s))
        return 0;
    struct macro_matrix *mm = macro_matrix_of(mem);
    if (key == 0x0cu) {                                  /* INFO: toggle Macro Matrix popup */
        if (mm) {
            mm->open = !mm->open;
            mm->acc[0] = mm->acc[1] = mm->acc[2] = mm->acc[3] = 0;
            s->list = 0;
            s->dirty = 1;
        }
        return 1;
    }
    if (mm && mm->open) {
        mm->open = 0;
        s->dirty = 1;
    } else if (s->list) {
        s->list = 0;
    } else {
        s->open = 0;
    }
    return 1;
}

int mp_note_b2(uint8_t *mem, uint8_t *view, const uint16_t *msg)
{
    struct macro_state *s = macro_state_of(mem);
    unsigned k = msg[6];
    if (msg[0] != MSG_KNOB || s->view != view || !s->shown || k > 3)
        return 0;
    struct macro_matrix *mm = macro_matrix_of(mem);
    if (mm && mm->open) {
        struct macro_slot *sl = &mm->slots[mm->mac & 7u][mm->sel & 7u];
        int per = (k == 3) ? 100 : (k == 2 && sl->dst >= MACRO_DST_SEQ1 && sl->dst <= MACRO_DST_SEQ16) ? 150 : 400;
        int acc = mm->acc[k] + (int16_t)msg[8], steps = acc / per;
        mm->acc[k] = (int16_t)(acc - steps * per);
        if (!steps)
            return 1;
        if (k == 0) {                                    /* Knob 1 (TL): Slot 1..8 */
            int r = (int)mm->sel + steps;
            mm->sel = (uint8_t)(r < 0 ? 0 : r >= MACRO_SLOTS ? MACRO_SLOTS - 1 : r);
        } else if (k == 1) {                             /* Knob 2 (BL): DST */
            int d = (int)sl->dst + steps;
            sl->dst = (uint8_t)(d < 0 ? 0 : d >= MACRO_DST_COUNT ? MACRO_DST_COUNT - 1 : d);
            if (sl->dst >= MACRO_DST_SEQ1 && sl->dst <= MACRO_DST_SEQ16) {
                if (sl->num > 127) sl->num = 127;
                if (sl->amt < 0) sl->amt = 0;            /* CC is unipolar positive (0..+100%) */
            } else if (sl->dst == MACRO_DST_FX1 || sl->dst == MACRO_DST_FX2) {
                if (sl->num > 15) sl->num = 15;
            }
            mm->cc_last[mm->mac & 7u][mm->sel & 7u] = -1;
        } else if (k == 2) {                             /* Knob 3 (TR): NUM (CC 0..127 or PAD 0..15) */
            if (sl->dst >= MACRO_DST_SEQ1 && sl->dst <= MACRO_DST_SEQ16) {
                int n = (int)sl->num + steps;
                sl->num = (uint8_t)(n < 0 ? 0 : n > 127 ? 127 : n);
                mm->cc_last[mm->mac & 7u][mm->sel & 7u] = -1;
            } else if (sl->dst == MACRO_DST_FX1 || sl->dst == MACRO_DST_FX2) {
                int n = (int)sl->num + steps;
                sl->num = (uint8_t)(n < 0 ? 0 : n > 15 ? 15 : n);
            }
        } else if (k == 3) {                             /* Knob 4 (BR): AMT (step 10 = 1%) */
            int min_a = (sl->dst == MACRO_DST_FX1 || sl->dst == MACRO_DST_FX2) ? -MACRO_MAX : 0;
            int a = (int)sl->amt + steps * 10;
            sl->amt = (int16_t)(a < min_a ? min_a : a > MACRO_MAX ? MACRO_MAX : a);
        }
        s->dirty = 1;
        return 1;
    }
    int acc = s->acc[k] + (int16_t)msg[8], steps = acc / COUNTS;
    s->acc[k] = (int16_t)(acc - steps * COUNTS);
    if (steps) {
        int i = knob_macro[k] + (s->right ? 4 : 0), v = value(i) + steps;
        fw_set(MIX_CELL, val_id[i], v < MACRO_MIN ? MACRO_MIN : v > MACRO_MAX ? MACRO_MAX : v);
        if (mm)
            mm->mac = (uint8_t)i;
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
