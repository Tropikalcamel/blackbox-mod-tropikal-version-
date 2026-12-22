/*
 * MUT on the Event bar (MUT 0b, bank 2): the selected note's other pitch and its chance, "MUT: +3 40%" between REP and
 * PLAY. Original 1010music Blackbox, firmware 3.1.9.
 *
 * The readout is a widget of our own over the bar (stock's bar takes no touches): a tap on it opens a small box in the
 * middle, the strip's Clear box lent (as drumpage2.c's CLR does), with the pitch over the chance. While it is open
 * knob 3 (bottom right) turns the pitch, a semitone a click, -24 .. +24, and knob 4 (top right) the chance, 5 % a
 * click; both are PLAY's and REP's otherwise. Scroll and VEL work on. A tap on the box, on MUT, on the roll, or BACK
 * shuts it (pianostrip.c's own ways). The first turn of the pitch on a note without MUT gives it a chance of 50 %.
 * Off = pitch 0 or chance 0 (MUT_VALID): not played, not saved.
 * GUI task. Calls only the firmware and bank 2.
 */
#include <stdint.h>
#define STRIP_B2
#include "strip.h"
#include "mut.h"
#include "mutui.h"
#include "pianostrip.h"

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
#define MSG_KNOB      0x32
#define COUNTS        400                         /* encoder counts a click */
#define KNOB_CHANCE   2                           /* knob 4, top right */
#define KNOB_PITCH    3                           /* knob 3, bottom right */
#define CHANCE_STEP   5
#define CHANCE_FIRST  50
#define GUI_PTR       (*(uint8_t *const volatile *)0x24002e6cu)
#define GUI_HOLDER    0x280
#define BAR_X         126                         /* between REP and PLAY */
#define BAR_W         124
#define TEXT_X        150
#define BAR_H         16
enum { C_BAR = 1, C_TEXT = 3, C_ORANGE = 4 };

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

static char *num(char *p, unsigned u)             /* 0 .. 999 */
{
    if (u >= 100)
        *p++ = (char)('0' + u / 100u);
    if (u >= 10)
        *p++ = (char)('0' + u / 10u % 10u);
    *p++ = (char)('0' + u % 10u);
    return p;
}

static char *offset(char *p, int v)               /* +3, -12, 0 */
{
    if (v)
        *p++ = v < 0 ? '-' : '+';
    return num(p, (unsigned)(v < 0 ? -v : v));
}

static void draw(uint8_t *w, uint8_t *dc)
{
    const struct mut_ui *m = (const struct mut_ui *)(const void *)w;      /* the widget is its first member */
    if (!dc[0])
        return;
    void *cv = *(void **)(void *)(dc + 4);
    unsigned f = m->sum & 0xffffu;
    char t[20] = "MUT: off", *p = t + 5;
    if (MUT_VALID(f)) {
        p = offset(p, MUT_OFFSET(f));
        *p++ = ' ';
        p = num(p, MUT_CHANCE(f));
        *p++ = '%';
        *p = 0;
    } else {
        p += 3;
    }
    fw_fill((const int32_t *)(const void *)(w + 4), C_BAR, cv);
    int32_t r[4] = {TEXT_X, *(const int32_t *)(const void *)(m->view + VIEW_PANEL + PANEL_VEL_TXT + 4), (p - t) * 6, 8};
    fw_text_small(t, r, m->open ? C_ORANGE : C_TEXT, cv);
}

static void down(uint8_t *w)
{
    ((struct mut_ui *)(void *)w)->asked = 1;
}

static void nothing(void) {}
static int yes(void) { return 1; }

#define STOCK(a) ((const void *)FN(a))
static const void *const vtable[18] = {           /* drumpage2.c's dp_vtable: the same slots */
    (const void *)nothing, (const void *)draw, (const void *)nothing, STOCK(0x080aebaa),
    (const void *)down, (const void *)nothing, (const void *)nothing, (const void *)yes,
    STOCK(0x080a3714), STOCK(0x080a3316), STOCK(0x080aeb5e), STOCK(0x080a331a),
    STOCK(0x080aec04), STOCK(0x080a3320), (const void *)nothing, (const void *)nothing,
    (const void *)nothing, (const void *)nothing,
};

void mut_ui_build(uint8_t *mem, uint8_t *view)
{
    struct mut_ui *m = ui(mem);
    uint8_t *me = (uint8_t *)m->widget;
    fw_widget(me);
    m->widget[0] = (uint32_t)(uintptr_t)vtable;
    int32_t *r = (int32_t *)(void *)(me + 4);
    r[0] = BAR_X;
    r[1] = 0;
    r[2] = BAR_W;
    r[3] = BAR_H;
    me[W_HIDDEN] = 1;
    m->view = view;
    m->sum = 0;
    m->acc[0] = m->acc[1] = 0;
    m->open = m->asked = m->lent = 0;
    fw_add_child(view, me);
    strip_front(view, me);                        /* over the bar; the boxes built after it go in front */
}

int mut_ui_asked(uint8_t *mem)
{
    struct mut_ui *m = ui(mem);
    int a = m->asked;
    m->asked = 0;
    return !a ? 0 : m->open ? 1 : 2;
}

void mut_ui_give(uint8_t *mem)
{
    ui(mem)->open = ui(mem)->lent = 0;
}

int mut_ui_lent(uint8_t *mem)
{
    return ui(mem)->lent;
}

static void labels(uint8_t *box, unsigned f)      /* the box's two rows */
{
    char t[8], *p = offset(t, MUT_OFFSET(f));
    *p++ = ' ';
    *p++ = 's';
    *p++ = 't';
    *p = 0;
    strip_label(box + 0x34, t);
    p = num(t, MUT_CHANCE(f));
    *p++ = '%';
    *p = 0;
    strip_label(box + 0x34 + 0xa0, t);
}

void mut_ui_open(uint8_t *mem, uint8_t *box)
{
    struct mut_ui *m = ui(mem);
    m->acc[0] = m->acc[1] = 0;
    m->open = m->lent = 1;
    labels(box, m->sum & 0xffffu);                /* the tick keeps them */
}

void mut_ui_tick(uint8_t *mem, uint8_t *view, int up, uint8_t *box)
{
    struct mut_ui *m = ui(mem);
    uint8_t *me = (uint8_t *)m->widget, *panel = view + VIEW_PANEL;
    unsigned layer;
    const struct event *e = up && view[VIEW_EVENT_ON] && !panel[W_HIDDEN] ? roll_note2(view, &layer) : 0;
    if (m->open && !strip_box_open(box))          /* shut by BACK, the roll, another button */
        m->open = 0;
    if (!e && m->open) {                          /* the note went */
        strip_hide(box, 1);
        m->open = 0;
    }
    uint32_t sum = e ? 1u << 31 | (uint32_t)m->open << 16 | e->silayer : 0;
    if (sum == m->sum && me[W_HIDDEN] == !e)      /* the bar's own + 0x31 is never set up by stock: not to be read */
        return;
    if (m->open)
        labels(box, e->silayer);
    m->sum = sum;
    me[W_HIDDEN] = !e;
    me[W_DIRTY] = 1;
    uint8_t *g = GUI_PTR;                         /* the whole page again (drumpage2.c redraw_all) */
    if (g)
        g[GUI_HOLDER + 0x38] = g[GUI_HOLDER + 0x39] = 1;
}

int mut_ui_knob(uint8_t *mem, uint8_t *view, const uint16_t *msg)
{
    struct mut_ui *m = ui(mem);
    unsigned k = *(const uint32_t *)(const void *)(msg + 6);
    if (msg[0] != MSG_KNOB || ((struct strip *)(mem + STRIP_OFFSET))->magic != MAGIC || !m->open || m->view != view || (k != KNOB_PITCH && k != KNOB_CHANCE))
        return 0;
    int i = k == KNOB_CHANCE, acc = m->acc[i] + *(const int32_t *)(const void *)(msg + 8), n = acc / COUNTS;
    m->acc[i] = acc - n * COUNTS;
    unsigned layer;
    struct event *e = n ? roll_note2(view, &layer) : 0;
    if (!e)
        return 1;
    int off = MUT_OFFSET(e->silayer), ch = (int)MUT_CHANCE(e->silayer);
    if (i) {
        ch = ch / CHANCE_STEP * CHANCE_STEP + n * CHANCE_STEP;
        ch = ch < 0 ? 0 : ch > 100 ? 100 : ch;
    } else {
        if (!off && !ch)
            ch = CHANCE_FIRST;
        off += n;
        off = off < -MUT_OFFSET_MAX ? -MUT_OFFSET_MAX : off > MUT_OFFSET_MAX ? MUT_OFFSET_MAX : off;
    }
    uint16_t f = MUT_PACK(off, ch);
    if (f != e->silayer) {
        e->silayer = f;
        roll_note_send2(view, e, layer);
    }
    return 1;
}
