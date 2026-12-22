/*
 * Piano roll strip, bank 2 half (GEN 1d): the per-frame tick of pianostrip.c's ps_tick, moved here for room in bank 1.
 * Builds the strip once, then keeps the boxes, the labels and the pressed looks right, and runs the GEN page's tick.
 * Bank 1's ps_tick is `if (b2_live()) ps_tick_b2(master_block(), roll)`: with bank 2 not live no strip is built and the
 * page is stock's (the touch / key paths all test the block's magic first). GUI task. Uses the strip kit's bank 2 copy
 * (strip2_*, strip.h): bank 2 calls nothing in the cave.
 */
#define STRIP_B2
#include "pianostrip.h"

#define FN(addr) ((addr) | 1u)

typedef void (*w_ptr_fn)(uint8_t *w, const void *p);
typedef void (*w_int_fn)(uint8_t *w, int v);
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
    if (now - p->seen > SEEN_MS)                  /* back on the page: no box left from the last visit */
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
    gen_tick_b2(mem, view);                       /* the GEN page (genpage2.c) */
}
