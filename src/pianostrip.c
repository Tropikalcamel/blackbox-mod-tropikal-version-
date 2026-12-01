/*
 * Piano roll strip (SEQ 0c.8): a row of four buttons along the bottom of the sequence page, doing the EDIT menu's
 * jobs hands-on, like the slicer's Split / Join / Scan / Grid row.
 *   Fold   - opens a small box: Off / Notes / Scale (pianofold.c's pf_set). The label shows the fold in use.
 *   Copy   - tap: Copy Seq, and the button turns into Paste. A second tap within 400 ms: Cut Seq instead (copied, then
 *            cleared). Paste: Paste Seq, and the button is Copy again.
 *   Clear  - opens a small box: Sel (stock's Clear Sel) / Seq (Clear Seq).
 *   Double - tap: Double. Held 500 ms or more: Import.
 * A box opens centred over the roll, which stays in view around it. It closes by its button again, by a tap anywhere
 * on the roll (that tap does nothing else), or by BACK (which then stays on the page).
 * Every action is the EDIT menu's own: the view's handler (FUN_080c0a40) gets the click it would get from the menu
 * item (ids 0x29 Copy, 0x28 Cut, 0x2a Paste, 0x25 Clear Seq, 0x199 Clear Sel, 0x186 Double, 0x12 Import), so the
 * app does the work as before. EDIT itself stays until GEN takes its place.
 *
 * Stock pieces: buttons (FUN_080a3d34, 0xa0 bytes: id at + 0x14, rect at + 4 set through FUN_080a3758, label
 * FUN_080a3dec, pressed look FUN_080a3e00 / + 0x96; a press posts type 1, a release type 2, id at msg + 0xc, to the
 * parent), menus as EDIT's (FUN_080bd2e4, 0x1310 bytes; items FUN_080bd5b8, laid out when added: one column of
 * + 0x1308 rows, + 0x130c wide, centred in the menu's rect when the anchor + 0x12fc is 0; hidden + 0x30 via
 * FUN_080bd24c; the draw fills the menu's rect with the dark background, then the items), the view's child list
 * (FUN_080aec44 appends: under what is already there; FUN_080aec90 to the front: menus over everything).
 * Geometry (y up, the view 320 x 182 at 0, 0, the header above it at 182): the roll's rect comes through
 * FUN_080bb388 from the view constructor and both halves of FUN_080c0480 (the bottom-16 px shrink), all hooked: the
 * strip takes the bottom 32 px of whatever the roll was given, so it sits above that 16 px band when it is on.
 * BACK: the app's key handler FUN_080a2e60 (msg type 0x0c, then a switch on the screen) is wrapped; while the page is
 * on screen with a box (or EDIT's menu) open, BACK only asks the GUI task to close it.
 * Memory: the buttons and menus are 0x2c70 bytes in master.c's SDRAM block (STRIP_OFFSET). They are built on the
 * roll's first frame, not in the view constructor: the block is taken by the audio engine's start-up and the GUI
 * may be built first. No block: no strip, the page is stock. GUI task, except ps_key (app task: reads, and sets one
 * byte for the GUI task).
 */
#include <stdint.h>

#define FN(addr) ((addr) | 1u)

struct rect { int32_t x, y, w, h; };

typedef void (*w_fn)(uint8_t *w);
typedef void (*w_int_fn)(uint8_t *w, int v);
typedef void (*w_ptr_fn)(uint8_t *w, const void *p);
typedef void (*child_fn)(uint8_t *parent, uint8_t *child);
typedef void (*menu_add_fn)(uint8_t *menu, const char *label, int id, int style);
typedef int (*msg_fn)(uint8_t *view, const uint16_t *msg);
typedef int (*touch_fn)(uint8_t *roll, const void *pt, int a, int b);
typedef void (*key_fn)(uint8_t *app, const uint16_t *msg);
typedef uint32_t (*ticks_fn)(void);

#define fw_button     ((w_fn)FN(0x080a3d34))
#define fw_rect       ((w_ptr_fn)FN(0x080a3758))
#define fw_label      ((w_ptr_fn)FN(0x080a3dec))
#define fw_pressed    ((w_int_fn)FN(0x080a3e00))
#define fw_menu       ((w_fn)FN(0x080bd2e4))
#define fw_menu_add   ((menu_add_fn)FN(0x080bd5b8))
#define fw_menu_hide  ((w_int_fn)FN(0x080bd24c))
#define fw_add_child  ((child_fn)FN(0x080aec44))
#define fw_to_front   ((child_fn)FN(0x080aec90))
#define fw_roll_rect  ((w_ptr_fn)FN(0x080bb388))
#define fw_view_msg   ((msg_fn)FN(0x080c0a40))
#define fw_roll_down  ((touch_fn)FN(0x080ba630))  /* the roll's vtable 0x080f13dc, slots 4 .. 6 */
#define fw_roll_move  ((touch_fn)FN(0x080bb570))
#define fw_roll_up    ((touch_fn)FN(0x080bc580))
#define fw_key        ((key_fn)FN(0x080a2e60))
#define fw_ticks      ((ticks_fn)FN(0x08088d20))  /* xTaskGetTickCount: 1 ms */

uint8_t *master_block(void);                      /* master.c */
void pf_set(uint8_t *roll, int mode);             /* pianofold.c: 0 off, 1 notes, 2 scale */

#define PRISM_BYTES   0x56800u
#define STRIP_OFFSET  (PRISM_BYTES + 0x3f110u)    /* master.c: EXTRA_BYTES gives it 0x3000 */
#define MAGIC         0x50535432u                 /* "PST2" */

#define VIEW_ROLL     0x38
#define VIEW_MENU     0xbc10                      /* EDIT's menu */
#define VIEW_EDIT     0xb8bc                      /* the EDIT button */
#define ROLL_FOLD     0xb2b4
#define ROLL_SCALE    0xb2b5
#define BTN_PRESSED   0x96
#define MENU_HIDDEN   0x30
#define DIRTY         0x31
#define KEY_BACK      0x0c

#define STRIP_H       32
#define BTN_W         80
#define ROW_H         36                          /* the menu's row: (h - 4) / rows; items ROW_H - 4 high */
#define BOX_W         (BTN_W + 8)
#define SEEN_MS       150                         /* the page counts as on screen this long after its last frame */

enum { B_FOLD, B_COPY, B_CLEAR, B_DOUBLE, BUTTONS };
enum { M_FOLD, M_CLEAR, MENUS };
#define ID_FIRST      0x7e2                       /* pianofold.c has 0x7e0 / 0x7e1 */
#define ID_FOLD_OFF   (ID_FIRST + BUTTONS)        /* 0x7e6 .. 0x7e8: Off, Notes, Scale */
#define ID_CLR_SEL    (ID_FOLD_OFF + 3)           /* 0x7e9 */
#define ID_CLR_SEQ    (ID_CLR_SEL + 1)            /* 0x7ea */
#define ID_LAST       ID_CLR_SEQ

#define E_COPY        0x29                        /* the EDIT menu's ids, as the view handles them */
#define E_CUT         0x28
#define E_PASTE       0x2a
#define E_CLEAR_SEQ   0x25
#define E_CLEAR_SEL   0x199
#define E_DOUBLE      0x186
#define E_IMPORT      0x12
#define E_EDIT        0x27                        /* the EDIT button */

#define CUT_MS        400
#define IMPORT_MS     500

struct strip {
    uint32_t magic;
    uint8_t *view;
    uint32_t down;                                /* when Double went down */
    uint32_t copied_at;                           /* when Copy copied */
    uint32_t seen;                                /* the page's last frame */
    int32_t y;                                    /* the strip's y now */
    uint8_t copied;                               /* the button reads Paste */
    uint8_t fold;                                 /* the fold the Fold label shows */
    uint8_t close;                                /* BACK asked (app task): close the boxes */
    uint8_t eat;                                  /* a roll touch that closed a box: its move / up are not the roll's */
    uint8_t btn[BUTTONS][0xb4];
    uint8_t menu[MENUS][0x1310];
};
_Static_assert(sizeof(struct strip) <= 0x3000, "master.c's EXTRA_BYTES gives the strip 0x3000");

static const char *const fold_names[3] = {"Fold", "Fold N", "Fold S"};

static struct strip *block(void)
{
    uint8_t *mem = master_block();
    return mem ? (struct strip *)(mem + STRIP_OFFSET) : 0;
}

/* the strip of this view, if it is built */
static struct strip *built(uint8_t *view)
{
    struct strip *p = block();
    return p && p->magic == MAGIC && p->view == view ? p : 0;
}

static void stock(uint8_t *view, unsigned id)
{
    uint16_t m[12] = {2};                         /* a click (type 2), id at + 0xc, as a menu item sends it */
    m[6] = (uint16_t)id;
    fw_view_msg(view, m);
}

static int fold_of(const uint8_t *roll)
{
    return !roll[ROLL_FOLD] ? 0 : roll[ROLL_SCALE] ? 2 : 1;
}

static int any_open(const struct strip *p)
{
    return !p->menu[M_FOLD][MENU_HIDDEN] || !p->menu[M_CLEAR][MENU_HIDDEN];
}

static uint8_t *menu_btn(struct strip *p, int m)
{
    return p->btn[m == M_FOLD ? B_FOLD : B_CLEAR];
}

static void close_menus(struct strip *p)
{
    for (int m = 0; m < MENUS; m++) {
        if (!p->menu[m][MENU_HIDDEN])
            fw_menu_hide(p->menu[m], 1);          /* hiding redraws the whole view: the roll comes back under it */
        fw_pressed(menu_btn(p, m), 0);
    }
}

static void place(struct strip *p, int32_t y)
{
    p->y = y;
    for (int i = 0; i < BUTTONS; i++) {
        struct rect r = {i * BTN_W, y, BTN_W, STRIP_H};
        fw_rect(p->btn[i], &r);
    }
}

static void build(struct strip *p, uint8_t *view)
{
    static const char *const names[BUTTONS] = {"Fold", "Copy", "Clear", "Double"};
    for (int i = 0; i < BUTTONS; i++) {
        uint8_t *b = p->btn[i];
        fw_button(b);
        *(int32_t *)(b + 0x14) = ID_FIRST + i;
        fw_label(b, names[i]);
        fw_add_child(view, b);                    /* at the end of the list: under the menus and panels */
    }
    place(p, 0);
    static const char *const items[5] = {"Off", "Notes", "Scale", "Sel", "Seq"};
    for (int m = 0; m < MENUS; m++) {
        uint8_t *u = p->menu[m];
        int first = m == M_FOLD ? 0 : 3, n = m == M_FOLD ? 3 : 2, h = n * ROW_H + 4;
        fw_menu(u);
        /* the box: centred over the roll's area above the strip (STRIP_H .. 182) */
        *(struct rect *)(u + 4) = (struct rect){(320 - BOX_W) / 2, STRIP_H + (182 - STRIP_H - h) / 2, BOX_W, h};
        *(int32_t *)(u + 0x1308) = n;             /* one column */
        *(int32_t *)(u + 0x130c) = BTN_W;
        for (int i = 0; i < n; i++)
            fw_menu_add(u, items[first + i], ID_FOLD_OFF + first + i, 0xf);
        fw_add_child(view, u);
        fw_menu_hide(u, 1);
        fw_to_front(view, u);
    }
    p->copied = p->fold = p->close = p->eat = 0;
    p->view = view;
    p->magic = MAGIC;
}

/* The roll's rect, from the view constructor and FUN_080c0480 (bl FUN_080bb388): its bottom 32 px go to the strip. */
void ps_roll_rect(uint8_t *roll, const struct rect *r)
{
    struct strip *p = built(roll - VIEW_ROLL);
    if (!p) {
        fw_roll_rect(roll, r);
        return;
    }
    if (p->y != r->y)
        place(p, r->y);
    struct rect s = {r->x, r->y + STRIP_H, r->w, r->h - STRIP_H};
    fw_roll_rect(roll, &s);
}

/* From pf_tick, every frame the roll is on screen: build once, then keep the boxes, labels and pressed looks right. */
void ps_tick(uint8_t *roll)
{
    uint8_t *view = roll - VIEW_ROLL;
    struct strip *p = block();
    if (!p)
        return;
    uint32_t now = fw_ticks();
    if (p->magic != MAGIC || p->view != view) {
        build(p, view);
        p->seen = now;
        ps_roll_rect(roll, (const struct rect *)(roll + 4));   /* the current layout, with the strip */
        return;
    }
    if (now - p->seen > SEEN_MS)
        close_menus(p);                           /* back on the page: no box left over from the last visit */
    p->seen = now;
    if (p->close) {                               /* BACK */
        p->close = 0;
        close_menus(p);
        if (!view[VIEW_MENU + MENU_HIDDEN]) {
            fw_menu_hide(view + VIEW_MENU, 1);
            fw_pressed(view + VIEW_EDIT, 0);
        }
    }
    for (int m = 0; m < MENUS; m++) {
        uint8_t *b = menu_btn(p, m);
        if (p->menu[m][MENU_HIDDEN]) {
            if (b[BTN_PRESSED])
                fw_pressed(b, 0);
        } else {
            p->menu[m][DIRTY] = 1;                /* drawn again over the roll's own redraws (the playhead) */
        }
    }
    int f = fold_of(roll);                        /* the key strip's double-tap changes it too */
    if (f != p->fold) {
        p->fold = (uint8_t)f;
        fw_label(p->btn[B_FOLD], fold_names[f]);
    }
}

static void toggle(struct strip *p, uint8_t *view, int m)
{
    int open = p->menu[m][MENU_HIDDEN];           /* hidden now: open it */
    close_menus(p);
    fw_menu_hide(view + VIEW_MENU, 1);            /* EDIT's menu closed, EDIT up */
    fw_pressed(view + VIEW_EDIT, 0);
    if (open) {
        fw_menu_hide(p->menu[m], 0);
        fw_pressed(menu_btn(p, m), 1);
    }
}

/* From pf_view_msg, before stock: 1 = the strip's (handled), 0 = stock's. */
int ps_msg(uint8_t *view, const uint16_t *msg)
{
    struct strip *p = built(view);
    if (!p)
        return 0;
    unsigned type = msg[0], id = msg[6];
    if (type == 2 && id == E_EDIT)
        close_menus(p);                           /* EDIT opens its menu: ours close; stock goes on */
    if (id < ID_FIRST || id > ID_LAST || (type != 1 && type != 2))
        return 0;
    uint32_t now = fw_ticks();
    if (type == 1) {                              /* a press */
        if (id == ID_FIRST + B_DOUBLE)
            p->down = now;
        return 1;
    }
    switch (id) {
    case ID_FIRST + B_FOLD:
        toggle(p, view, M_FOLD);
        break;
    case ID_FIRST + B_CLEAR:
        toggle(p, view, M_CLEAR);
        break;
    case ID_FIRST + B_COPY:
        close_menus(p);
        if (!p->copied) {
            stock(view, E_COPY);
            p->copied = 1;
            p->copied_at = now;
            fw_label(p->btn[B_COPY], "Paste");
        } else if (now - p->copied_at < CUT_MS) {
            stock(view, E_CUT);                   /* the second tap of a double-tap: cut (the copy stands) */
            p->copied_at = now - CUT_MS;
        } else {
            stock(view, E_PASTE);
            p->copied = 0;
            fw_label(p->btn[B_COPY], "Copy");
        }
        break;
    case ID_FIRST + B_DOUBLE:
        close_menus(p);
        stock(view, now - p->down >= IMPORT_MS ? E_IMPORT : E_DOUBLE);
        break;
    case ID_CLR_SEL:
    case ID_CLR_SEQ:
        close_menus(p);
        stock(view, id == ID_CLR_SEL ? E_CLEAR_SEL : E_CLEAR_SEQ);
        break;
    default:                                      /* Fold: Off / Notes / Scale */
        close_menus(p);
        pf_set(view + VIEW_ROLL, (int)(id - ID_FOLD_OFF));
        break;
    }
    return 1;
}

/* The roll's touch (its vtable, slots 4 .. 6): with a box open, a touch on the roll closes it and is eaten whole. */
int ps_roll_down(uint8_t *roll, const void *pt, int a, int b)
{
    struct strip *p = built(roll - VIEW_ROLL);
    if (p && any_open(p)) {
        close_menus(p);
        p->eat = 1;
        return 1;
    }
    if (p)
        p->eat = 0;
    return fw_roll_down(roll, pt, a, b);
}

int ps_roll_move(uint8_t *roll, const void *pt, int a, int b)
{
    struct strip *p = built(roll - VIEW_ROLL);
    return p && p->eat ? 1 : fw_roll_move(roll, pt, a, b);
}

int ps_roll_up(uint8_t *roll, const void *pt, int a, int b)
{
    struct strip *p = built(roll - VIEW_ROLL);
    if (p && p->eat) {
        p->eat = 0;
        return 1;
    }
    return fw_roll_up(roll, pt, a, b);
}

/* The app's key handler (bl FUN_080a2e60 @0x080a23cc). App task. */
void ps_key(uint8_t *app, const uint16_t *msg)
{
    struct strip *p = block();
    if (msg[0] == KEY_BACK && p && p->magic == MAGIC && fw_ticks() - p->seen <= SEEN_MS
        && (any_open(p) || !p->view[VIEW_MENU + MENU_HIDDEN])) {
        p->close = 1;                             /* the GUI task closes it on its next frame; the page stays */
        return;
    }
    fw_key(app, msg);
}
