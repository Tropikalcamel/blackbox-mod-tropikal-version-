/*
 * REP on the Event bar (bank 2): the selected note's repeats, "REP: 4T", and the pop-up a tap on it opens. Original
 * 1010music Blackbox, firmware 3.1.9. The field is rep.h's.
 *
 * Two widgets of our own (stock's bar takes no touches). One lies over stock's REP readout and draws it with the timing's
 * letter (T, D or B; Straight has none). The pop-up has the timings over the velocity shapes over a drawing of the hits.
 * The top right knob turns the count as before, open or shut. A tap on REP again, on the roll, on MUT or a strip button,
 * or BACK shuts it (pianostrip.c's ways). A timing or shape picked on a note with one hit gives it 4 hits, to be heard.
 * On a Drum sequence the same, over the Drum page's own Event bar (the selected step's note); a touch beside it shuts it too.
 * GUI task. Calls only the firmware and bank 2.
 */
#include <stdint.h>
#include <stddef.h>
#define STRIP_B2
#include "strip.h"
#include "rep.h"
#include "mutui.h"

#pragma GCC optimize("Os", "no-tree-loop-distribute-patterns")

#define FN(addr) ((addr) | 1u)
typedef void (*fill_fn)(const int32_t *rect, int colour, void *canvas);
typedef void (*text_fn)(const char *s, const int32_t *rect, int colour, void *canvas);
typedef void (*ctor_fn)(void *w);
typedef void (*child_fn)(void *view, void *w);
#define fw_fill       ((fill_fn)FN(0x0808ea22))
#define fw_text_small ((text_fn)FN(0x0808f23c))
#define fw_widget     ((ctor_fn)FN(0x080aec08))
#define fw_add_child  ((child_fn)FN(0x080aec44))

#define VIEW_EVENT_ON 0xb8b2                      /* the Event button is down */
#define VIEW_PANEL    0x10d30                     /* the Event bar */
#define PANEL_VEL_TXT (0x318 + 0xf8)              /* VEL's text rect {x, y, w, h}: our line */
#define GUI_PTR       (*(uint8_t *const volatile *)0x24002e6cu)
#define GUI_HOLDER    0x280
enum { C_BLACK = 0, C_BAR = 1, C_BG = 2, C_TEXT = 3, C_ORANGE = 4, C_BLUE = 5 };

#define BAR_X    80                               /* over stock's readout, up to MUT's (mutui2.c BAR_X) */
#define BAR_W    46
#define BAR_H    16
#define TEXT_X   82
#define POP_X    24
#define POP_Y    52
#define POP_W    272
#define POP_H    126
#define CELL_H   32
#define GAP      3
#define HITS_H   49
#define TIMINGS  4
#define SHAPES   3
#define TAP_FIRST 4                               /* the count a one-hit note gets */

struct event {
    uint8_t type, cond;
    uint16_t chan;
    uint32_t start, length, id;
    uint16_t pitch, velocity, ratchet, silayer;
};

static struct mut_ui *ui(uint8_t *mem)
{
    return (struct mut_ui *)(mem + MUT_UI_OFFSET);
}

static struct mut_ui *of_bar(uint8_t *w) { return (struct mut_ui *)(void *)(w - offsetof(struct mut_ui, rep_bar)); }
static struct mut_ui *of_pop(uint8_t *w) { return (struct mut_ui *)(void *)(w - offsetof(struct mut_ui, rep_pop)); }

static void redraw(void)                          /* the whole page again, as mutui2.c */
{
    uint8_t *g = GUI_PTR;
    if (g)
        g[GUI_HOLDER + 0x38] = g[GUI_HOLDER + 0x39] = 1;
}

static void fill(int x, int y, int w, int h, int colour, void *cv)
{
    int32_t r[4] = {x, y, w, h};
    fw_fill(r, colour, cv);
}

static int length(const char *s)
{
    int n = 0;
    while (s[n])
        n++;
    return n;
}

static void bar_draw(uint8_t *w, const uint8_t *dc)
{
    const struct mut_ui *m = of_bar(w);
    if (!dc[0] && !dc[1])                         /* [1]: only the keys / playhead are drawn again: stock's REP and step numbers too */
        return;
    void *cv = *(void *const *)(const void *)(dc + 4);
    unsigned f = m->rep_sum & 0xffu, n = rep_count(f);
    char t[8] = "REP: 1";
    t[5] = (char)('0' + n);
    if (n > 1 && REP_TIMING(f))
        t[6] = " TDB"[REP_TIMING(f)];
    fw_fill((const int32_t *)(const void *)(w + 4), C_BAR, cv);
    int32_t r[4] = {TEXT_X, *(const int32_t *)(const void *)(m->view + VIEW_PANEL + PANEL_VEL_TXT + 4), length(t) * 6, 8};
    fw_text_small(t, r, ((const uint8_t *)m->rep_pop)[W_HIDDEN] ? C_TEXT : C_ORANGE, cv);
}

/* cell i of a row of n: its left edge and width */
static int cell_x(int i, int n, int *w)
{
    *w = (POP_W - 2 * GAP - (n - 1) * GAP) / n;
    return POP_X + GAP + i * (*w + GAP);
}

static void row(const char *const *names, int n, int y, unsigned on, void *cv)
{
    for (int i = 0; i < n; i++) {
        int w, x = cell_x(i, n, &w), lit = (unsigned)i == on, tw = length(names[i]) * 6;
        fill(x, y, w, CELL_H, lit ? C_ORANGE : C_BAR, cv);
        int32_t r[4] = {x + (w - tw) / 2, y + (CELL_H - 8) / 2, tw, 8};
        fw_text_small(names[i], r, lit ? C_BLACK : C_TEXT, cv);
    }
}

#define ROW_1  (POP_Y + POP_H - GAP - CELL_H)     /* y runs up */
#define ROW_2  (ROW_1 - GAP - CELL_H)

static void pop_draw(uint8_t *w, const uint8_t *dc)
{
    static const char *const timings[TIMINGS] = {"Straight", "Triplet", "Dotted", "Bounce"};
    static const char *const shapes[SHAPES] = {"Flat", "Fade", "Rise"};
    const struct mut_ui *m = of_pop(w);
    if (!dc[0] && !dc[1])                         /* [1]: only the keys / playhead are drawn again: stock's REP and step numbers too */
        return;
    void *cv = *(void *const *)(const void *)(dc + 4);
    unsigned f = m->rep_sum & 0xffu;
    fill(POP_X, POP_Y, POP_W, POP_H, C_BLACK, cv);
    row(timings, TIMINGS, ROW_1, REP_TIMING(f), cv);
    row(shapes, SHAPES, ROW_2, REP_SHAPE(f), cv);
    struct rep_plan p;                            /* the hits as they play, over the note's length */
    rep_plan(&p, f, POP_W - 2 * GAP, (POP_W - 2 * GAP) * 9 / 10, 100);
    for (int i = 0; i < p.n; i++) {
        int bw = p.gate[i] < 2 ? 2 : p.gate[i];
        fill(POP_X + GAP + p.at[i], POP_Y + GAP, bw, 1 + (HITS_H - 1) * p.vel[i] / 100, C_BLUE, cv);
    }
}

static void bar_down(uint8_t *w)
{
    of_bar(w)->rep_asked = 1;
}

static void pop_down(uint8_t *w, const int32_t *pt)
{
    int y = pt[1], r = y >= ROW_1 && y < ROW_1 + CELL_H ? 0 : y >= ROW_2 && y < ROW_2 + CELL_H ? 1 : -1;
    int n = r ? SHAPES : TIMINGS, cw;
    for (int i = 0; r >= 0 && i < n; i++) {
        int x = cell_x(i, n, &cw);
        if (pt[0] >= x && pt[0] < x + cw)
            of_pop(w)->rep_tap = (int16_t)(1 + r * TIMINGS + i);
    }
}

static void nothing(void) {}
static int yes(void) { return 1; }

#define STOCK(a) ((const void *)FN(a))
#define VTABLE(draw, down) {                      /* mutui2.c's slots */ \
    (const void *)nothing, (const void *)draw, (const void *)nothing, STOCK(0x080aebaa), \
    (const void *)down, (const void *)nothing, (const void *)nothing, (const void *)yes, \
    STOCK(0x080a3714), STOCK(0x080a3316), STOCK(0x080aeb5e), STOCK(0x080a331a), \
    STOCK(0x080aec04), STOCK(0x080a3320), (const void *)nothing, (const void *)nothing, \
    (const void *)nothing, (const void *)nothing, }
static const void *const bar_vt[18] = VTABLE(bar_draw, bar_down);
static const void *const pop_vt[18] = VTABLE(pop_draw, pop_down);

static void make(uint8_t *view, uint32_t *w, const void *const *vt, int x, int y, int width, int height)
{
    uint8_t *me = (uint8_t *)w;
    fw_widget(me);
    w[0] = (uint32_t)(uintptr_t)vt;
    int32_t *r = (int32_t *)(void *)(me + 4);
    r[0] = x;
    r[1] = y;
    r[2] = width;
    r[3] = height;
    me[W_HIDDEN] = 1;
    fw_add_child(view, me);
    strip_front(view, me);
}

void rep_ui_build(uint8_t *mem, uint8_t *view)
{
    struct mut_ui *m = ui(mem);
    m->rep_sum = 0;
    m->rep_tap = 0;
    m->rep_asked = m->rep_up = 0;
    make(view, m->rep_bar, bar_vt, BAR_X, 0, BAR_W, BAR_H);
}

void rep_ui_build_pop(uint8_t *mem, uint8_t *view)
{
    make(view, ui(mem)->rep_pop, pop_vt, POP_X, POP_Y, POP_W, POP_H);
}

int rep_ui_asked(uint8_t *mem)
{
    struct mut_ui *m = ui(mem);
    int a = m->rep_asked;
    m->rep_asked = 0;
    return !a ? 0 : m->rep_up ? 1 : 2;
}

void rep_ui_show(uint8_t *mem, int open)
{
    struct mut_ui *m = ui(mem);
    uint8_t *pop = (uint8_t *)m->rep_pop;
    m->rep_tap = 0;
    m->rep_up = (uint8_t)open;
    if (pop[W_HIDDEN] == !open)
        return;
    pop[W_HIDDEN] = !open;
    pop[W_DIRTY] = 1;
    redraw();
}

int rep_ui_shut(uint8_t *mem)                     /* a touch beside it on the Drum page: 1 = it was open, the touch is spent */
{
    if (((const uint8_t *)ui(mem)->rep_pop)[W_HIDDEN])
        return 0;
    rep_ui_show(mem, 0);
    return 1;
}

void rep_ui_tick(uint8_t *mem, uint8_t *view, int up)
{
    struct mut_ui *m = ui(mem);
    uint8_t *bar = (uint8_t *)m->rep_bar, *pop = (uint8_t *)m->rep_pop;
    unsigned layer;
    struct event *e = up && view[VIEW_EVENT_ON] && !view[VIEW_PANEL + W_HIDDEN] ? roll_note2(view, &layer) : 0;
    if (!e || pop[W_HIDDEN] == m->rep_up)
        rep_ui_show(mem, e && m->rep_up);         /* the note went, or a page left (Drum, GEN) put the flag back as it found it */
    int tap = m->rep_tap - 1;
    m->rep_tap = 0;
    if (e && tap >= 0 && !pop[W_HIDDEN]) {
        unsigned f = e->ratchet & 0xffu, was = f;
        f = tap < TIMINGS ? (f & ~0x30u) | (unsigned)tap << 4 : (f & ~0xc0u) | (unsigned)(tap - TIMINGS) << 6;
        if (f != was && rep_count(f) < 2 && (f & REP_KIND_MASK))
            f = (f & REP_KIND_MASK) | TAP_FIRST;
        if (f != was) {
            e->ratchet = (uint16_t)f;
            roll_note_send2(view, e, layer);
        }
    }
    uint32_t sum = e ? 1u << 31 | (uint32_t)!pop[W_HIDDEN] << 16 | (e->ratchet & 0xffu) : 0;
    if (!pop[W_HIDDEN])
        pop[W_DIRTY] = 1;                         /* drawn again over the roll's own redraws (the playhead), as the strip's boxes */
    if (sum == m->rep_sum && bar[W_HIDDEN] == !e)
        return;
    m->rep_sum = sum;
    bar[W_HIDDEN] = !e;
    bar[W_DIRTY] = pop[W_DIRTY] = 1;
    redraw();
}
