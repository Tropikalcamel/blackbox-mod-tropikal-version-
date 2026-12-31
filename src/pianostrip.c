/*
 * Piano roll strip (SEQ 0c.8, built on the strip kit strip.h since 0f): a row of four buttons along the bottom of
 * the sequence page, doing the EDIT menu's jobs hands-on, like the slicer's Split / Join / Scan / Grid row.
 *   Fold   - opens a small box: Off / Notes / Scale (pianofold2.c's pf_set_b2). The label shows the fold in use.
 *   Copy   - tap: Copy Seq, and the button turns into Paste. A second tap within 400 ms: Cut Seq instead (copied, then
 *            cleared). Paste: Paste Seq, and the button is Copy again.
 *   Clear  - opens a small box: Sel (stock's Clear Sel) / Seq (Clear Seq). A double tap (0f): one Undo, stock's own
 *            (the main page's UNDO: the same message for this sequence), and the box that the first tap opened
 *            closes again.
 *   Double - tap: Double. Held 500 ms or more: Import.
 * A box opens centred over the roll, which stays in view around it. It closes by its button again, by a tap anywhere
 * on the roll (that tap does nothing else), or by BACK (which then stays on the page).
 *
 * Every action is the EDIT menu's own: the view's handler (FUN_080c0a40) gets the click it would get from the menu
 * item (ids 0x29 Copy, 0x28 Cut, 0x2a Paste, 0x25 Clear Seq, 0x199 Clear Sel, 0x186 Double, 0x12 Import), so the
 * app does the work as before. EDIT itself stays until GEN takes its place. Undo is the message the main page's
 * UNDO button (id 0x11e, FUN_080b4dec) posts up on its release: type 0x11e, the sequence (its byte | 0x100) at + 8.
 *
 * Stock pieces (strip.h has the kit's): the view's child list (FUN_080aec44 appends: under what is already there;
 * FUN_080aec90 to the front: menus over everything); its message post (FUN_080aed14: to the parent's handler, up
 * while handlers pass it on). Geometry (y up, the page 320 x 220 under the title bar at 220 .. 240): the roll 320 x
 * 182 at 0, 0, the header row (FUN_080c4e70 at + 0xb4a4: 0x119, 0xe7, 0xe6, EDIT, 0xcc Event, 0x11c) 182 .. 220.
 * The roll's rect comes through FUN_080bb388 from the view constructor and both halves of FUN_080c0480 (Event's
 * bottom-16 px shrink, which also sets the Event bar's hidden flag), all hooked: the strip takes the bottom 32 px of
 * whatever the roll was given, so it sits above that 16 px band when it is on.
 * BACK: the app's key handler FUN_080a2e60 (msg type 0x0c, then a switch on the screen) is wrapped; while the page is
 * on screen with a box (or EDIT's menu) open, BACK only asks the GUI task to undo that. keystrip.c's ks_key takes BACK
 * and INFO (key 7) on the Keys screen the same way.
 * Memory: the buttons and menus are in master.c's SDRAM block (STRIP_OFFSET, 0x3000). They are built on the roll's
 * first frame, not in the view constructor: the block is taken by the audio engine's start-up and the GUI may be
 * built first. No block: no strip, the page is stock. GUI task, except ps_key (app task: reads, and sets one byte
 * for the GUI task).
 */
#include "genpage.h"
#include <stdint.h>
#include "strip.h"

#define FN(addr) ((addr) | 1u)

typedef void (*w_ptr_fn)(uint8_t *w, const void *p);
typedef int (*msg_fn)(uint8_t *view, const uint16_t *msg);
typedef int (*touch_fn)(uint8_t *roll, const void *pt, int a, int b);
typedef void (*key_fn)(uint8_t *app, const uint16_t *msg);

#define fw_roll_rect  ((w_ptr_fn)FN(0x080bb388))
#define fw_roll_down  ((touch_fn)FN(0x080ba630))  /* the roll's vtable 0x080f13dc, slots 4 .. 6 */
#define fw_roll_move  ((touch_fn)FN(0x080bb570))
#define fw_roll_up    ((touch_fn)FN(0x080bc580))
#define fw_key        ((key_fn)FN(0x080a2e60))
#define fw_roll_note  ((msg_fn)FN(0x080c130c))  /* the roll view's notifications, vtable 0x080f1658 slot 13 */

uint8_t *master_block(void);                      /* master.c */
int b2_live(void);                                /* cpu.c */
void ps_tick_b2(uint8_t *mem, uint8_t *roll);     /* pianostrip2.c */
int mp_back(unsigned key);                           /* macropage.c */
int ks_key(unsigned key);                         /* keystrip.c: BACK / INFO on the Keys screen */
int song_key(unsigned key);                       /* songstrip.c: BACK / INFO on the Song screen */
int padmod_key(unsigned key);                     /* padmod.c: BACK closes Pad Mod popup */

#include "pianostrip.h"
#include "mutui.h"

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

/* the page is on screen: its strip, built */
static struct strip *on_screen(uint32_t now)
{
    struct strip *p = block();
    return p && p->magic == MAGIC && now - p->seen <= SEEN_MS ? p : 0;
}

/* REP's pop-up (repui2.c): its hidden flag, in the strip's own part */
static int rep_open(const struct strip *p)
{
    return !((const uint8_t *)((const struct mut_ui *)(const void *)((const uint8_t *)p - STRIP_OFFSET + MUT_UI_OFFSET))->rep_pop)[W_HIDDEN];
}

static int any_open(const struct strip *p)
{
    return strip_box_open(p->menu[M_FOLD]) || strip_box_open(p->menu[M_CLEAR]) || rep_open(p);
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

static void place(struct strip *p, int32_t y)
{
    p->y = y;
    strip_place(p->btn, BUTTONS, 0, y);
}

/* The roll's rect, from the view constructor and FUN_080c0480 (bl FUN_080bb388): its bottom 32 px go to the strip. */
void ps_roll_rect(uint8_t *roll, const struct rect *r)
{
    uint8_t *view = roll - VIEW_ROLL;
    struct strip *p = built(view);
    if (!p) {
        fw_roll_rect(roll, r);
        return;
    }
    if (p->y != r->y)
        place(p, r->y);
    struct rect s = {r->x, r->y + STRIP_H, r->w, r->h - STRIP_H};
    fw_roll_rect(roll, &s);
}

/* From pf_tick, every frame the roll is on screen. The body (build once, keep the boxes, labels and pressed looks
   right, the GEN page) is pianostrip2.c's: bank 2 not live, no strip is built and the page is stock's. */
void ps_tick(uint8_t *roll)
{
    uint8_t *mem = master_block();                /* 0: no block, no strip */
    if (mem && b2_live())
        ps_tick_b2(mem, roll);
}

/* The strip's buttons and boxes (ps_msg_b2) are pianostrip2.c's, called from pianofold.c's pf_view_msg. */

/* The roll's touch (its vtable, slots 4 .. 6): with a box open, a touch on the roll closes it and is eaten whole. */
int ps_roll_down(uint8_t *roll, const void *pt, int a, int b)
{
    struct strip *p = built(roll - VIEW_ROLL);
    if (p && any_open(p)) {
        close_menus(p);
        p->close = 1;                             /* REP's pop-up: bank 2 shuts it on the next frame */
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
    if (msg[0] == KEY_BACK && b2_live() && gen_back_b2(master_block()))
        return;                                   /* the GEN page closes */
    struct strip *p = msg[0] == KEY_BACK ? on_screen(strip_now()) : 0;
    if (p && (any_open(p) || !p->view[VIEW_MENU + W_HIDDEN])) {
        p->close = 1;                             /* the GUI task does it on its next frame; the page stays */
        return;
    }
    if ((msg[0] == KEY_BACK || msg[0] == KEY_INFO) && (ks_key(msg[0]) || song_key(msg[0])))
        return;
    if ((msg[0] == KEY_BACK || msg[0] == KEY_INFO) && mp_back(msg[0]))  /* macropage.c: Macros page */
        return;
    fw_key(app, msg);
}

/* The roll view's notifications (vtable 0x080f1658 slot 13, stock FUN_080c130c): the knobs go to the GEN page while
   it is up. */
int ps_note(uint8_t *view, const uint16_t *msg)
{
    return b2_live() && gen_note_b2(master_block(), view, msg) ? 0 : fw_roll_note(view, msg);
}

const char ps_gen_label[] = "GEN";                /* the EDIT button's label (patches/master.py, literal 0x080c0880) */
