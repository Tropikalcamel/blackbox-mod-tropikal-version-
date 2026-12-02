/*
 * The SEQS page (SEQ 0g): a third side menu, and the Mode Matrix.
 *
 * Side menu. The page's right-hand column (x 257, 62 wide, four 54 px cells) shows one of two stock panels, switched
 * by the bottom-right knob: Undo / Clr / Off (page + 0x3d5c) and A - D (page + 0x4010). The knob is a counter at
 * page + 0x1ae0 (value at + 0xc, positions at + 0x10, set by FUN_080b0984); the page's notification handler (vtable
 * slot 13, FUN_080b5284) shows A - D for any value but 0. Here it gets a third position: All / x2 / Half / Rand,
 * four buttons of our own (the strip kit's, stock's column style 5) over the same cells, both stock panels hidden.
 *   x2 / Half held: the selected sequence plays at x2 / x0.5; Rand held: Direction Random; let go, as it was.
 *   All held with one of them: all 16 sequences. Holding x2 and Half together cancels out.
 * The hold reaches the engine as a param message (P_HOLD, seqmod.c), as the app sends its own settings
 * (FUN_0804c59c, which stock's own tile tap also calls from this task); the engine keeps it per lane, apart from the
 * stored ratio and direction, so nothing held is ever saved. A speed hold let go puts the lane back in phase.
 * Buttons: a press posts type 1, a release type 2, id at + 0xc, to the page's handler (vtable slot 12, FUN_080b4dec),
 * wrapped here.
 *
 * Mode Matrix: SEQS pressed on the SEQS page opens stock's settings list (screen 0x1e, the view at GUI + 0x2a040,
 * ctor FUN_080a797c) in the pads' template: two tabs, Main (Master Seq / Master Pat / Circle: Seq 1's, GEN's
 * constraints) and Follow ("Seq 1:" .. "Seq 16:", each the role of that sequence); SEQS again, or BACK, goes back.
 * SEQ 0k: every setting is per pattern. The header row (stock's buttons hidden) holds one pattern button in the corner,
 * as the piano roll's: a tap pops stock's menu up under it (the piano roll's A - D is the same menu, FUN_080bd2e4,
 * items 0x18c ..), the shown pattern lit; a pick shows that pattern's rows (each sequence's pattern store, A .. D) and
 * its edits go there (seqmod_ui_set asks sp_pattern). It picks only what the matrix shows: nothing that plays changes.
 * The list is stock's: its rows come from FUN_08098d40 (bl @0x080a7314), here ours for the tab and pattern. A row
 * turned by a knob posts 0x3c (a list's) / 0x3d (a number's) up, value at + 0xc, its param (the row control's id) at
 * + 0x10; stock's view sends that on to the app as 0x6e with its own cell (0x080a77be). Main's rows are Seq 1's
 * settings, so that is right for them; Follow's are display-only ids (0x14e ..), so on 0h .. 0j a role turned went
 * to Seq 1 under an id no store holds, and the next redraw showed the old value: the knob looked dead. Here a role
 * row's turn goes as its own sequence's P_ROLE (0x6e, that cell). Stock redraws the rows only for its own cell's
 * changes (0x66, cell at + 8 == view + 0x38: Seq 1's); the matrix redraws for any sequence's. The view's own 0x56
 * (an edit from elsewhere) is rewritten the same way. The tabs are stock's bar with our labels (sp_tabs); a tap
 * switches them. The knobs are stock's list knobs, as on the pads' Conf list: top two scroll, bottom two change the
 * row. The title bar (FUN_0809bbf8, bl @0x080ab7b2, every frame) reads "Mode Matrix", centred on the screen.
 * The press is the app task's (the hardware button, bl set_screen @0x080a3292); the list is the GUI task's: one byte
 * (want) passes between them.
 * Memory: master.c's SDRAM block, SEQPAGE_OFFSET (0x1000). No block: the page and SEQS are stock.
 */
#include <stdint.h>
#include "strip.h"

#define FN(addr) ((addr) | 1u)

typedef void (*tick_fn)(uint8_t *page, void *arg);
typedef int (*msg_fn)(uint8_t *w, const uint16_t *msg);
typedef void (*w_int_fn)(uint8_t *w, int v);
typedef void (*screen_fn)(uint8_t *app, int id, int a, int b);
typedef void (*send_fn)(void *engine, uint32_t cell, int param, int value, int zero, unsigned layer);
typedef int (*rows_fn)(void *model, const void *cell, void *buf, int tab);
typedef void (*row_add_fn)(void *buf, int param, int value);
typedef int (*setting_fn)(const void *store, int param);
typedef int (*title_fn)(void *model, uint8_t *info);
typedef void (*cell_fn)(uint8_t *view, const void *msg);
typedef int (*tabs_fn)(void *model, const void *cell, uint8_t *info, int tab);
typedef void (*view_tab_fn)(uint8_t *view, int tab);
typedef void (*view_fn)(uint8_t *view);

#define fw_page_tick   ((tick_fn)FN(0x080b55f4))
#define fw_page_msg    ((msg_fn)FN(0x080b4dec))
#define fw_page_note   ((msg_fn)FN(0x080b5284))
#define fw_knob_range  ((w_int_fn)FN(0x080b0984))
#define fw_panel_hide  ((w_int_fn)FN(0x080b810c))
#define fw_style       ((w_int_fn)FN(0x080a3ea6))
#define fw_set_screen  ((screen_fn)FN(0x0809eaec))
#define fw_send        ((send_fn)FN(0x0804c59c))
#define fw_rows        ((rows_fn)FN(0x08098d40))
#define fw_row_add     ((row_add_fn)FN(0x080a5038))
#define fw_setting     ((setting_fn)FN(0x08093e9c))
#define fw_title       ((title_fn)FN(0x0809bbf8))
#define fw_list_cell   ((cell_fn)FN(0x080a7230))
#define fw_list_msg    ((msg_fn)FN(0x080a7468))
#define fw_list_note   ((msg_fn)FN(0x080a789c))
#define fw_tabs        ((tabs_fn)FN(0x080996b0))
#define fw_list_tabs   ((view_tab_fn)FN(0x080a7330))
#define fw_list_fill   ((view_fn)FN(0x080a729c))
#define fw_post        ((msg_fn)FN(0x080aed14))

uint8_t *master_block(void);                      /* master.c */
extern const uint16_t seqmod_role_rows[16];       /* seqmod.c */

#define PRISM_BYTES    0x56800u
#define SEQPAGE_OFFSET (PRISM_BYTES + 0x42110u)   /* master.c: EXTRA_BYTES gives it 0x2000 */
#define MAGIC          0x53514730u                /* "SQG0" */

#define APP            ((uint8_t *)0x24020088u)
#define ENGINE         ((void *)0x2400a9c0u)
#define GUI_PTR        (*(uint8_t *const volatile *)0x24002e6cu)
#define GUI_ROOT       0x280
#define GUI_LIST       0x2a040                    /* the settings list view */
#define ROOT_PAGE      0x34
#define SCREEN         0x8ca4                     /* the app's current screen */
#define SCR_SEQS       0x2c
#define SCR_LIST       0x1e

#define PAGE_SEL       0x1a90                     /* u16: the selected sequence, row << 4 | col */
#define PAGE_KNOB      0x1ae0
#define KNOB_VALUE     0x0c
#define PAGE_UNDO      0x3d5c                     /* Undo / Clr / Off */
#define PAGE_BANKS     0x4010                     /* A - D */
#define COL_X          257
#define COL_W          62
#define CELL_H         54
#define CELL_STEP      55
#define MENU_SIDE      2                          /* the knob's third position */

#define LIST_CELL      0x38
#define SEQ_CELLS      0x1c00u                    /* a sequence's layer 0 store: app + 0x1c00 + row x 0x370 + col x 0xb0 */
#define P_HOLD         0x165                      /* seqmod.c */
#define P_ROLE         0x163
#define ROLES          13
#define P_MSEQ         0x181                      /* seqmod.c: the master (sequence, pattern) and the circle, Seq 1's */
#define P_MPAT         0x182
#define P_CIRCLE       0x183
#define HOLD_X2        1
#define HOLD_HALF      2
#define HOLD_RAND      4
#define MSG_TAG        0x080cfba4u
#define MSG_EDIT       0x56
#define SEEN_MS        150

enum { B_ALL, B_DBL, B_HALF, B_RAND, BUTTONS };
#define ID_FIRST       0x7f0                      /* 0x7f0 .. 0x7f3: free in stock and ours */

/* The list's tabs (the pads' template: Main Pos LFO LFO+ Conf; a sequence's: Seq A B C D). FUN_080a7330 (view, tab)
   asks FUN_080996b0 for them (info at view + 0x72c: count at + 0x44, labels 8 bytes each from + 0x4d), lays out the
   buttons (ids 0x12f + i, from view + 0xb968, 0xa0 apart, in the box at + 0xb5f0) and keeps the tab at view + 0x98c;
   the rows are built for that tab (FUN_080a729c -> FUN_08098d40's 4th argument). A tab tapped is msg 1, id 0x12f + i
   (tabs 1 .. 4 also set the sequence's pattern, P_LAYER: not the matrix's); shown (0xd4), stock picks pattern + 1. */
#define LIST_INFO      0x72c
#define INFO_COUNT     0x44
#define INFO_LABELS    0x4d
#define LABEL_BYTES    8
#define INFO_TABS      6
#define LIST_TAB       0x98c
#define TAB_ID         0x12f
enum { TAB_MAIN, TAB_FOLLOW, TABS };
#define MSG_PRESS      1
#define MSG_RELEASE    2
#define MSG_ROW_LIST   0x3c                       /* a list row turned: value at + 0xc, its param at + 0x10 */
#define MSG_ROW_NUM    0x3d                       /* a number row turned: value at + 0xc, its param at + 0x10 */
#define MSG_SET        0x6e                       /* up to the app: {cell at + 8, param at + 0xc, value at + 0x10} */
#define NOTE_SHOWN     0xd4
#define NOTE_REFRESH   0x66                       /* a cell's setting changed: the cell (u16) at + 8 */
#define CELL_TYPE      0x1f00u                    /* a cell's type bits: 0x100 = a sequence's */
#define CELL_SEQ       0x100u

/* The matrix's pattern (SEQ 0k): each sequence's four pattern stores sit side by side (seqmod.c's LAYER_SIZE). */
#define PATTERNS       4
#define LAYER_SIZE     0x2c
/* the header row (y 182 .. 220, under the title bar): one pattern button in the upper-left corner, as the piano
   roll's, and its pop-up: stock's menu right under it, A .. D in one column, items 40 x 40, 44 apart, over the rows */
#define PAT_ID         0x7f4                      /* the button; 0x7f5 .. 0x7f8 its items, 0x7f9 the menu: free in stock and ours */
#define PICK_ID        (PAT_ID + 1)
#define BOX_ID         (PICK_ID + PATTERNS)
#define W_ID           0x14                       /* a widget's id */
#define HDR_X          0
#define HDR_Y          182
#define HDR_W          48
#define HDR_H          38
#define BOX_ITEM_W     40
#define BOX_ROW_H      44

/* The title bar (root + 0x3c, ctor FUN_080ab614): the beat at + 0x34 {10, 222, 100, 20}, the title at + 0x13c {140,
   222, 140, 20}, both left-aligned (the label's draw, FUN_080c3d2c: + 0x51 = 1 left, 2 centred, 3 right; rect at
   + 4). Stock's titles are short and look centred; "Mode Matrix" ran to the right. While the matrix is on screen its
   title is centred over x 85 .. 235 (centre 160) and the beat label ends at 85; both are put back after. */
#define ROOT_BAR       0x3c
#define BAR_BEAT       0x34
#define BAR_TITLE      0x13c
#define LBL_X          0x04
#define LBL_W          0x0c
#define LBL_ALIGN      0x51
#define ALIGN_CENTRE   2
#define TITLE_X        85
#define TITLE_W        150
#define BEAT_W         75

/* the list's header buttons (the tab bar stays: the matrix's own tabs) */
#define HIDES          4
static const uint16_t hide_offs[HIDES] = {0x7ac, 0x84c, 0x8ec, 0x990};

struct seqpage {
    uint32_t magic;
    uint8_t *page;
    uint32_t seen;
    uint8_t side;                                 /* ours is showing */
    uint8_t held[BUTTONS];
    uint8_t sent[16];                             /* what each sequence was last sent (HOLD_* bits) */
    volatile uint8_t want;                        /* app task: the next list opened is the matrix */
    uint8_t matrix;                               /* the list is the matrix */
    uint8_t hid;                                  /* we hid the list's widgets: their states before */
    strip_btn btn[BUTTONS];
    strip_btn pat_btn;                            /* the matrix's pattern button and its pop-up (children of the list) */
    strip_menu pat_box;
    uint8_t was[HIDES];
    uint8_t tab;                                  /* the matrix's tab: Main / Follow */
    volatile uint8_t pat;                         /* the matrix's pattern, A .. D (the app task reads it) */
    uint8_t built;                                /* pat_btn and pat_box are in the list's children */
    uint8_t centred;                              /* the title bar's labels are ours: theirs below */
    uint8_t title_align;
    int32_t title_x, title_w, beat_w;
};
_Static_assert(sizeof(struct seqpage) <= 0x2000, "master.c gives seqpage.c 0x2000 bytes");
_Static_assert(__builtin_offsetof(struct seqpage, btn) == 36, "4-aligned (stock's strd), where test_seqpage.py reads them");
_Static_assert(__builtin_offsetof(struct seqpage, pat_btn) == 756 && __builtin_offsetof(struct seqpage, pat_box) == 936
               && __builtin_offsetof(struct seqpage, pat) == 5821,
               "where test_seqpage.py and test_seqmod.py read them");

static struct seqpage *block(void)
{
    uint8_t *mem = master_block();
    return mem ? (struct seqpage *)(mem + SEQPAGE_OFFSET) : 0;
}

/* the block, made ready once a boot (its magic word is zeroed by master_alloc) */
static struct seqpage *ready(void)
{
    struct seqpage *p = block();
    if (p && p->magic != MAGIC) {
        p->page = 0;
        p->want = p->matrix = p->hid = p->tab = p->pat = p->built = p->centred = 0;
        p->magic = MAGIC;
    }
    return p;
}

/* ---- the side menu ---- */

static int selected(const uint8_t *page)
{
    unsigned v = *(const uint16_t *)(page + PAGE_SEL), r = (v >> 4) & 0xfu, c = v & 0xfu;
    return r < 4 && c < 4 ? (int)(r * 4 + c) : -1;
}

/* Every sequence's hold as the buttons say now; only changes are sent. */
static void send_holds(struct seqpage *p)
{
    unsigned bits = (p->held[B_DBL] ? HOLD_X2 : 0u) | (p->held[B_HALF] ? HOLD_HALF : 0u)
                    | (p->held[B_RAND] ? HOLD_RAND : 0u);
    int sel = selected(p->page);
    for (int i = 0; i < 16; i++) {
        unsigned want = p->held[B_ALL] || i == sel ? bits : 0u;
        if (want != p->sent[i]) {
            p->sent[i] = (uint8_t)want;
            fw_send(ENGINE, 1u << 16 | (unsigned)(i / 4) << 8 | (unsigned)(i % 4), P_HOLD, (int)want, 0, 0);
        }
    }
}

static void let_go(struct seqpage *p)
{
    for (int b = 0; b < BUTTONS; b++) {
        p->held[b] = 0;
        strip_pressed(p->btn[b], 0);
    }
    send_holds(p);
}

static void build(struct seqpage *p, uint8_t *page)
{
    static const char *const names[BUTTONS] = {"All", "x2", "Half", "Rand"};   /* "Double" / "Random" overran the cell */
    strip_buttons(page, p->btn, BUTTONS, ID_FIRST, names);
    for (int b = 0; b < BUTTONS; b++) {
        struct rect r = {COL_X, 1 + (BUTTONS - 1 - b) * CELL_STEP, COL_W, CELL_H};   /* All on top */
        strip_rect(p->btn[b], r);
        fw_style(p->btn[b], 5);
        strip_hide(p->btn[b], 1);
        p->held[b] = 0;
    }
    for (int i = 0; i < 16; i++)
        p->sent[i] = 0;
    p->side = 0;
    fw_knob_range(page + PAGE_KNOB, 3);           /* Undo / Clr / Off, A - D, ours */
    p->page = page;
}

/* Ours shows on the knob's third position, both stock panels hidden; on the others stock's handler has set them. */
static void sync(struct seqpage *p, uint8_t *page)
{
    int side = *(const int32_t *)(page + PAGE_KNOB + KNOB_VALUE) == MENU_SIDE;
    if (side) {
        if (!page[PAGE_UNDO + W_HIDDEN])
            fw_panel_hide(page + PAGE_UNDO, 1);
        if (!page[PAGE_BANKS + W_HIDDEN])
            fw_panel_hide(page + PAGE_BANKS, 1);
    }
    if (side != p->side) {
        p->side = (uint8_t)side;
        strip_hide_all(p->btn, BUTTONS, !side);
        if (!side)
            let_go(p);
    }
}

/* The page's tick (vtable 0x080f0e90 slot 0): only while SEQS is on screen. */
void sp_tick(uint8_t *page, void *arg)
{
    fw_page_tick(page, arg);
    struct seqpage *p = ready();
    if (!p)
        return;
    uint32_t now = strip_now();
    if (p->page != page)
        build(p, page);
    else if (now - p->seen > SEEN_MS)
        let_go(p);                                /* back on the page: nothing held from before */
    p->seen = now;
    sync(p, page);
    if (p->side)
        send_holds(p);                            /* the selection may have moved under a hold */
}

/* The page's notifications (slot 13): the knob is turned here. */
int sp_note(uint8_t *page, const uint16_t *msg)
{
    int r = fw_page_note(page, msg);
    struct seqpage *p = ready();
    if (p && p->page == page)
        sync(p, page);
    return r;
}

/* The page's message handler (slot 12): our buttons' press (1) and release (2). */
int sp_msg(uint8_t *page, const uint16_t *msg)
{
    struct seqpage *p = ready();
    unsigned id = msg[6];
    if (p && p->page == page && (msg[0] == 1 || msg[0] == 2) && id >= ID_FIRST && id < ID_FIRST + BUTTONS) {
        int b = (int)(id - ID_FIRST), down = msg[0] == 1;
        p->held[b] = (uint8_t)down;
        strip_pressed(p->btn[b], down);
        send_holds(p);
        return 0;
    }
    return fw_page_msg(page, msg);
}

/* ---- the Mode Matrix ---- */

/* SEQS pressed (app task; bl set_screen(app, 0x2c) @0x080a3292). */
void sp_seqs(uint8_t *app, int id, int a, int b)
{
    struct seqpage *p = ready();
    if (p && app[SCREEN] == SCR_SEQS) {
        p->want = 1;
        fw_set_screen(app, SCR_LIST, 0, 0);       /* stock's list (as INFO opens it); BACK comes back to SEQS */
        return;
    }
    if (p && app[SCREEN] == SCR_LIST && p->matrix)
        id = SCR_SEQS;
    fw_set_screen(app, id, a, b);
}

static uint8_t *list_view(void)
{
    uint8_t *gui = GUI_PTR;
    return gui ? gui + GUI_LIST : 0;
}

static void hide_widgets(struct seqpage *p, uint8_t *view)
{
    if (!p->hid) {
        for (int i = 0; i < HIDES; i++)
            p->was[i] = view[hide_offs[i] + W_HIDDEN];
        p->hid = 1;
    }
    for (int i = 0; i < HIDES; i++)
        if (!view[hide_offs[i] + W_HIDDEN])
            strip_hide(view + hide_offs[i], 1);
}

static void restore_widgets(struct seqpage *p, uint8_t *view)
{
    if (!p->hid)
        return;
    p->hid = 0;
    for (int i = 0; i < HIDES; i++)
        strip_hide(view + hide_offs[i], p->was[i]);
}

static const char *const pat_names[PATTERNS] = {"A", "B", "C", "D"};

/* the pop-up open or shut: the shown pattern lit in it, the corner button lit while it is open (the piano roll's) */
static void show_box(struct seqpage *p, int open)
{
    if (open)
        strip_box_current(p->pat_box, PATTERNS, p->pat);
    strip_box_show(p->pat_box, p->pat_btn, open);
}

static void pat_label(struct seqpage *p)
{
    strip_label(p->pat_btn, pat_names[p->pat]);
    strip_rect(p->pat_btn, (struct rect){HDR_X, HDR_Y, HDR_W, HDR_H});    /* lays the new label out */
}

/* once a boot: ours appended to the list's children, the pop-up in front of the rows, both hidden */
static void build_header(struct seqpage *p, uint8_t *view)
{
    strip_buttons(view, &p->pat_btn, 1, PAT_ID, pat_names);
    strip_rect(p->pat_btn, (struct rect){HDR_X, HDR_Y, HDR_W, HDR_H});
    strip_front(view, p->pat_btn);                /* appended it is drawn first, and the header's background (stock's,
                                                     colour 0, see-through) wiped it, label and all (the screen
                                                     preview, 0k): drawn last, under its pop-up only */
    int h = PATTERNS * BOX_ROW_H + 4;
    strip_box_at(view, p->pat_box, pat_names, PATTERNS, PICK_ID, (struct rect){HDR_X, HDR_Y - h, BOX_ITEM_W + 8, h},
                 BOX_ITEM_W);
    *(int32_t *)(p->pat_box + W_ID) = BOX_ID;
    strip_hide(p->pat_btn, 1);
    p->built = 1;
}

/* pattern k picked in the pop-up: the button reads it, the pop-up shut, its rows */
static void pick(struct seqpage *p, uint8_t *view, int k)
{
    p->pat = (uint8_t)k;
    pat_label(p);
    show_box(p, 0);
    fw_list_fill(view);
}

/* The list is given its cell (GUI msg 0xbc, bl @0x0808bb44): the matrix if SEQS asked for it, else stock's. */
void sp_list_cell(uint8_t *view, const void *msg)
{
    struct seqpage *p = ready();
    fw_list_cell(view, msg);
    if (!p)
        return;
    p->matrix = p->want;
    p->want = 0;
    if (p->matrix) {
        p->tab = TAB_MAIN;
        p->pat = 0;
        hide_widgets(p, view);
        if (!p->built)
            build_header(p, view);
        pat_label(p);
        strip_hide(p->pat_btn, 0);
        show_box(p, 0);
    } else {
        restore_widgets(p, view);
        if (p->built) {
            show_box(p, 0);
            strip_hide(p->pat_btn, 1);
        }
    }
}

/* App task (seqmod_ui_set): the pattern the matrix shows, whose store its edits go to. */
unsigned sp_pattern(void)
{
    const struct seqpage *p = block();
    return p && p->magic == MAGIC && p->pat < PATTERNS ? p->pat : 0u;
}

/* The list's tabs (bl @0x080a7344 in FUN_080a7330): the matrix's two in place of the sequence's Seq A B C D. */
int sp_tabs(void *model, const void *cell, uint8_t *info, int tab)
{
    int r = fw_tabs(model, cell, info, tab);
    struct seqpage *p = ready();
    if (r && p && p->matrix) {
        static const char names[TABS][LABEL_BYTES] = {"Main", "Follow"};
        for (int t = 0; t < INFO_TABS; t++)
            for (int k = 0; k < LABEL_BYTES; k++)
                info[INFO_LABELS + t * LABEL_BYTES + k] = t < TABS ? (uint8_t)names[t][k] : 0u;
        *(uint32_t *)(info + INFO_COUNT) = TABS;
    }
    return r;
}

static void set_tab(struct seqpage *p, uint8_t *view, int tab)
{
    if (strip_box_open(p->pat_box))
        show_box(p, 0);
    p->tab = (uint8_t)tab;
    fw_list_tabs(view, tab);                      /* the bar (our labels through sp_tabs), view + 0x98c */
    fw_list_fill(view);                           /* the rows for it (sp_rows) */
}

/* The list's notifications (vtable word 0x080f00b8). The matrix is shown (0xd4) on its own tab, not the sequence's
   pattern + 1. A change to any sequence's settings redraws its rows (stock's 0x66 only for the list's own cell, Seq
   1's: the roles of Seq 2 .. 16 changed but never showed, so each knob turn started from the old value again). The
   knobs are stock's, as on the pads' Pos / Conf lists (the Insert row): top two scroll, bottom two change the row's
   value (FUN_080a789c: 0, 2 -> FUN_080b9ba4; 1, 3 -> FUN_080b9a3c). */
int sp_list_note(uint8_t *view, const uint16_t *msg)
{
    struct seqpage *p = ready();
    if (p && p->matrix) {
        if (msg[0] == NOTE_SHOWN) {
            fw_list_tabs(view, p->tab);
            return 0;
        }
        if (msg[0] == NOTE_REFRESH && (msg[4] & CELL_TYPE) == CELL_SEQ) {
            fw_list_fill(view);
            return 0;
        }
    }
    return fw_list_note(view, msg);
}

/* sequence i's store of pattern pat (A = 0: its layer 0 store) */
static const uint8_t *seq_store(int i, unsigned pat)
{
    return APP + SEQ_CELLS + (unsigned)(i / 4) * 0x370u + (unsigned)(i % 4) * 0xb0u + pat * LAYER_SIZE;
}

static int clampv(int v, int lo, int hi, int dflt)
{
    return v >= lo && v <= hi ? v : dflt;
}

/* The list's rows (bl @0x080a7314), by tab, of the matrix's pattern: Main = Master Seq / Master Pat / Circle (Seq 1's:
   the project's); Follow = the 16, each its sequence's role. */
int sp_rows(void *model, const void *cell, void *buf, int tab)
{
    struct seqpage *p = ready();
    if (!p || !p->matrix)
        return fw_rows(model, cell, buf, tab);
    unsigned k = p->pat < PATTERNS ? p->pat : 0u;
    if (tab != TAB_FOLLOW) {
        fw_row_add(buf, P_MSEQ, clampv(fw_setting(seq_store(0, k), P_MSEQ), 1, 16, 1));
        fw_row_add(buf, P_MPAT, clampv(fw_setting(seq_store(0, k), P_MPAT), 0, 3, 0));
        fw_row_add(buf, P_CIRCLE, clampv(fw_setting(seq_store(0, k), P_CIRCLE), 0, 2, 0));
    } else
        for (int i = 0; i < 16; i++)
            fw_row_add(buf, seqmod_role_rows[i], clampv(fw_setting(seq_store(i, k), P_ROLE), 0, ROLES - 1, 0));
    return 1;
}

static void post_edit(uint8_t *view, unsigned type, int seq, unsigned param, int32_t value)
{
    uint16_t m[12] __attribute__((aligned(4))) = {(uint16_t)type};   /* its words are stored as words (strd-able) */
    *(uint32_t *)(m + 2) = MSG_TAG;
    m[4] = (uint16_t)(0x100u | (unsigned)(seq / 4) << 4 | (unsigned)(seq % 4));
    *(uint32_t *)(m + 6) = param;
    *(int32_t *)(m + 8) = value;
    fw_post(view, m);
}

/* the role row's sequence (0 .. 15), or -1 */
static int role_row(unsigned param)
{
    for (int i = 0; i < 16; i++)
        if (param == seqmod_role_rows[i])
            return i;
    return -1;
}

/* The list's message handler (vtable word 0x080f00b4): the pattern button opens / shuts its pop-up, a pick there
   shows that pattern; a tab tapped is the matrix's tab (stock's would set the sequence's pattern); a role row turned
   (0x3c) or edited (0x56) is its own sequence's P_ROLE, the master's and the circle's stay Seq 1's (stock's 0x6e);
   all of them land in the matrix's pattern (seqmod_ui_set). */
int sp_list_msg(uint8_t *view, const uint16_t *msg)
{
    struct seqpage *p = ready();
    if (p && p->matrix && p->built) {
        unsigned id = msg[6];
        if ((msg[0] == MSG_PRESS || msg[0] == MSG_RELEASE) && id == PAT_ID) {
            if (msg[0] == MSG_PRESS)
                show_box(p, !strip_box_open(p->pat_box));
            return 0;
        }
        if (msg[0] == MSG_RELEASE && id >= PICK_ID && id < PICK_ID + PATTERNS) {
            pick(p, view, (int)(id - PICK_ID));   /* an item let go: stock's menu passes it up (its + 0x1304, set by
                                                     its add-item, so it posts no 0x3c and stays open), as the piano
                                                     roll's boxes */
            return 0;
        }
        if (msg[0] == MSG_ROW_LIST || msg[0] == MSG_ROW_NUM) {
            int i = role_row(*(const uint32_t *)(msg + 8));
            if (i >= 0) {
                post_edit(view, MSG_SET, i, P_ROLE, *(const int32_t *)(msg + 6));
                return 0;
            }
        }
    }
    if (p && p->matrix && msg[0] == MSG_PRESS && msg[6] >= TAB_ID && msg[6] < TAB_ID + TABS) {
        set_tab(p, view, msg[6] - TAB_ID);
        return 0;
    }
    if (p && p->matrix && msg[0] == MSG_EDIT) {
        unsigned param = *(const uint32_t *)(msg + 6);
        int32_t value = *(const int32_t *)(msg + 8);
        if (param == P_MSEQ || param == P_MPAT || param == P_CIRCLE) {
            post_edit(view, MSG_EDIT, 0, param, value);
            return 0;
        }
        int i = role_row(param);
        if (i >= 0) {
            post_edit(view, MSG_EDIT, i, P_ROLE, value);
            return 0;
        }
    }
    return fw_list_msg(view, msg);
}

/* The title bar's labels: the matrix's centred (on), stock's back (off). Both drawn again. */
static void centre_title(struct seqpage *p, int on)
{
    uint8_t *bar = GUI_PTR + GUI_ROOT + ROOT_BAR, *t = bar + BAR_TITLE, *b = bar + BAR_BEAT;
    if (on) {
        p->title_x = *(int32_t *)(t + LBL_X);
        p->title_w = *(int32_t *)(t + LBL_W);
        p->title_align = t[LBL_ALIGN];
        p->beat_w = *(int32_t *)(b + LBL_W);
        *(int32_t *)(t + LBL_X) = TITLE_X;
        *(int32_t *)(t + LBL_W) = TITLE_W;
        t[LBL_ALIGN] = ALIGN_CENTRE;
        *(int32_t *)(b + LBL_W) = BEAT_W;
    } else {
        *(int32_t *)(t + LBL_X) = p->title_x;
        *(int32_t *)(t + LBL_W) = p->title_w;
        t[LBL_ALIGN] = p->title_align;
        *(int32_t *)(b + LBL_W) = p->beat_w;
    }
    p->centred = (uint8_t)on;
    strip_hide(t, 0);                             /* shown as they are, drawn again */
    strip_hide(b, 0);
}

/* The title bar's text, every frame (bl @0x080ab7b2): "Mode Matrix", centred, while the matrix is the page on screen;
   stock's title back as it was on any other. */
int sp_title(void *model, uint8_t *info)
{
    int r = fw_title(model, info);
    struct seqpage *p = ready();
    uint8_t *view = list_view();
    int on = p && p->matrix && view && *(uint8_t **)(GUI_PTR + GUI_ROOT + ROOT_PAGE) == view;
    if (on) {
        static const char t[] = "Mode Matrix";
        for (unsigned n = 0; n < sizeof t; n++)
            info[8 + n] = (uint8_t)t[n];
        hide_widgets(p, view);                    /* whatever stock's layout showed again */
    }
    if (p && on != p->centred)
        centre_title(p, on);
    return r;
}
