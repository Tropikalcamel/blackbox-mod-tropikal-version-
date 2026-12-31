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
#include "follow.h"

const char *sp_role_name(unsigned r);                  /* seqpage2.c */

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
/* the header row's other widgets (rects read in the emulator: grid 0 / 38, A 39 / 38, mode 78 / 62, EDIT 141 / 62, Event 204 / 74, grid 279 / 38) */
#define VIEW_MODE     0xe230                      /* the mode button (id 0xe6) */
#define VIEW_EVENT    0xb81c                      /* the Event button (id 0xcc) */
#define VIEW_GRID2    0xba10                      /* the right grid (id 0x11c) */
#define VIEW_EVENT_ON 0xb8b2
#define DOTS_W        62                          /* "..." is GEN's old width; the mode button gets what is left */
#define DOTS_ITEM_W   116                         /* stock's EDIT menu item (its column width) */
#define DOTS_ITEMS    4
#define ID_DOTS_GEN   0x28                        /* the EDIT menu's first four items keep their ids (Cut, Copy, Paste, Clear Seq): */
#define ID_DOTS_EVENT 0x29                        /* ... here they are GEN (CLR on a Drum sequence, RESET on Euclid), EVENT (not on Euclid), FOLLOW, AUTO */
#define ID_DOTS_FOLLOW 0x2a
#define ID_DOTS_AUTO  0x25
#define F_LAID        1u                          /* struct strip pad0 bits: the header is laid out, */
#define F_DRUM        2u                          /* the first row reads CLR, */
#define F_EVENT       4u                          /* EVENT is lit, */
#define F_FOLLOW      8u                          /* the menu shows FOLLOW. pad1: bits 0 .. 1 the lit row, 8 .. 23 the knob counts */
#define F_EUCLID      16u                         /* the rows are Euclid's: RESET, FOLLOW, AUTO */
#define DOTS_GREY     9                           /* palette index of a dim label (the unselected "ROOT" look) */
#define P_ROLE        0x163
#define P_LAYER       0xc0
#define APP           ((uint8_t *)0x24020088u)
#define APP_DIRTY     0x8cc4                      /* the project is changed */
typedef uint8_t *(*cell_fn)(uint8_t *app, const void *ref, unsigned layer);
typedef uint32_t (*cell_param_fn)(const uint8_t *cell, unsigned param);
#define fw_cell       ((cell_fn)FN(0x08097ce8))
#define fw_cell_param ((cell_param_fn)FN(0x08093e9c))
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
    rep_ui_show((uint8_t *)p - STRIP_OFFSET, 0);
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
    rep_ui_build((uint8_t *)p - STRIP_OFFSET, view);
    strip_box(view, p->menu[M_FOLD], fold_items, 3, ID_FOLD_OFF, above);
    strip_box(view, p->menu[M_CLEAR], clear_items, 2, ID_CLR_SEL, above);
    rep_ui_build_pop((uint8_t *)p - STRIP_OFFSET, view);
    for (int i = 0; i < BUTTONS; i++)
        p->tap[i] = (struct tap){0, 0};
    p->copied = p->fold = p->close = p->eat = 0;
    p->pad0 = p->pad1 = 0;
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
    asked = rep_ui_asked(mem);
    if (asked) {                                  /* REP: its pop-up, alone */
        close_menus(p);
        close_edit(view);
        rep_ui_show(mem, asked == 2);
    }
    rep_ui_tick(mem, view, !pg->shown);
    mut_ui_tick(mem, view, !pg->shown, p->menu[M_CLEAR]);
}

int euclid_page_tick(uint8_t *mem, uint8_t *view);   /* euclidpage2.c, as the next two */
int auto_page_tick(uint8_t *mem, uint8_t *view);     /* autopage2.c (AUT 1a): the Automate table and curve */
void auto_page_open(uint8_t *mem, uint8_t *view);
void auto_page_close(uint8_t *mem, uint8_t *view);
int euclid_page_up(uint8_t *mem);
void euclid_page_reset(uint8_t *mem);

/* ---- THREE DOTS: "..." replaces GEN and Event in the header; its menu is stock's own EDIT menu, four rows ----
   Stock lays the header out once, in the view constructor (FUN_080c04dc: the only callers of FUN_080c5040 in the roll's code), so
   the rects written here stay. The EDIT menu (view + 0xbc10, nine items in two columns) has no other use now: its first four items
   keep their ids (0x28 Cut, 0x29 Copy, 0x2a Paste, 0x25 Clear Seq) and are relabelled GEN (CLR on a Drum sequence), EVENT, FOLLOW,
   AUTO; the other five are hidden. Those ids only ever come from this menu (the strip's own buttons post to the view directly), and
   they act only while the menu is open, so a late release does nothing. FOLLOW turns the same four items into a title and the
   Mode Matrix's three values for this sequence and pattern. */

static int seq_cell(uint8_t *view, unsigned *seq, unsigned *layer, const uint8_t **store)
{
    unsigned id = view[VIEW_SEQ];
    if ((id >> 4) > 3 || (id & 0xf) > 3)
        return -1;                                /* a Pads roll or Automation: no sequence */
    struct { uint32_t tag; uint16_t id, r; } ref = {0, (uint16_t)(id | 0x100u), 0};
    const uint8_t *a = fw_cell(APP, &ref, 0);
    unsigned l = (unsigned)fw_cell_param(a, P_LAYER) & 3u;
    *seq = (id >> 4) * 4u + (id & 0xfu);
    *layer = l;
    *store = fw_cell(APP, &ref, l);
    return follow_index((int)*seq, l);
}

static char *put(char *d, const char *s)
{
    while (*s)
        *d++ = *s++;
    *d = 0;
    return d;
}

static char *num3(char *p, unsigned v)
{
    if (v >= 100)
        *p++ = (char)('0' + v / 100), v %= 100, *p++ = (char)('0' + v / 10);
    else if (v >= 10)
        *p++ = (char)('0' + v / 10);
    *p++ = (char)('0' + v % 10);
    *p = 0;
    return p;
}

/* a button's label, only when it reads otherwise (the text is at label + 0x31, the label at button + 0x34) */
static void set_label(uint8_t *btn, const char *s)
{
    const char *t = (const char *)(btn + 0x34 + 0x31);
    int same = 1;
    for (int i = 0; i < 31 && (s[i] || t[i]); i++)
        if (s[i] != t[i]) {
            same = 0;
            break;
        }
    if (!same)
        strip_label(btn, s);
}

static void set_pressed(uint8_t *btn, int on)
{
    if ((btn[BTN_PRESSED] != 0) != (on != 0))
        strip_pressed(btn, on);
}

/* a setting to the app, as the roll's own rows do (stock's 0x6e: the cell at + 8, the param at + 0xc, the value at + 0x10): it lands
   in the pattern being edited and the app marks the project changed */
static void post_set(uint8_t *view, unsigned param, int value)
{
    uint32_t w[6];                                /* word by word: no zeroed array (a memset in the cave) */
    w[0] = 0x6e;
    w[1] = MSG_TARGET;
    w[2] = (unsigned)view[VIEW_SEQ] | 0x100u;
    w[3] = param;
    w[4] = (uint32_t)value;
    w[5] = 0;
    fw_post(view, (const uint16_t *)w);
}

static unsigned role_of(const struct follow_block *f, int cell, const uint8_t *store)
{
    return f->role[cell] >= FOLLOW_ROLE_MIN ? f->role[cell] : fw_cell_param(store, P_ROLE);
}

/* the four rows as FOLLOW: a title, then Role / Independence / Link, the lit one (p->pad1 & 3) is the one the knobs turn */
static void follow_labels(struct strip *p, uint8_t *mem, uint8_t *view)
{
    unsigned seq, layer;
    const uint8_t *store;
    int cell = seq_cell(view, &seq, &layer, &store);
    struct follow_block *f = follow_get(mem);
    char t[3][24];
    unsigned role = 0, ind = 0, link = 0;
    if (cell >= 0 && f) {
        role = role_of(f, cell, store);
        ind = f->indep[cell];
        link = f->link[cell];
    }
    put(put(t[0], "Role: "), sp_role_name(role));
    num3(put(t[1], "Independence: "), ind);
    if (link)
        num3(put(t[2], "Link: Seq "), link);
    else
        put(t[2], "Link: None");
    uint8_t *menu = view + VIEW_MENU;
    for (int i = 0; i < 3; i++) {
        uint8_t *it = menu + 0x34 + 0xa0 * (i + 1);
        set_label(it, t[i]);
        set_pressed(it, (p->pad1 & 3u) == (unsigned)i);
    }
}

/* FOLLOW tapped: the menu stays open, centred, wide enough for "Independence: 100"; Role is lit */
static void follow_open(struct strip *p, uint8_t *mem, uint8_t *view)
{
    uint8_t *menu = view + VIEW_MENU;
    p->pad0 |= F_FOLLOW;
    p->pad1 = 0;                                  /* Role lit, no knob counts yet */
    for (int i = 0; i < DOTS_ITEMS; i++)
        strip_rect(menu + 0x34 + 0xa0 * i, (struct rect){54, 147 - 35 * i, 212, 31});
    if (menu[0x34 + 0xa0 + W_HIDDEN])             /* Euclid's menu has no EVENT row, FOLLOW needs all four */
        strip_hide(menu + 0x34 + 0xa0, 0);
    menu[0x34 + 0xa0 * 3 + 0x34 + 0x53] = 3;      /* the fourth row is Link now, not the dim AUTO */
    set_pressed(menu + 0x34, 0);
    strip_label(menu + 0x34, "FOLLOW");
    follow_labels(p, mem, view);
}

/* a knob turned in FOLLOW: the lit row, one step a detent, no wrap */
static void follow_step(struct strip *p, uint8_t *mem, uint8_t *view, int steps)
{
    unsigned seq, layer;
    const uint8_t *store;
    int cell = seq_cell(view, &seq, &layer, &store);
    struct follow_block *f = follow_get(mem);
    if (cell < 0 || !f)
        return;
    int lit = (int)(p->pad1 & 3u);
    if (lit == 0) {                               /* Role: the matrix's order, 0 .. 20; stored 0 .. 12 through the app, 13 .. 20 in the block */
        int cur = (int)role_of(f, cell, store), nr = cur + steps;
        nr = nr < 0 ? 0 : nr > FOLLOW_ROLE_MAX ? FOLLOW_ROLE_MAX : nr;
        if (nr == cur)
            return;
        if (nr >= FOLLOW_ROLE_MIN) {
            f->role[cell] = (uint8_t)nr;
            if (fw_cell_param(store, P_ROLE) != 0)
                post_set(view, P_ROLE, 0);        /* an older build shows None */
        } else {
            f->role[cell] = 0;
            post_set(view, P_ROLE, nr);
        }
    } else if (lit == 1) {
        int v = (int)f->indep[cell] + steps;
        f->indep[cell] = (uint8_t)(v < 0 ? 0 : v > FOLLOW_INDEP_MAX ? FOLLOW_INDEP_MAX : v);
        APP[APP_DIRTY] = 1;                       /* the project is changed (the sidecar is saved with it) */
    } else {
        int l = f->link[cell], dir = steps < 0 ? -1 : 1;
        for (int n = steps < 0 ? -steps : steps; n > 0; n--) {
            int nx = l + dir;
            if (nx == (int)seq + 1)
                nx += dir;                        /* not itself */
            if (nx < 0 || nx > FOLLOW_LINK_MAX)
                break;
            l = nx;
        }
        f->link[cell] = (uint8_t)l;
        APP[APP_DIRTY] = 1;
    }
}

/* The roll view's knob notifications, first (gen_note_b2): while the menu is open every knob is ours, so none reaches the roll or the
   Event bar; in FOLLOW they turn the lit row. 1 = taken */
int dots_knob(uint8_t *mem, uint8_t *view, const uint16_t *msg)
{
    struct strip *p = (struct strip *)(mem + STRIP_OFFSET);
    if (!mem || p->magic != MAGIC || p->view != view || view[VIEW_MENU + W_HIDDEN] || msg[0] != 0x32)
        return 0;
    if (p->pad0 & F_FOLLOW) {
        int acc = (int16_t)(p->pad1 >> 8) + *(const int32_t *)(const void *)(msg + 8), steps = acc / 400;
        acc -= steps * 400;
        p->pad1 = (p->pad1 & 0xffu) | (uint32_t)(uint16_t)(int16_t)acc << 8;
        if (steps)
            follow_step(p, mem, view, steps);
    }
    return 1;
}

/* The EDIT menu widget (view + 0xbc10) is a dead surface in stock (its touch slots are the widget base's no-ops), so a tap beside the rows did
   nothing. Its vtable is stock's (0x080f1458) with slot 4 (touch down: take it) and slot 6 (touch up: shut the menu) ours. */
static int dots_menu_down(uint8_t *menu, const void *pt, int a, int b)
{
    (void)menu, (void)pt, (void)a, (void)b;
    return 1;
}

static int dots_menu_up(uint8_t *menu, const void *pt, int a, int b)
{
    (void)pt, (void)a, (void)b;
    fw_menu_hide(menu, 1);                        /* a tap outside the rows: shut, "..." up (dots_tick puts the four rows back) */
    strip_pressed(menu - VIEW_MENU + VIEW_EDIT, 0);
    return 1;
}

static const void *const dots_menu_vt[16] = {
    (const void *)0x080bd783u, (const void *)0x080bd7b5u, (const void *)0x080aeb1du, (const void *)0x080aebabu,
    (const void *)dots_menu_down, (const void *)0x080a3315u, (const void *)dots_menu_up, (const void *)0x080bd249u,
    (const void *)0x080a3715u, (const void *)0x080a3317u, (const void *)0x080aeb5fu, (const void *)0x080bd24du,
    (const void *)0x080bd25du, (const void *)0x080a3321u, (const void *)0u,          (const void *)0u,
};

/* every frame: the header, the menu's rows, EVENT's lit look, FOLLOW's values */
static void dots_tick(struct strip *p, uint8_t *mem, uint8_t *view)
{
    struct rect g2 = *(const struct rect *)(view + VIEW_GRID2 + 4);
    struct rect md = *(const struct rect *)(view + VIEW_MODE + 4);
    struct rect ed = *(const struct rect *)(view + VIEW_EDIT + 4);
    int32_t dx = g2.x - 1 - DOTS_W;
    uint8_t *menu = view + VIEW_MENU;
    int drum = drum_page_up(mem), euc = euclid_page_up(mem);
    if (!!(p->pad0 & F_EUCLID) != euc)            /* to or from Euclid: the rows are laid again */
        p->pad0 &= ~(F_LAID | F_FOLLOW);
    if ((p->pad0 & F_FOLLOW) && menu[W_HIDDEN])   /* FOLLOW shut (BACK, a tap outside, the page left): the four rows again */
        p->pad0 &= ~(F_FOLLOW | F_LAID);
    if (!(p->pad0 & F_LAID) || ed.x != dx) {
        *(const void *const **)(void *)menu = dots_menu_vt;
        strip_rect(view + VIEW_EDIT, (struct rect){dx, ed.y, DOTS_W, ed.h});
        strip_rect(view + VIEW_MODE, (struct rect){md.x, md.y, dx - 1 - md.x, md.h});
        strip_label(view + VIEW_EDIT, "...");
        *(int32_t *)(void *)(menu + 0x1308) = DOTS_ITEMS;
        for (int i = 0; i < 9; i++) {
            uint8_t *it = menu + 0x34 + 0xa0 * i;
            if (i < DOTS_ITEMS) {
                strip_rect(it, (struct rect){dx + DOTS_W - DOTS_ITEM_W, 147 - 35 * (euc && i ? i - 1 : i), DOTS_ITEM_W, 31});
                if (i == 1 && (menu + 0x34 + 0xa0)[W_HIDDEN] != euc)
                    strip_hide(it, euc);                               /* Euclid: no EVENT row, the two below move up */
                strip_label(it, i == 1 ? "EVENT" : i == 2 ? "FOLLOW" : i == 3 ? "AUTO" : euc ? "RESET" : drum ? "CLR" : "GEN");
                set_pressed(it, 0);                                    /* (stock's pressed look sets the label colour: before ours) */
                it[0x34 + 0x53] = 3;                                   /* AUTO is live from AUT 1a (the colour byte at label + 0x53) */
            } else {
                strip_hide(it, 1);
            }
        }
        p->pad0 = (p->pad0 & ~(F_DRUM | F_EVENT | F_EUCLID)) | F_LAID | (drum ? F_DRUM : 0u) | (euc ? F_EUCLID : 0u);
    }
    if (!view[VIEW_EVENT + W_HIDDEN])
        strip_hide(view + VIEW_EVENT, 1);
    if (p->pad0 & F_FOLLOW) {
        follow_labels(p, mem, view);
        return;
    }
    if (!!(p->pad0 & F_DRUM) != drum) {           /* the first row: CLR on a Drum sequence, else GEN */
        strip_label(menu + 0x34, drum ? "CLR" : "GEN");
        p->pad0 = drum ? p->pad0 | F_DRUM : p->pad0 & ~F_DRUM;
    }
    int ev = view[VIEW_EVENT_ON] != 0;
    if (!!(p->pad0 & F_EVENT) != ev) {            /* EVENT is lit while the Event bar is on */
        strip_pressed(menu + 0x34 + 0xa0, ev);
        p->pad0 = ev ? p->pad0 | F_EVENT : p->pad0 & ~F_EVENT;
    }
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
    if (now - p->seen > SEEN_MS) {
        close_menus(p);
        close_edit(view);                         /* the "..." menu too: the page is entered with nothing open */
    }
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
    if (auto_page_tick(mem, view)) {              /* AUT 1a: the Automate table / curve, over whatever the mode is */
        dots_tick(p, mem, view);
        return;
    }
    if (euclid_page_tick(mem, view)) {            /* Euclid Pads: its own view (euclidpage2.c), no GEN, no Drum */
        dots_tick(p, mem, view);                  /* the "..." menu: RESET, FOLLOW, AUTO */
        rep_ui_tick(mem, view, 0);
        mut_ui_tick(mem, view, 0, p->menu[M_CLEAR]);
        return;
    }
    int was = drum_page_up(mem);
    dots_tick(p, mem, view);
    if (drum_page_tick(mem, view)) {              /* batch 7: a Drum sequence shows its own view (drumpage2.c), no GEN */
        int asked = rep_ui_asked(mem);
        if (asked) {                              /* REP on its Event bar: the pop-up, alone */
            drum_page_clr(mem, 0);
            close_edit(view);
        }
        if (asked || !was || drum_page_clr(mem, -1) || !view[VIEW_MENU + W_HIDDEN])
            rep_ui_show(mem, was && asked == 2);
        rep_ui_tick(mem, view, 1);
        mut_ui_tick(mem, view, 0, p->menu[M_CLEAR]);          /* before the CLR box: a MUT box shuts */
        drum_clr(p, mem, view);
        return;
    }
    if (was) {                                    /* Drum left with its box open: not to be the strip's Clear; REP's pop-up shuts */
        strip_box_show(p->menu[M_CLEAR], view + VIEW_EDIT, 0);
        rep_ui_show(mem, 0);
    }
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
    if ((type == 1 || type == 2) && (id == ID_DOTS_GEN || id == ID_DOTS_EVENT || id == ID_DOTS_FOLLOW || id == ID_DOTS_AUTO)) {
        /* a row of the "..." menu. These ids come from no other widget the player can reach, so whatever the state they never go on
           to stock (Cut, Copy, Paste, Clear Seq); a release with the menu shut (a late one) does nothing */
        if (type == 2 && !view[VIEW_MENU + W_HIDDEN]) {
            if (p->pad0 & F_FOLLOW) {             /* a tap lights that row (the title row is not one) */
                if (id != ID_DOTS_GEN)
                    p->pad1 = id == ID_DOTS_EVENT ? 0u : id == ID_DOTS_FOLLOW ? 1u : 2u;     /* the row; the knob counts start again */
            } else if (id == ID_DOTS_GEN) {
                close_edit(view);
                if (euclid_page_up(mem))
                    euclid_page_reset(mem);
                else if (drum_page_up(mem))
                    drum_page_clr(mem, !drum_page_clr(mem, -1));   /* CLR: its box (drum_clr) */
                else {
                    auto_page_close(mem, view);       /* AUT 1b.3: over GEN the page would stay and GEN never show */
                    gen_open_b2(mem, view);
                }
            } else if (id == ID_DOTS_EVENT) {
                close_edit(view);
                close_menus(p);
                stock(view, 0xcc);                /* stock's Event toggle (FUN_080c0a40, id 0xcc); its button is hidden */
            } else if (id == ID_DOTS_FOLLOW) {
                follow_open(p, mem, view);
            } else {                              /* AUTO: the Automate table of this pattern */
                close_edit(view);
                close_menus(p);
                auto_page_open(mem, view);
            }
        }
        return 1;
    }
    if ((type == 1 || type == 2) && drum_page_up(mem)) {   /* batch 7: the drum view's CLR box */
        if (id == ID_CLR_SEL || id == ID_CLR_SEQ) {
            if (type == 2) {
                drum_page_clear(mem, id == ID_CLR_SEQ);
                drum_page_clr(mem, 0);
            }
            return 1;
        }
    }
    if (type == 2 && id == E_EDIT)
        close_menus(p);                           /* "...": stock opens its EDIT menu (four rows now); the boxes close */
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
