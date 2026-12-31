/*
 * The Automate screens. Bank 2. The piano roll's per-frame tick (pianostrip2.c) comes here, before Euclid's and
 * Drum's. Opened from the "..." menu's AUTO row, which has been there, dim, since FOL 1e. See autopage.h.
 *
 * Page, native 320 x 240, y down. Stock's header (y 0 .. 57) stays, so A - D still pick the pattern:
 *  TABLE   y 58 .. 74  the column heads, y 76 .. 200 up to five rows (number, target, type, a thumbnail of the
 *                      curve), y 202 .. 212 the hint, y 214 .. 239 Open / Remove / Import / Back
 *  CURVE   y 58 .. 74  Row n, the target, Draw or Step; y 76 .. 90 the page bar; y 92 .. 186 the curve, 16 steps
 *                      wide with the playhead on it; y 188 .. 211 the eight knob readouts; y 214 .. 239 the strip
 * Touch: a table row lights it, the four boxes act, and in the curve area a finger draws (Draw: the point under
 * it; Step: the whole step).
 */
#include <stdint.h>

#define STRIP_B2
#include "strip.h"
#include "autopage.h"

#pragma GCC optimize("Os", "no-tree-loop-distribute-patterns")

#define FN(addr) ((addr) | 1u)
typedef void (*fill_fn)(const int32_t *rect, int colour, void *canvas);
typedef void (*text_fn)(const char *s, const int32_t *rect, int colour, void *canvas);
typedef void (*ctor_fn)(void *w);
typedef void (*child_fn)(void *view, void *w);
typedef int (*cell_param_fn)(const uint8_t *cell, unsigned param);
typedef uint8_t *(*cell_fn)(uint8_t *app, const void *ref, unsigned layer);
typedef void (*unbind_fn)(uint8_t *panel);
typedef uint8_t *(*heap_alloc_fn)(uint32_t bytes);
#define fw_fill       ((fill_fn)FN(0x0808ea22))
#define fw_text_small ((text_fn)FN(0x0808f23c))
#define fw_text_big   ((text_fn)FN(0x0808ee54))
#define fw_widget     ((ctor_fn)FN(0x080aec08))
#define fw_add_child  ((child_fn)FN(0x080aec44))
#define fw_cell       ((cell_fn)FN(0x08097ce8))
#define fw_cell_param ((cell_param_fn)FN(0x08093e9c))
#define fw_unbind     ((unbind_fn)FN(0x080ab034))
#define fw_heap_alloc ((heap_alloc_fn)FN(0x08044404))

#define APP           ((uint8_t *)0x24020088u)
#define SETTING_REG   (*(uint8_t *const volatile *)0x2401f4fcu)   /* 28 B an id; the label is at + 4 (ADDRESSES s14) */
#define REG_ENTRY     28u
#define POOL_LOW      (*(volatile uint32_t *)0x2400008cu)
#define POOL_HIGH     (*(volatile uint32_t *)0x24000088u)
#define AUTO_PTR      (0x56800u + 0x37730u)                       /* REGISTRY.md: the block's address */
#define DYN_RESERVE_B 0x100000u
#define VIEW_SEQ      0xb494
#define VIEW_MENU     0xbc10
#define VIEW_PANEL    0x10d30
#define VIEW_PAT_LIST 0xcf20
#define VIEW_MODE_LIST 0xe2d0
#define W_CHILD       0x18
#define W_NEXT        0x20
#define W_DIRTY_OVER  0x32
#define GUI_PTR       (*(uint8_t *const volatile *)0x24002e6cu)
#define GUI_HOLDER    0x280
#define MSG_KNOB      0x32
#define P_LAYER       0xc0
#define P_MODE        0xb7
#define P_SEQ_LEN     0x5d                                        /* steps in the pattern (clamped 1 .. 0x200) */
#define COUNTS        400
#define PAGE_H        182
enum { C_BAR = 1, C_TEXT = 3, C_ORANGE = 4, C_BLUE = 5, C_GREEN = 11, C_DIM = 9, C_CELL = 16, C_YELLOW = 20,
       C_CYAN = 23 };
#define BLACK         14

/* the four boxes of the bottom strip */
#define BTN_Y         214
#define BTN_H         26
#define BTN_W         80
/* the curve area */
#define CV_Y          92
#define CV_H          95
#define CV_X          0
#define CV_W          320

struct ref { uint32_t tag; uint16_t id, _r; };

/* ---- drawing, in y down ---- */

static void rect(int x, int yd, int w, int h, int c, void *cv)
{
    int32_t r[4] = {x, 240 - yd - h, w, h};
    if (w > 0 && h > 0)
        fw_fill(r, c, cv);
}

static void text(int x, int yd, int w, int h, const char *s, int c, void *cv, int big)
{
    int32_t r[4] = {x, 240 - yd - h, w, h};
    if (big)
        fw_text_big(s, r, c, cv);
    else
        fw_text_small(s, r, c, cv);
}

static char *num(char *p, int v)
{
    char t[12];
    int n = 0, neg = v < 0;
    unsigned u = (unsigned)(neg ? -v : v);
    do { t[n++] = (char)('0' + u % 10u); u /= 10u; } while (u);
    if (neg)
        *p++ = '-';
    while (n)
        *p++ = t[--n];
    *p = 0;
    return p;
}

static char *put(char *p, const char *s)
{
    while (*s)
        *p++ = *s++;
    *p = 0;
    return p;
}

/* ---- the pool ---- */

static uint32_t irq_off(void)
{
    uint32_t pm;
    __asm volatile("mrs %0, primask\n\tcpsid i" : "=r"(pm) : : "memory");
    return pm;
}

static void irq_restore(uint32_t pm)
{
    __asm volatile("msr primask, %0" : : "r"(pm) : "memory");
}

/* The GUI task takes the block itself, as dyn_poll does: interrupts off for the few instructions the heap's edge
   takes to move, and only if DYN_RESERVE is still free afterwards. */
struct auto_pool *auto_pool_get(uint8_t *mem, int make)
{
    volatile uint32_t *slot = (volatile uint32_t *)(mem + AUTO_PTR);
    struct auto_pool *p = (struct auto_pool *)(uintptr_t)*slot;
    if (p || !make)
        return p;
    uint32_t pm = irq_off();
    uint32_t lo = POOL_LOW, top = POOL_HIGH;
    if (!*slot && top > lo && top - lo >= AUTO_POOL_BYTES + 0x20u + DYN_RESERVE_B) {
        uint8_t *b = fw_heap_alloc(AUTO_POOL_BYTES);
        if (b) {
            *slot = (uint32_t)(uintptr_t)b;
            p = (struct auto_pool *)b;
        }
    }
    irq_restore(pm);
    if (p && p->magic != AUTO_MAGIC)
        auto_pool_start(p);
    return p;
}

static struct auto_page *page_of(uint8_t *mem)
{
    return (struct auto_page *)(mem + AUTO_PG_OFFSET);
}

/* ---- names ---- */

static const char *label_of(unsigned id)
{
    const uint8_t *reg = SETTING_REG;
    if (!reg || id >= 500u)
        return 0;
    const char *s = *(const char *const *)(const void *)(reg + id * REG_ENTRY + 4u);
    if ((uint32_t)(uintptr_t)s < 0x08000000u)
        return 0;
    return s;
}

static void row_name(const struct auto_row *r, char *out)
{
    char *p = out;
    if (r->kind == AUTO_K_RUBATO) {
        put(p, "N:D / Time  rubato");
        return;
    }
    if (r->kind == AUTO_K_MACRO) {
        p = put(p, "Macro ");
        num(p, (int)r->target + 1);
        return;
    }
    if (r->kind == AUTO_K_CC) {
        p = put(p, "CC ");
        num(p, (int)r->target);
        return;
    }
    const char *nm = label_of(r->target);
    if (nm) {
        int n = 0;
        while (nm[n] && n < 13) {
            p[n] = nm[n] == ':' ? ' ' : nm[n];
            n++;
        }
        while (n && p[n - 1] == ' ')
            n--;
        p[n] = 0;
        p += n;
    } else {
        p = put(p, "Set ");
        p = num(p, (int)r->target);
    }
    p = put(p, "  pad ");
    num(p, (int)r->pad + 1);
}

/* ---- the table screen ---- */

static void thumb(const struct auto_pool *pl, const struct auto_row *r, int x, int yd, int w, int h, void *cv)
{
    rect(x, yd, w, h, C_CELL, cv);
    for (int i = 0; i < w; i++) {
        unsigned step = (unsigned)i * AUTO_STEPS / (unsigned)w;
        unsigned pt = ((unsigned)i * AUTO_STEPS * AUTO_PTS / (unsigned)w) % AUTO_PTS;
        unsigned v = auto_point(pl, r, AUTO_STEPS, step, pt);
        int top = (int)((255u - v) * (unsigned)(h - 2) / 255u);
        rect(x + i, yd + 1 + top, 1, h - 1 - top, C_BLUE, cv);
    }
}

static void draw_table(struct auto_page *pg, struct auto_pool *pl, void *cv)
{
    rect(0, 58, 320, 182, C_BAR, cv);
    rect(0, 58, 320, 17, C_CELL, cv);
    text(4, 61, 16, 12, "#", C_TEXT, cv, 0);
    text(28, 61, 90, 12, "Target", C_TEXT, cv, 0);
    text(180, 61, 60, 12, "Type", C_TEXT, cv, 0);
    text(236, 61, 60, 12, "Curve", C_TEXT, cv, 0);
    unsigned n = pl ? auto_rows_of(pl, pg->key) : 0u;
    for (unsigned i = 0; i < 5u; i++) {
        int yd = 76 + 25 * (int)i;
        if (i >= n)
            break;
        struct auto_row *r = auto_find(pl, pg->key, i);
        if (!r)
            continue;
        int lit = i == pg->sel;
        rect(0, yd, 320, 24, lit ? C_BLUE : C_BAR, cv);
        char buf[40];
        num(buf, (int)i);
        text(4, yd + 5, 20, 14, buf, C_TEXT, cv, 0);
        row_name(r, buf);
        text(28, yd + 5, 150, 14, buf, C_TEXT, cv, 0);
        text(180, yd + 5, 54, 14, r->type ? "Step" : "Draw", r->type ? C_TEXT : C_YELLOW, cv, 0);
        thumb(pl, r, 236, yd + 3, 80, 18, cv);
    }
    if (!n)
        text(28, 110, 280, 14, "no rows yet", C_DIM, cv, 0);
    text(10, 202, 300, 11, "rows are added by sending a parameter to Automate", C_TEXT, cv, 0);
    static const char *const names[4] = {"Open", "Remove", "Import", "Back"};
    for (int i = 0; i < 4; i++) {
        rect(i * BTN_W, BTN_Y, BTN_W - 1, BTN_H, C_CELL, cv);
        text(i * BTN_W + 4, BTN_Y + 7, BTN_W - 8, 14, names[i], C_TEXT, cv, 0);
    }
}

/* ---- the curve screen ---- */

static void draw_curve(struct auto_page *pg, struct auto_pool *pl, void *cv)
{
    struct auto_row *r = pl ? auto_find(pl, pg->key, pg->row) : 0;
    rect(0, 58, 320, 182, C_BAR, cv);
    rect(0, 58, 320, 17, C_CELL, cv);
    char buf[40], *p;
    p = put(buf, "Row ");
    num(p, (int)pg->row);
    text(4, 61, 56, 12, buf, C_TEXT, cv, 0);
    if (r) {
        row_name(r, buf);
        text(70, 61, 180, 12, buf, C_TEXT, cv, 0);
        text(264, 61, 52, 12, r->type ? "Step" : "Draw", C_YELLOW, cv, 0);
    }
    /* the page bar */
    unsigned pages = (pg->len + AUTO_PAGE_STEPS - 1u) / AUTO_PAGE_STEPS;
    if (!pages)
        pages = 1u;
    text(4, 78, 24, 12, "<<", C_TEXT, cv, 0);
    text(296, 78, 24, 12, ">>", C_TEXT, cv, 0);
    p = put(buf, "Steps ");
    p = num(p, (int)(pg->page * AUTO_PAGE_STEPS + 1u));
    p = put(p, "-");
    num(p, (int)(pg->page * AUTO_PAGE_STEPS + AUTO_PAGE_STEPS));
    text(90, 78, 110, 12, buf, C_TEXT, cv, 0);
    p = put(buf, "Page ");
    p = num(p, (int)pg->page + 1);
    p = put(p, "/");
    num(p, (int)pages);
    text(206, 78, 80, 12, buf, C_TEXT, cv, 0);
    /* the curve area */
    rect(CV_X, CV_Y, CV_W, CV_H, C_CELL, cv);
    for (unsigned s = 1; s < AUTO_PAGE_STEPS; s++)
        rect(CV_X + (int)(s * CV_W / AUTO_PAGE_STEPS), CV_Y, 1, CV_H, C_DIM, cv);
    rect(CV_X, CV_Y + CV_H / 2, CV_W, 1, C_DIM, cv);           /* the middle, where row 0 means no change */
    if (r) {
        int prev = -1;
        for (int i = 0; i < CV_W; i++) {
            unsigned q = (unsigned)i * AUTO_PAGE_STEPS * AUTO_PTS / CV_W;
            unsigned step = pg->page * AUTO_PAGE_STEPS + q / AUTO_PTS;
            unsigned v = auto_point(pl, r, pg->len, step, q % AUTO_PTS);
            int top = (int)((255u - v) * (unsigned)(CV_H - 2) / 255u);
            rect(CV_X + i, CV_Y + 1 + top, 1, CV_H - 1 - top, C_BLUE, cv);
            if (prev >= 0 && prev != top) {                 /* join the two heights, so a jump is a line */
                int a = prev < top ? prev : top, b = prev < top ? top : prev;
                rect(CV_X + i, CV_Y + 1 + a, 1, b - a + 1, C_TEXT, cv);
            } else {
                rect(CV_X + i, CV_Y + 1 + top, 1, 1, C_TEXT, cv);
            }
            prev = top;
        }
        text(2, CV_Y + 1, 30, 11, "255", C_TEXT, cv, 0);
        text(2, CV_Y + CV_H - 12, 20, 11, "0", C_TEXT, cv, 0);
        /* the lit step */
        if (pg->step / AUTO_PAGE_STEPS == pg->page) {
            int sx = CV_X + (int)((pg->step % AUTO_PAGE_STEPS) * CV_W / AUTO_PAGE_STEPS);
            int sw = (int)(CV_W / AUTO_PAGE_STEPS);
            rect(sx, CV_Y, 1, CV_H, C_TEXT, cv);
            rect(sx + sw - 1, CV_Y, 1, CV_H, C_TEXT, cv);
            rect(sx, CV_Y, sw, 1, C_TEXT, cv);
            rect(sx, CV_Y + CV_H - 1, sw, 1, C_TEXT, cv);
        }
    }
    /* the eight knob readouts */
    static const char *const left[4] = {"ROW", "PAGE", "STEP", "VALUE"};
    static const char *const right[4] = {"MIN", "MAX", "ROTATE", "AMOUNT"};
    rect(0, 188, 320, 24, C_BAR, cv);
    {
        int fx = pg->knobs ? 160 : 0;
        rect(fx, 188, 160, 24, C_CELL, cv);
        rect(fx, 188, 160, 1, C_ORANGE, cv);
        rect(fx, 211, 160, 1, C_ORANGE, cv);
        rect(fx, 188, 1, 24, C_ORANGE, cv);
        rect(fx + 159, 188, 1, 24, C_ORANGE, cv);
    }
    for (int i = 0; i < 4; i++) {
        int x = i * 40;
        text(x + 2, 189, 38, 10, left[i], C_DIM, cv, 0);
        text(x + 162, 189, 38, 10, right[i], C_DIM, cv, 0);
        if (!r)
            continue;
        switch (i) {
        case 0: num(buf, (int)pg->row); break;
        case 1: num(buf, (int)pg->page + 1); break;
        case 2: num(buf, (int)pg->step + 1); break;
        default: {
            unsigned v = auto_point(pl, r, pg->len, pg->step, 0);
            p = num(buf, (int)(v * 100u / 255u));
            put(p, "%");
            break;
        }
        }
        text(x + 2, 200, 38, 11, buf, C_TEXT, cv, 0);
        switch (i) {
        case 0: p = num(buf, (int)(r->lo * 100u / 255u)); put(p, "%"); break;
        case 1: p = num(buf, (int)(r->hi * 100u / 255u)); put(p, "%"); break;
        case 2: num(buf, r->rotate); break;
        default: p = num(buf, (int)(r->amount * 100u / 255u)); put(p, "%"); break;
        }
        text(x + 162, 200, 38, 11, buf, C_TEXT, cv, 0);
    }
    static const char *const names[4] = {"Draw", "Step", "Clear", "Table"};
    for (int i = 0; i < 4; i++) {
        int on = r && ((i == 0 && !r->type) || (i == 1 && r->type));
        rect(i * BTN_W, BTN_Y, BTN_W - 1, BTN_H, on ? C_BLUE : C_CELL, cv);
        text(i * BTN_W + 4, BTN_Y + 7, BTN_W - 8, 14, names[i], C_TEXT, cv, 0);
    }
}

/* ---- the widget ---- */

static uint8_t *page_mem(struct auto_page *pg)
{
    return (uint8_t *)pg - AUTO_PG_OFFSET;
}

static void ap_draw(uint8_t *w, uint8_t *dc)
{
    struct auto_page *pg = (struct auto_page *)(void *)w;
    if (!dc[0])
        return;
    void *cv = *(void **)(void *)(dc + 4);
    struct auto_pool *pl = auto_pool_get(page_mem(pg), 0);
    if (pg->screen == AUTO_SCREEN_CURVE)
        draw_curve(pg, pl, cv);
    else
        draw_table(pg, pl, cv);
}

static void redraw_all(void)
{
    uint8_t *g = GUI_PTR;
    if (g) {
        g[GUI_HOLDER + 0x38] = 1;
        g[GUI_HOLDER + 0x39] = 1;
    }
}

static void write_point(struct auto_page *pg, struct auto_pool *pl, int x, int yd)
{
    struct auto_row *r = auto_find(pl, pg->key, pg->row);
    if (!r)
        return;
    if (x < CV_X)
        x = CV_X;
    if (x >= CV_X + CV_W)
        x = CV_X + CV_W - 1;
    unsigned q = (unsigned)(x - CV_X) * AUTO_PAGE_STEPS * AUTO_PTS / CV_W;
    unsigned step = pg->page * AUTO_PAGE_STEPS + q / AUTO_PTS;
    int v = (CV_Y + CV_H - 1 - yd) * 255 / (CV_H - 1);
    if (v < 0)
        v = 0;
    if (v > 255)
        v = 255;
    auto_draw(pl, r, pg->len, step, q % AUTO_PTS, (unsigned)v);
    pg->step = (uint8_t)(step % (pg->len ? pg->len : 1u));
    pg->sum = 0;
}

static void ap_down(uint8_t *w, const int32_t *pt)
{
    struct auto_page *pg = (struct auto_page *)(void *)w;
    uint8_t *mem = page_mem(pg);
    struct auto_pool *pl = auto_pool_get(mem, 1);
    int x = pt[0], yd = 240 - pt[1];
    if (x < 0 || x >= 320 || !pl)
        return;
    if (yd >= BTN_Y) {
        unsigned b = (unsigned)x / BTN_W;
        if (b > 3)
            b = 3;
        if (pg->screen == AUTO_SCREEN_TABLE) {
            if (b == 0 && auto_rows_of(pl, pg->key)) {
                pg->row = pg->sel;
                pg->page = 0;
                pg->screen = AUTO_SCREEN_CURVE;
            } else if (b == 1) {
                struct auto_row *r = auto_find(pl, pg->key, pg->sel);
                if (r && r->kind != AUTO_K_RUBATO)         /* row 0 is the pattern's own clock: it stays */
                    auto_row_free(pl, r);
                if (pg->sel && pg->sel >= auto_rows_of(pl, pg->key))
                    pg->sel--;
            } else if (b == 3) {
                auto_page_close(mem, pg->view);
                return;
            }
        } else {
            struct auto_row *r = auto_find(pl, pg->key, pg->row);
            if (r && b < 2)
                r->type = (uint8_t)b;
            else if (r && b == 2)
                auto_clear(pl, r, r->kind == AUTO_K_RUBATO ? AUTO_MID : 0u);
            else if (b == 3)
                pg->screen = AUTO_SCREEN_TABLE;
        }
        pg->sum = 0;
        return;
    }
    if (pg->screen == AUTO_SCREEN_TABLE) {
        if (yd >= 76 && yd < 201) {
            unsigned i = (unsigned)(yd - 76) / 25u;
            if (i < auto_rows_of(pl, pg->key)) {
                pg->sel = (uint8_t)i;
                pg->sum = 0;
            }
        }
        return;
    }
    if (yd >= 76 && yd < 91) {                             /* the page bar */
        unsigned pages = (pg->len + AUTO_PAGE_STEPS - 1u) / AUTO_PAGE_STEPS;
        if (!pages)
            pages = 1u;
        if (x < 40 && pg->page)
            pg->page--;
        else if (x >= 280 && pg->page + 1u < pages)
            pg->page++;
        pg->sum = 0;
        return;
    }
    if (yd >= 188 && yd < 212) {
        pg->knobs = (uint8_t)(x >= 160);
        pg->sum = 0;
        return;
    }
    if (yd >= CV_Y && yd < CV_Y + CV_H) {
        pg->drawing = 1;
        write_point(pg, pl, x, yd);
    }
}

static void ap_move(uint8_t *w, const int32_t *pt)
{
    struct auto_page *pg = (struct auto_page *)(void *)w;
    if (!pg->drawing)
        return;
    struct auto_pool *pl = auto_pool_get(page_mem(pg), 0);
    if (pl)
        write_point(pg, pl, pt[0], 240 - pt[1]);
}

static void ap_up(uint8_t *w, const int32_t *pt)
{
    (void)pt;
    ((struct auto_page *)(void *)w)->drawing = 0;
}

static void nothing(void) {}
static int yes(void) { return 1; }

#define STOCK(a) ((const void *)FN(a))
static const void *const ap_vtable[18] = {                 /* euclidpage2.c's ep_vtable: the same slots */
    (const void *)nothing, (const void *)ap_draw, (const void *)nothing, STOCK(0x080aebaa),
    (const void *)ap_down, (const void *)ap_move, (const void *)ap_up, (const void *)yes,
    STOCK(0x080a3714), STOCK(0x080a3316), STOCK(0x080aeb5e), STOCK(0x080a331a),
    STOCK(0x080aec04), STOCK(0x080a3320), (const void *)nothing, (const void *)nothing,
    (const void *)nothing, (const void *)nothing,
};

/* the page on or off: the view's children below the header row are hidden while it is up */
static void show(struct auto_page *pg, uint8_t *view, int on)
{
    uint8_t *me = (uint8_t *)pg->widget;
    unsigned bit = 0;
    if (on)
        pg->kids = 0;
    for (uint8_t *c = *(uint8_t **)(void *)(view + W_CHILD); c && bit < 32; c = *(uint8_t **)(void *)(c + W_NEXT)) {
        const int32_t *r = (const int32_t *)(void *)(c + 4);
        if (c == me || c == view + VIEW_PANEL)
            continue;
        if (on && !c[W_HIDDEN] && r[1] < PAGE_H) {
            pg->kids |= 1u << bit;
            strip_hide(c, 1);
        } else if (!on && pg->kids >> bit & 1) {
            strip_hide(c, 0);
        }
        bit++;
    }
    if (!on && pg->panel_hid)
        strip_hide(view + VIEW_PANEL, 0);
    pg->panel_hid = 0;
    me[W_HIDDEN] = !on;
    pg->screen = (uint8_t)(on ? AUTO_SCREEN_TABLE : AUTO_SCREEN_OFF);
    pg->sum = 0;
    redraw_all();
}

int auto_page_up(uint8_t *mem)
{
    const struct auto_page *pg = (const struct auto_page *)(mem + AUTO_PG_OFFSET);
    return pg->widget[0] == (uint32_t)(uintptr_t)ap_vtable && pg->screen != AUTO_SCREEN_OFF;
}

void auto_page_close(uint8_t *mem, uint8_t *view)
{
    struct auto_page *pg = page_of(mem);
    if (pg->screen != AUTO_SCREEN_OFF && view)
        show(pg, view, 0);
}

static void build(struct auto_page *pg, uint8_t *view)
{
    uint8_t *me = (uint8_t *)pg->widget;
    fw_widget(me);
    pg->widget[0] = (uint32_t)(uintptr_t)ap_vtable;
    int32_t *r = (int32_t *)(void *)(me + 4);
    r[0] = r[1] = 0;
    r[2] = 320;
    r[3] = PAGE_H;
    me[W_HIDDEN] = 1;
    fw_add_child(view, me);                                /* the end of the list: under stock's lists */
    pg->view = view;
    pg->screen = AUTO_SCREEN_OFF;
    pg->sum = 0;
}

void auto_page_open(uint8_t *mem, uint8_t *view)
{
    struct auto_page *pg = page_of(mem);
    if (!view)
        return;
    if (pg->widget[0] != (uint32_t)(uintptr_t)ap_vtable || pg->view != view)
        build(pg, view);                                   /* the first Automate of this view: one child widget */
    auto_pool_get(mem, 1);
    pg->sel = 0;
    pg->row = 0;
    pg->page = 0;
    pg->step = 0;
    pg->knobs = 0;
    show(pg, view, 1);
}

/* the pad mod pop-up's Automate row: the parameter goes to the pattern the roll is showing */
int auto_send(uint8_t *mem, unsigned cell, unsigned param)
{
    struct auto_page *pg = page_of(mem);
    struct auto_pool *pl = auto_pool_get(mem, 1);
    if (!pl || pg->widget[0] != (uint32_t)(uintptr_t)ap_vtable)
        return 0;                                          /* no sequence has been looked at yet */
    struct auto_row *r = auto_alloc(pl, pg->key, AUTO_K_PAD, param);
    if (!r)
        return 0;
    r->pad = (uint8_t)(((cell >> 8) & 3u) * 4u + (cell & 3u));
    pg->sum = 0;
    return 1;
}

int auto_page_knob(uint8_t *mem, uint8_t *view, const uint16_t *msg)
{
    (void)view;
    if (msg[0] != MSG_KNOB || !auto_page_up(mem))
        return 0;
    struct auto_page *pg = page_of(mem);
    struct auto_pool *pl = auto_pool_get(mem, 0);
    unsigned k = *(const uint32_t *)(const void *)(msg + 6);
    if (k > 3 || !pl)
        return 1;
    int acc = pg->acc[k] + *(const int32_t *)(const void *)(msg + 8), n = acc / COUNTS;
    pg->acc[k] = (int16_t)(acc - n * COUNTS);
    if (!n)
        return 1;
    unsigned rows = auto_rows_of(pl, pg->key);
    if (pg->screen == AUTO_SCREEN_TABLE) {                 /* the table: knob 1 walks the rows */
        if (k == 0 && rows) {
            int s = (int)pg->sel + n;
            pg->sel = (uint8_t)(s < 0 ? 0 : (unsigned)s >= rows ? rows - 1u : (unsigned)s);
        }
        pg->sum = 0;
        return 1;
    }
    struct auto_row *r = auto_find(pl, pg->key, pg->row);
    if (!r) {
        pg->sum = 0;
        return 1;
    }
    unsigned pages = (pg->len + AUTO_PAGE_STEPS - 1u) / AUTO_PAGE_STEPS;
    if (!pages)
        pages = 1u;
    int v;
    if (pg->knobs == 0) {
        switch (k) {
        case 0:                                            /* ROW */
            v = (int)pg->row + n;
            pg->row = (uint8_t)(v < 0 ? 0 : (unsigned)v >= rows ? rows - 1u : (unsigned)v);
            break;
        case 1:                                            /* PAGE */
            v = (int)pg->page + n;
            pg->page = (uint8_t)(v < 0 ? 0 : (unsigned)v >= pages ? pages - 1u : (unsigned)v);
            break;
        case 2:                                            /* STEP */
            v = (int)pg->step + n;
            pg->step = (uint8_t)(v < 0 ? 0 : (unsigned)v >= pg->len ? pg->len - 1u : (unsigned)v);
            pg->page = (uint8_t)(pg->step / AUTO_PAGE_STEPS);
            break;
        default:                                           /* VALUE: the lit step, every point of it */
            v = (int)auto_point(pl, r, pg->len, pg->step, 0) + n * 4;
            v = v < 0 ? 0 : v > 255 ? 255 : v;
            for (unsigned pt = 0; pt < AUTO_PTS; pt++)
                pl->pts[r->slot][(pg->step % (pg->len ? pg->len : 1u)) * AUTO_PTS + pt] = (uint8_t)v;
            break;
        }
    } else {
        switch (k) {
        case 0: v = (int)r->lo + n * 4; r->lo = (uint8_t)(v < 0 ? 0 : v > 255 ? 255 : v); break;
        case 1: v = (int)r->hi + n * 4; r->hi = (uint8_t)(v < 0 ? 0 : v > 255 ? 255 : v); break;
        case 2: v = (int)r->rotate + n; r->rotate = (int8_t)(v < -64 ? -64 : v > 64 ? 64 : v); break;
        default: v = (int)r->amount + n * 4; r->amount = (uint8_t)(v < 0 ? 0 : v > 255 ? 255 : v); break;
        }
    }
    pg->sum = 0;
    return 1;
}

int auto_page_msg(uint8_t *mem, uint8_t *view, const uint16_t *msg)
{
    (void)view;
    (void)msg;
    return auto_page_up(mem) ? 0 : 0;                      /* the page has no widgets of its own: ap_down does it */
}

/* what is drawn, summed: a change draws again */
static uint32_t look(struct auto_page *pg, struct auto_pool *pl)
{
    uint32_t s = pg->screen * 7u + pg->sel * 31u + pg->row * 131u + pg->page * 521u + pg->step * 17u +
                 pg->knobs * 3u + pg->len * 2003u + pg->key * 11u;
    if (!pl)
        return s;
    struct auto_row *r = auto_find(pl, pg->key, pg->screen == AUTO_SCREEN_CURVE ? pg->row : pg->sel);
    s += auto_rows_of(pl, pg->key) * 7919u;
    if (r)
        s += r->lo * 13u + r->hi * 29u + r->amount * 37u + (uint32_t)(int32_t)r->rotate * 41u + r->type * 97u;
    return s;
}

int auto_page_tick(uint8_t *mem, uint8_t *view)
{
    struct auto_page *pg = page_of(mem);
    unsigned id = view[VIEW_SEQ];
    if (id >> 4 <= 3 && (id & 0xf) <= 4) {
        struct ref ref = {0, (uint16_t)(id | 0x100u), 0};
        const uint8_t *a = fw_cell(APP, &ref, 0);
        unsigned layer = a ? (unsigned)fw_cell_param(a, P_LAYER) & 3u : 0u;
        unsigned key = layer * 20u + (id >> 4) * 5u + (id & 0xfu);
        int len = a ? fw_cell_param(a, P_SEQ_LEN) : 16;
        if (len < 1)
            len = 16;
        pg->len = (uint8_t)(len > (int)AUTO_STEPS ? (int)AUTO_STEPS : len);
        if (pg->key != (uint16_t)key) {
            pg->key = (uint16_t)key;
            pg->sel = 0;
            pg->row = 0;
            pg->page = 0;
            pg->sum = 0;
        }
        pg->code = 1u << 16 | (id >> 4) << 8 | (id & 0xfu) | layer << 24;
    }
    /* the widget is built by auto_page_open, so a view that never shows Automate keeps the child list stock's */
    if (pg->screen == AUTO_SCREEN_OFF || pg->view != view ||
        pg->widget[0] != (uint32_t)(uintptr_t)ap_vtable)
        return 0;
    if (!view[VIEW_PANEL + W_HIDDEN]) {
        strip_hide(view + VIEW_PANEL, 1);
        pg->panel_hid = 1;
    }
    struct auto_pool *pl = auto_pool_get(mem, 0);
    uint32_t sum = look(pg, pl);
    if (sum != pg->sum) {
        pg->sum = sum;
        fw_unbind(view + VIEW_PANEL);
        ((uint8_t *)pg->widget)[W_DIRTY] = 1;
        if (!view[VIEW_MENU + W_HIDDEN])
            view[VIEW_MENU + W_DIRTY] = 1;
        redraw_all();
    }
    return 1;
}
