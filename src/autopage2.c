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
#define SDRAM_LOW     0xc0000000u
#define SDRAM_END     0xc4000000u
#define AUTO_PTR      AUTO_PTR_OFFSET                             /* REGISTRY.md: the block's address (auto.h) */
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
#define TABLE_SHOW    5u                                           /* rows the table draws at once */
#define TH_X          236                                          /* the thumbnails */
#define TH_W          80
#define BAR_Y         90                                           /* the whole pattern, over the curve: 2 px */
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
    /* AUT 1b.1: the audio task comes through here every block, so the address is checked before it is followed:
       in SDRAM, whole, aligned, and one of our started pools. Anything else counts as no pool. */
    uint32_t at = *slot;
    if (at >= SDRAM_LOW && at <= SDRAM_END - AUTO_POOL_BYTES && !(at & 3u) &&
        ((struct auto_pool *)(uintptr_t)at)->magic == AUTO_MAGIC)
        return (struct auto_pool *)(uintptr_t)at;
    if (!make)
        return 0;
    struct auto_pool *p = 0;
    uint32_t pm = irq_off();
    uint32_t lo = POOL_LOW, top = POOL_HIGH;
    if (top > lo && top - lo >= AUTO_POOL_BYTES + 0x20u + DYN_RESERVE_B)
        p = (struct auto_pool *)fw_heap_alloc(AUTO_POOL_BYTES);
    irq_restore(pm);
    if (p) {
        auto_pool_start(p);                                /* started first: the audio task sees it the moment */
        __asm volatile("dmb" : : : "memory");             /* its address is in the slot */
        *slot = (uint32_t)(uintptr_t)p;
    }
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

static void thumb(const struct auto_pool *pl, const struct auto_row *r, unsigned len, int x, int yd, int w, int h, void *cv)
{
    rect(x, yd, w, h, C_CELL, cv);
    for (int i = 0; i < w; i++) {
        unsigned step = (unsigned)i * len / (unsigned)w;          /* the pattern's own length, so the ticker fits it */
        unsigned pt = ((unsigned)i * len * AUTO_PTS / (unsigned)w) % AUTO_PTS;
        unsigned v = auto_point(pl, r, len, step, pt);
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
    unsigned first = 0;                                    /* five fit; the lit row is always one of them */
    if (n > TABLE_SHOW && pg->sel >= TABLE_SHOW) {
        first = pg->sel - (TABLE_SHOW - 1u);
        if (first + TABLE_SHOW > n)
            first = n - TABLE_SHOW;
    }
    for (unsigned i = 0; i < TABLE_SHOW; i++) {
        int yd = 76 + 25 * (int)i;
        if (first + i >= n)
            break;
        struct auto_row *r = auto_find(pl, pg->key, first + i);
        if (!r)
            continue;
        int lit = first + i == pg->sel;
        rect(0, yd, 320, 24, lit ? C_BLUE : C_BAR, cv);
        char buf[40];
        num(buf, (int)(first + i));
        text(4, yd + 5, 20, 14, buf, C_TEXT, cv, 0);
        row_name(r, buf);
        text(28, yd + 5, 150, 14, buf, C_TEXT, cv, 0);
        text(180, yd + 5, 54, 14, r->type ? "Step" : "Draw", r->type ? C_TEXT : C_YELLOW, cv, 0);
        thumb(pl, r, pg->len ? pg->len : 1u, TH_X, yd + 3, TH_W, 18, cv);
    }
    if (!n)
        text(28, 110, 280, 14, "no rows yet", C_DIM, cv, 0);
    text(10, 202, 300, 11, "Add puts any pad parameter here", C_TEXT, cv, 0);
    static const char *const names[4] = {"Add", "Open", "Remove", "Back"};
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
    rect(0, BAR_Y, 320, 2, C_DIM, cv);                         /* the ticker's path over all the pages */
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

/* ---- the picker: every parameter of the sequence's pad, grouped as the pad pages group them ---- */

/*
 * Trace 9 (/mnt/project-files/automation/TRACE-pad-param-tables.md): FUN_08098D40(app, cell ref, list, page) is what
 * builds a pad page's rows. It appends (id, value) pairs to a plain list with FUN_080A5038: count at + 0, then
 * entries of 12 B from + 4 with the setting id at their start, at most 47. Handing it a list of our own gives the
 * exact ids that tab shows, for whatever class the pad is, without copying stock's dispatch.
 */
#define V_PAD         0xb49c                       /* u16 pad id on the roll view (row << 4 | col) */
#define CELL_REF      0x080eaf38u                  /* the pad ref tag (pianoslice2.c) */
#define PICK_MAX      47u
#define PICK_SHOW     7u                           /* parameters visible at once */
#define P_FX1_SEND    0xd9
#define P_FX2_SEND    0xda
#define P_MACRO1      0x113
#define P_MACRO6      0x140

typedef int (*page_rows_fn)(uint8_t *app, const void *ref, void *list, int page);
#define fw_page_rows  ((page_rows_fn)FN(0x08098d40))

struct pick_list {
    uint32_t n;
    struct { uint16_t id, a, b, c; uint32_t v; } e[PICK_MAX];
    uint32_t _pad[4];                              /* AUT 1b.2: stock's list is 0x250 B. For a sample pad the builder */
    uint32_t stamp[2];                             /* also writes 8 B at + 0x248 (strd @0x0809913c); without the room it */
};                                                 /* wrote over our return address and the unit restarted at Add */
_Static_assert(__builtin_offsetof(struct pick_list, stamp) == 0x248 && sizeof(struct pick_list) == 0x250,
               "stock's page list (FUN_080a4f9c clears + 0x248 too)");
static unsigned pick_pad(const uint8_t *view)
{
    unsigned id = *(const uint16_t *)(const void *)(view + V_PAD);
    unsigned row = (id & 0xffu) >> 4, col = id & 0xfu;
    return row < 4u && col < 4u ? row * 4u + col : 0u;
}

/* the ids of one group, in the pad page's own order */
static unsigned pick_ids(const uint8_t *view, unsigned g, uint16_t *out, unsigned max)
{
    unsigned n = 0;
    if (g == AUTO_GRP_SEND) {
        if (max >= 2u) {
            out[0] = P_FX1_SEND;
            out[1] = P_FX2_SEND;
            return 2u;
        }
        return 0u;
    }
    if (g == AUTO_GRP_MACRO) {
        for (unsigned i = 0; i < 8u && n < max; i++)
            out[n++] = (uint16_t)(i < 5u ? P_MACRO1 + i : P_MACRO6 + (i - 5u));
        return n;
    }
    if (!view || g >= AUTO_GRP_PAGES)
        return 0u;
    unsigned id = *(const uint16_t *)(const void *)(view + V_PAD);
    struct { uint32_t tag; uint16_t id, r; } ref = { CELL_REF, (uint16_t)id, 0 };
    struct pick_list pick_buf;                     /* 592 B on the stack: bank 2 has no .bss */
    pick_buf.n = 0;
    fw_page_rows(APP, &ref, &pick_buf, (int)g);
    unsigned cnt = pick_buf.n;
    if (cnt > PICK_MAX)
        cnt = PICK_MAX;
    for (unsigned i = 0; i < cnt && n < max; i++) {
        uint16_t pid = pick_buf.e[i].id;
        if (pid && label_of(pid))
            out[n++] = pid;
    }
    return n;
}

static unsigned pick_first(const struct auto_page *pg, unsigned n)
{
    if (n <= PICK_SHOW || pg->pick < PICK_SHOW)
        return 0u;
    unsigned f = pg->pick - (PICK_SHOW - 1u);
    return f + PICK_SHOW > n ? n - PICK_SHOW : f;
}

static void draw_pick(struct auto_page *pg, void *cv)
{
    static const char *const gnames[AUTO_GROUPS] = {"Main", "Sound", "LFO", "Env 2", "FX", "Sends", "Macros"};
    rect(0, 58, 320, 182, C_BAR, cv);
    rect(0, 58, 320, 17, C_CELL, cv);
    text(4, 61, 100, 12, "Add a row", C_TEXT, cv, 0);
    for (unsigned g = 0; g < AUTO_GROUPS; g++) {
        int yd = 78 + 19 * (int)g;
        rect(0, yd, 94, 18, g == pg->grp ? C_BLUE : C_CELL, cv);
        text(6, yd + 3, 86, 12, gnames[g], C_TEXT, cv, 0);
    }
    uint16_t ids[PICK_MAX];
    unsigned n = pick_ids(pg->view, pg->grp, ids, PICK_MAX);
    if (!n) {
        text(106, 110, 200, 14, "nothing on this tab", C_DIM, cv, 0);
    } else {
        unsigned first = pick_first(pg, n);
        for (unsigned i = 0; i < PICK_SHOW && first + i < n; i++) {
            unsigned k = first + i;
            int yd = 78 + 19 * (int)i;
            rect(100, yd, 220, 18, k == pg->pick ? C_BLUE : C_CELL, cv);
            const char *lb = pg->grp == AUTO_GRP_MACRO ? 0 : label_of(ids[k]);
            char buf[28];
            if (!lb) {
                char *q = put(buf, pg->grp == AUTO_GRP_MACRO ? "Macro " : "id ");
                num(q, pg->grp == AUTO_GRP_MACRO ? (int)k + 1 : (int)ids[k]);
            } else {                                   /* the registry's labels end in a colon */
                char *q = buf;
                for (unsigned c = 0; c < 26u && lb[c] && lb[c] != ':'; c++)
                    *q++ = lb[c];
                *q = 0;
            }
            text(106, yd + 3, 210, 12, buf, C_TEXT, cv, 0);
        }
        char buf[16], *q = num(buf, (int)pg->pick + 1);
        q = put(q, " / ");
        num(q, (int)n);
        text(266, 61, 50, 12, buf, C_TEXT, cv, 0);
    }
    if (pg->msg[0]) {                                  /* why Add did nothing, in the head row */
        rect(120, 58, 200, 17, C_CELL, cv);
        text(126, 61, 190, 12, pg->msg, C_ORANGE, cv, 0);
    }
    static const char *const names[4] = {"Add", "Import", "", "Back"};
    for (int i = 0; i < 4; i++) {
        rect(i * BTN_W, BTN_Y, BTN_W - 1, BTN_H, C_CELL, cv);
        text(i * BTN_W + 4, BTN_Y + 7, BTN_W - 8, 14, names[i], C_TEXT, cv, 0);
    }
}

/* the picked parameter becomes a row of this pattern's table */
static void pick_add(struct auto_page *pg, struct auto_pool *pl)
{
    uint16_t ids[PICK_MAX];
    unsigned n = pick_ids(pg->view, pg->grp, ids, PICK_MAX);
    pg->msg[0] = 0;
    if (!pl || pg->pick >= n)
        return;
    unsigned macro = pg->grp == AUTO_GRP_MACRO;
    unsigned kind = macro ? AUTO_K_MACRO : AUTO_K_PAD;
    unsigned target = macro ? pg->pick : ids[pg->pick];
    unsigned pad = pick_pad(pg->view);
    struct auto_row *own = auto_owner(pl, kind, target, pad);
    if (own && own->key != pg->key) {                      /* one target, one sequence (Roi) */
        put(pg->msg, "taken by a seq");
        return;
    }
    uint32_t pm = irq_off();                               /* the row and its pad together: the audio task would */
    struct auto_row *r = auto_alloc(pl, pg->key, kind, target);   /* play a block into pad 1 otherwise */
    if (r)
        r->pad = (uint8_t)pad;
    irq_restore(pm);
    if (!r) {
        put(pg->msg, "table is full");
        return;
    }
    pg->sel = r->index;
    pg->screen = AUTO_SCREEN_TABLE;
}

static uint8_t *page_mem(struct auto_page *pg)
{
    return (uint8_t *)pg - AUTO_PG_OFFSET;
}

/* the ticker (AUT 1c), on the overlay layer as Euclid's: the table line runs over the thumbnails, the curve's over the
   sixteen steps when they hold it, and a mark on the thin bar shows where the whole pattern is on every page */
static void draw_now(const struct auto_page *pg, struct auto_pool *pl, void *cv)
{
    /* row 0 bends the steps, so its line is at the step heard; the other rows run on straight, and so does theirs */
    unsigned total = (pg->len ? pg->len : 1u) * 4u, q = pg->screen == AUTO_SCREEN_CURVE && !pg->row ? pg->heard : pg->now;
    if (q >= total || !pg->view[VIEW_MODE_LIST + W_HIDDEN] || !pg->view[VIEW_PAT_LIST + W_HIDDEN] ||
        !pg->view[VIEW_MENU + W_HIDDEN])
        return;                                            /* stopped, or one of the lists is over us */
    if (pg->screen == AUTO_SCREEN_TABLE) {
        unsigned n = pl ? auto_rows_of(pl, pg->key) : 0u;
        if (n > TABLE_SHOW)
            n = TABLE_SHOW;
        int z = n && (auto_rows_of(pl, pg->key) <= TABLE_SHOW || pg->sel < TABLE_SHOW);      /* row 0 is on screen */
        if (z)
            rect(TH_X + (int)(pg->heard * (TH_W - 1u) / total), 76, 2, 25, C_ORANGE, cv);
        rect(TH_X + (int)(q * (TH_W - 1u) / total), 76 + 25 * z, 2, 25 * ((int)n - z), C_ORANGE, cv);
    } else if (pg->screen == AUTO_SCREEN_CURVE) {
        rect((int)(q * 314u / total), BAR_Y - 1, 6, 3, C_ORANGE, cv);
        if (q / (AUTO_PAGE_STEPS * 4u) == pg->page)
            rect(CV_X + (int)(q % (AUTO_PAGE_STEPS * 4u)) * CV_W / (int)(AUTO_PAGE_STEPS * 4u), CV_Y, 2, CV_H, C_ORANGE, cv);
    }
}

/* where the audio task last saw this pattern play (autoplay.c) */
static unsigned now_of(const struct auto_pool *pl, unsigned key, unsigned *heard)
{
    for (unsigned i = 0; pl && i < AUTO_LIVE; i++) {
        const volatile struct auto_live *L = &pl->live[i];
        if (L->on && L->key == key)
        {
            *heard = L->hstep * 4u + (L->hfrac >> 6);
            return L->step * 4u + (L->frac >> 6);
        }
    }
    *heard = AUTO_NOW_OFF;
    return AUTO_NOW_OFF;
}

static void ap_draw(uint8_t *w, uint8_t *dc)
{
    struct auto_page *pg = (struct auto_page *)(void *)w;
    void *cv = *(void **)(void *)(dc + 4);
    struct auto_pool *pl = auto_pool_get(page_mem(pg), 0);
    if (dc[0]) {
        if (pg->screen == AUTO_SCREEN_CURVE)
            draw_curve(pg, pl, cv);
        else if (pg->screen == AUTO_SCREEN_PICK)
            draw_pick(pg, cv);
        else
            draw_table(pg, pl, cv);
    }
    if (dc[1])                                             /* after the page: a whole draw asks for both */
        draw_now(pg, pl, cv);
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
        if (pg->screen == AUTO_SCREEN_PICK) {
            if (b == 0)
                pick_add(pg, pl);
            else if (b == 3)
                pg->screen = AUTO_SCREEN_TABLE;
            pg->sum = 0;
            return;
        }
        if (pg->screen == AUTO_SCREEN_TABLE) {
            if (b == 0) {
                pg->grp = 0;
                pg->pick = 0;
                pg->msg[0] = 0;
                pg->screen = AUTO_SCREEN_PICK;
            } else if (b == 1 && auto_rows_of(pl, pg->key)) {
                pg->row = pg->sel;
                pg->page = 0;
                pg->screen = AUTO_SCREEN_CURVE;
            } else if (b == 2) {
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
    if (pg->screen == AUTO_SCREEN_PICK) {
        if (yd >= 78 && yd < 78 + 19 * AUTO_GROUPS && x < 94) {
            pg->grp = (uint8_t)((yd - 78) / 19);
            pg->pick = 0;
            pg->msg[0] = 0;
        } else if (yd >= 78 && yd < 78 + 19 * (int)PICK_SHOW && x >= 100) {
            uint16_t ids[PICK_MAX];
            unsigned n = pick_ids(pg->view, pg->grp, ids, PICK_MAX);
            unsigned k = pick_first(pg, n) + (unsigned)(yd - 78) / 19u;
            if (k < n) {
                pg->pick = (uint8_t)k;
                pg->msg[0] = 0;
            }
        }
        pg->sum = 0;
        return;
    }
    if (pg->screen == AUTO_SCREEN_TABLE) {
        if (yd >= 76 && yd < 201) {
            unsigned n = auto_rows_of(pl, pg->key), first = 0;
            if (n > TABLE_SHOW && pg->sel >= TABLE_SHOW) {
                first = pg->sel - (TABLE_SHOW - 1u);
                if (first + TABLE_SHOW > n)
                    first = n - TABLE_SHOW;
            }
            unsigned i = first + (unsigned)(yd - 76) / 25u;
            if (i < n) {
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

/*
 * Row 0, the rubato row, belongs to every pattern's table (Roi, 2026-12-30), so the page makes it when it shows a
 * pattern that has none. A pattern that was only looked at gives its row back first: alone, flat and untouched, it
 * bends nothing.
 */
static void row0(struct auto_page *pg, struct auto_pool *pl)
{
    if (!pl || auto_find(pl, pg->key, 0))
        return;
    for (unsigned i = 0; i < AUTO_MAX_ROWS; i++) {
        struct auto_row *r = &pl->row[i];
        if (r->kind != AUTO_K_RUBATO || auto_rows_of(pl, r->key) != 1u || r->lo || r->hi != 255u || r->amount != 255u ||
            r->rotate || r->type)
            continue;
        unsigned k = 0;
        while (k < AUTO_ROW_PTS && pl->pts[r->slot][k] == AUTO_MID)
            k++;
        if (k == AUTO_ROW_PTS)
            auto_row_free(pl, r);
    }
    auto_alloc(pl, pg->key, AUTO_K_RUBATO, 0);
}

static void build(struct auto_page *pg, uint8_t *view)
{
    uint8_t *me = (uint8_t *)pg->widget;
    for (unsigned i = 0; i < 4u; i++)                      /* what no other line sets before it is read: SDRAM is junk */
        pg->acc[i] = 0;
    pg->msg[0] = 0;
    pg->grp = pg->pick = pg->drawing = pg->panel_hid = 0;
    pg->now = pg->heard = AUTO_NOW_OFF;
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
    row0(pg, auto_pool_get(mem, 1));
    pg->sel = 0;
    pg->row = 0;
    pg->page = 0;
    pg->step = 0;
    pg->knobs = 0;
    if (pg->screen != AUTO_SCREEN_OFF) {                   /* AUT 1b.3: AUTO tapped while a screen is up. show() again would */
        pg->screen = AUTO_SCREEN_TABLE;                    /* forget what the first one hid, and Back left the page black */
        pg->sum = 0;
        return;
    }
    show(pg, view, 1);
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
    if (pg->screen == AUTO_SCREEN_PICK) {                  /* knob 1 walks the groups, knob 2 the parameters */
        if (k == 0) {
            int g = (int)pg->grp + n;
            pg->grp = (uint8_t)(g < 0 ? 0 : g >= AUTO_GROUPS ? AUTO_GROUPS - 1 : g);
            pg->pick = 0;
            pg->msg[0] = 0;
        } else if (k == 1) {
            uint16_t ids[PICK_MAX];
            unsigned cnt = pick_ids(pg->view, pg->grp, ids, PICK_MAX);
            int i = (int)pg->pick + n;
            pg->pick = (uint8_t)(i < 0 ? 0 : cnt && (unsigned)i >= cnt ? cnt - 1u : (unsigned)i);
            pg->msg[0] = 0;
        }
        pg->sum = 0;
        return 1;
    }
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
            pl->ver++;                                     /* the rubato table has to be built again */
            break;
        }
    } else {
        switch (k) {
        case 0: v = (int)r->lo + n * 4; r->lo = (uint8_t)(v < 0 ? 0 : v > 255 ? 255 : v); break;
        case 1: v = (int)r->hi + n * 4; r->hi = (uint8_t)(v < 0 ? 0 : v > 255 ? 255 : v); break;
        case 2: v = (int)r->rotate + n; r->rotate = (int8_t)(v < -64 ? -64 : v > 64 ? 64 : v); break;
        default: v = (int)r->amount + n * 4; r->amount = (uint8_t)(v < 0 ? 0 : v > 255 ? 255 : v); break;
        }
        pl->ver++;                                         /* Min / Max / Rotate / Amount bend row 0 too */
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
                 pg->knobs * 3u + pg->len * 2003u + pg->key * 11u + pg->grp * 61u + pg->pick * 7u;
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
    row0(pg, pl);                                          /* the header's A .. D changed the pattern under the page */
    uint32_t sum = look(pg, pl);
    if (sum != pg->sum) {
        pg->sum = sum;
        fw_unbind(view + VIEW_PANEL);
        ((uint8_t *)pg->widget)[W_DIRTY] = 1;
        if (!view[VIEW_MENU + W_HIDDEN])
            view[VIEW_MENU + W_DIRTY] = 1;
        redraw_all();
    }
    unsigned heard, now = now_of(pl, pg->key, &heard);                    /* the ticker: the overlay layer only, four times a step */
    if (now != pg->now || heard != pg->heard) {
        uint8_t *g = GUI_PTR;
        pg->heard = (uint16_t)heard;
        pg->now = (uint16_t)now;
        ((uint8_t *)pg->widget)[W_DIRTY_OVER] = 1;
        if (g)
            g[GUI_HOLDER + 0x39] = 1;
    }
    return 1;
}
