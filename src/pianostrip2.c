/*
 * Piano roll strip, bank 2 half (GEN 1d): the per-frame tick of pianostrip.c's ps_tick, moved here for room in bank 1.
 * Builds the strip once, then keeps the boxes, the labels and the pressed looks right, and runs the GEN page's tick.
 * Bank 1's ps_tick is `if (b2_live()) ps_tick_b2(master_block(), roll)`: with bank 2 not live no strip is built and the
 * page is stock's (the touch / key paths all test the block's magic first). GUI task. Uses the strip kit's bank 2 copy
 * (strip2_*, strip.h): bank 2 calls nothing in the cave.
 */
#define STRIP_B2
#include "pianostrip.h"
#include "mutui.h"

#define FN(addr) ((addr) | 1u)

typedef void (*w_ptr_fn)(uint8_t *w, const void *p);
typedef void (*w_int_fn)(uint8_t *w, int v);
typedef int (*msg_fn)(uint8_t *view, const uint16_t *msg);
#define fw_view_msg   ((msg_fn)FN(0x080c0a40))
#define fw_post       ((msg_fn)FN(0x080aed14))
#define fw_menu_hide  ((w_int_fn)FN(0x080bd24c))
#define fw_roll_rect  ((w_ptr_fn)FN(0x080bb388))

#define VIEW_ROLL     0x38
#define VIEW_MENU     0xbc10                      /* EDIT's menu */
#define VIEW_EDIT     0xb8bc                      /* the EDIT button */
#define ROLL_FOLD     0xb2b4
#define ROLL_SCALE    0xb2b5
#define SEEN_MS       150
#define PAGE_W        320

static const char *const fold_names[3] = {"Fold", "Fold N", "Fold S"};

static int fold_of(const uint8_t *roll)
{
    return !roll[ROLL_FOLD] ? 0 : roll[ROLL_SCALE] ? 2 : 1;
}

static uint8_t *menu_btn(struct strip *p, int m)
{
    return p->btn[m == M_FOLD ? B_FOLD : B_CLEAR];
}

static void close_menus(struct strip *p)
{
    for (int m = 0; m < MENUS; m++)
        strip_box_show(p->menu[m], menu_btn(p, m), 0);
}

static void close_edit(uint8_t *view)
{
    if (!view[VIEW_MENU + W_HIDDEN]) {
        fw_menu_hide(view + VIEW_MENU, 1);
        strip_pressed(view + VIEW_EDIT, 0);
    }
}

static void place(struct strip *p, int32_t y)
{
    p->y = y;
    strip_place(p->btn, BUTTONS, 0, y);
}

static void build(struct strip *p, uint8_t *view)
{
    static const char *const names[BUTTONS] = {"Fold", "Copy", "Clear", "Double"};
    static const char *const fold_items[3] = {"Off", "Notes", "Scale"};
    static const char *const clear_items[2] = {"Sel", "Seq"};
    struct rect above = {0, STRIP_H, PAGE_W, 182 - STRIP_H};   /* the roll's area above the strip */
    strip_buttons(view, p->btn, BUTTONS, ID_FIRST, names);     /* at the end of the list: under menus and panels */
    place(p, 0);
    mut_ui_build((uint8_t *)p - STRIP_OFFSET, view);           /* before the boxes: they go over it */
    strip_box(view, p->menu[M_FOLD], fold_items, 3, ID_FOLD_OFF, above);
    strip_box(view, p->menu[M_CLEAR], clear_items, 2, ID_CLR_SEL, above);
    for (int i = 0; i < BUTTONS; i++)
        p->tap[i] = (struct tap){0, 0};
    p->copied = p->fold = p->close = p->eat = 0;
    p->view = view;
    p->magic = MAGIC;
}

/* pianostrip.c's ps_roll_rect, for the first frame: the roll's rect with the strip's bottom 32 px taken */
static void roll_rect(struct strip *p, uint8_t *roll, const struct rect *r)
{
    if (p->y != r->y)
        place(p, r->y);
    struct rect s = {r->x, r->y + STRIP_H, r->w, r->h - STRIP_H};
    fw_roll_rect(roll, &s);
}

void gen_tick_b2(uint8_t *mem, uint8_t *view);   /* genpage2.c */
int drum_page_tick(uint8_t *mem, uint8_t *view); /* drumpage2.c, as the next four */
int drum_page_up(uint8_t *mem);
int drum_page_clr(uint8_t *mem, int set);
unsigned drum_page_lane(uint8_t *mem);
void drum_page_clear(uint8_t *mem, int all);

/* The Clear box has three owners: the strip's Clear (Sel / Seq), the drum view's CLR (Pad n / All), whose strip is
   hidden, and MUT's two values (mutui2.c). Its two labels are set as it opens. */
static void clear_labels(struct strip *p, const char *a, const char *b)
{
    mut_ui_give((uint8_t *)p - STRIP_OFFSET);
    strip_label(p->menu[M_CLEAR] + 0x34, a);
    strip_label(p->menu[M_CLEAR] + 0x34 + 0xa0, b);
}

/* the drum view's CLR box as asked (drum_page.clr) */
static void drum_clr(struct strip *p, uint8_t *mem, uint8_t *view)
{
    int want = drum_page_clr(mem, -1);
    if (want == strip_box_open(p->menu[M_CLEAR]))
        return;
    if (want) {
        char t[6] = {'P', 'a', 'd', ' ', (char)('1' + drum_page_lane(mem)), 0};
        clear_labels(p, t, "All");
    }
    strip_box_show(p->menu[M_CLEAR], view + VIEW_EDIT, want);
}

/* MUT tapped on the Event bar: its box, the Clear box lent, opens or shuts; then MUT's readout and values */
static void mut_tick(struct strip *p, uint8_t *mem, uint8_t *view)
{
    int asked = mut_ui_asked(mem);
    if (asked) {
        close_menus(p);
        close_edit(view);
    }
    if (asked == 2) {
        mut_ui_open(mem, p->menu[M_CLEAR]);
        strip_box_show(p->menu[M_CLEAR], p->btn[B_CLEAR], 1);
        strip_pressed(p->btn[B_CLEAR], 0);        /* not Clear's */
    }
    const struct gen_page *pg = (const struct gen_page *)(mem + GEN_PAGE_OFFSET);
    mut_ui_tick(mem, view, !pg->shown, p->menu[M_CLEAR]);
}

void ps_tick_b2(uint8_t *mem, uint8_t *roll)
{
    uint8_t *view = roll - VIEW_ROLL;
    struct strip *p = (struct strip *)(mem + STRIP_OFFSET);
    uint32_t now = strip_now();
    if (p->magic != MAGIC || p->view != view) {
        build(p, view);
        p->seen = now;
        roll_rect(p, roll, (const struct rect *)(roll + 4));   /* the current layout, with the strip */
        return;
    }
    if (now - p->seen > SEEN_MS || p->close)      /* back on the page: no box left from the last visit; or BACK */
        drum_page_clr(mem, 0);
    if (now - p->seen > SEEN_MS)
        close_menus(p);
    p->seen = now;
    if (p->close) {                               /* BACK */
        p->close = 0;
        close_menus(p);
        close_edit(view);
    }
    for (int m = 0; m < MENUS; m++) {
        uint8_t *b = menu_btn(p, m);
        if (!strip_box_open(p->menu[m])) {
            if (b[BTN_PRESSED])
                strip_pressed(b, 0);
        } else {
            p->menu[m][W_DIRTY] = 1;              /* drawn again over the roll's own redraws (the playhead) */
        }
    }
    int f = fold_of(roll);                        /* the key strip's double-tap changes it too */
    if (f != p->fold) {
        p->fold = (uint8_t)f;
        strip_label(p->btn[B_FOLD], fold_names[f]);
    }
    int was = drum_page_up(mem);
    if (drum_page_tick(mem, view)) {              /* batch 7: a Drum sequence shows its own view (drumpage2.c), no GEN */
        mut_ui_tick(mem, view, 0, p->menu[M_CLEAR]);          /* before the CLR box: a MUT box shuts */
        drum_clr(p, mem, view);
        return;
    }
    if (was)                                      /* Drum left with its box open: not to be the strip's Clear */
        strip_box_show(p->menu[M_CLEAR], view + VIEW_EDIT, 0);
    gen_tick_b2(mem, view);                       /* the GEN page (genpage2.c) */
    mut_tick(p, mem, view);
}

/* ---- the buttons and boxes (batch 7: moved from pianostrip.c for room in bank 1) ---- */

void pf_set_b2(uint8_t *roll, int mode);          /* pianofold2.c: 0 off, 1 notes, 2 scale */

/* a message of our own: word by word, a zeroed array would call the cave's memset */
static void clear12(uint16_t *m)
{
    for (int i = 0; i < 12; i++)
        ((volatile uint16_t *)m)[i] = 0;
}

static void stock(uint8_t *view, unsigned id)
{
    uint16_t m[12] __attribute__((aligned(4)));
    clear12(m);
    m[0] = 2;                                     /* a click (type 2), id at + 0xc, as a menu item sends it */
    m[6] = (uint16_t)id;
    fw_view_msg(view, m);
}

static void undo(uint8_t *view)
{
    uint16_t m[12] __attribute__((aligned(4)));
    clear12(m);
    m[0] = E_UNDO;                                /* as FUN_080b4dec posts UNDO's release */
    *(uint32_t *)(void *)(m + 2) = MSG_TARGET;
    m[4] = (uint16_t)(view[VIEW_SEQ] | 0x100);
    fw_post(view, m);
}

static void toggle(struct strip *p, uint8_t *view, int m)
{
    int open = !strip_box_open(p->menu[m]);
    close_menus(p);
    close_edit(view);                             /* EDIT's menu closed, EDIT up */
    if (open) {
        if (m == M_CLEAR)
            clear_labels(p, "Sel", "Seq");
        strip_box_show(p->menu[m], menu_btn(p, m), 1);
    }
}

/* From pf_view_msg, before stock: 1 = the strip's (handled), 0 = stock's. */
int ps_msg_b2(uint8_t *mem, uint8_t *view, const uint16_t *msg)
{
    struct strip *p = (struct strip *)(mem + STRIP_OFFSET);
    if (!mem || p->magic != MAGIC || p->view != view)
        return 0;                                 /* the strip of this view, if it is built */
    unsigned type = msg[0], id = msg[6];
    if ((type == 1 || type == 2) && drum_page_up(mem)) {   /* batch 7: the drum view's CLR and its box */
        if (id == E_EDIT) {
            if (type == 2) {
                close_edit(view);
                drum_page_clr(mem, !drum_page_clr(mem, -1));
            }
            return 1;
        }
        if (id == ID_CLR_SEL || id == ID_CLR_SEQ) {
            if (type == 2) {
                drum_page_clear(mem, id == ID_CLR_SEQ);
                drum_page_clr(mem, 0);
            }
            return 1;
        }
    }
    if (type == 2 && id == E_EDIT) {
        close_menus(p);                           /* EDIT opens its menu: ours close; stock goes on */
        if (gen_open_b2(mem, view))
            return 1;                             /* GEN: the page, not stock's menu */
    }
    if (id < ID_FIRST || id > ID_LAST || (type != 1 && type != 2))
        return 0;
    if ((id == ID_CLR_SEL || id == ID_CLR_SEQ) && mut_ui_lent(mem)) {
        if (type == 2)
            close_menus(p);                       /* a tap on MUT's box: done. Never a clear */
        return 1;
    }
    uint32_t now = strip_now();
    if (type == 1) {                              /* a press */
        if (id < ID_FIRST + BUTTONS)
            strip_down(&p->tap[id - ID_FIRST], now);
        return 1;
    }
    switch (id) {
    case ID_FIRST + B_FOLD:
        toggle(p, view, M_FOLD);
        break;
    case ID_FIRST + B_CLEAR:
        if (strip_double(&p->tap[B_CLEAR], now)) {
            close_menus(p);                       /* the box the first tap opened */
            undo(view);
        } else {
            toggle(p, view, M_CLEAR);
        }
        break;
    case ID_FIRST + B_COPY: {
        int second = strip_double(&p->tap[B_COPY], now);
        close_menus(p);
        if (!p->copied) {
            stock(view, E_COPY);
            p->copied = 1;
            strip_label(p->btn[B_COPY], "Paste");
        } else if (second) {
            stock(view, E_CUT);                   /* the second tap of a double-tap: cut (the copy stands) */
        } else {
            stock(view, E_PASTE);
            p->copied = 0;
            strip_label(p->btn[B_COPY], "Copy");
        }
        break;
    }
    case ID_FIRST + B_DOUBLE:
        close_menus(p);
        stock(view, strip_long(&p->tap[B_DOUBLE], now) ? E_IMPORT : E_DOUBLE);
        break;
    case ID_CLR_SEL:
    case ID_CLR_SEQ:
        close_menus(p);
        stock(view, id == ID_CLR_SEL ? E_CLEAR_SEL : E_CLEAR_SEQ);
        break;
    default:                                     /* Fold: Off / Notes / Scale */
        close_menus(p);
        pf_set_b2(view + VIEW_ROLL, (int)(id - ID_FOLD_OFF));
        break;
    }
    return 1;
}
