/*
 * The bottom-strip kit (SEQ 0f): what every page's strip of four buttons is built from. The piano roll's
 * (pianostrip.c) is the first; KEYS, MIX, FX, the Pads page and Song build theirs from the same pieces.
 *
 *   buttons   stock's button (FUN_080a3d34): a press posts type 1, a release type 2, its id at msg + 0xc, to the
 *             parent's message handler, so the page's own handler sees them.
 *   boxes     stock's menu (FUN_080bd2e4) as a small centred pop-up: one column of items, hidden until opened.
 *   gestures  every strip follows the same rules (plan, 2026-11-30): tap = the main action or the next value;
 *             double tap = the alternate (Copy -> Cut, Clear -> Undo); long press = the deeper one (Double ->
 *             Import, knob -> reset); hold = live while held, snaps back on release.
 *   hiding    stock's hidden flag (+ 0x30, FUN_080ae586): a hidden widget is not drawn and takes no touch.
 *
 * Geometry is stock's: y goes up, a page is 320 x 220 under the 20 px title bar (220 .. 240).
 * GUI task only.
 */
#ifndef STRIP_KIT_H
#define STRIP_KIT_H
#include <stdint.h>

/* Bank 2's copy (strip2.c, SEQ 0l): the same kit under strip2_ names, for bank-2 pages (keystrip2.c), which may call
   nothing in the cave. Define STRIP_B2 before this header in a bank-2 file. */
#ifdef STRIP_B2
#define strip_now          strip2_now
#define strip_buttons      strip2_buttons
#define strip_place        strip2_place
#define strip_label        strip2_label
#define strip_rect         strip2_rect
#define strip_pressed      strip2_pressed
#define strip_hide         strip2_hide
#define strip_hide_all     strip2_hide_all
#define strip_hide_tree    strip2_hide_tree
#define strip_front        strip2_front
#define strip_box          strip2_box
#define strip_box_at       strip2_box_at
#define strip_box_current  strip2_box_current
#define strip_box_open     strip2_box_open
#define strip_box_show     strip2_box_show
#define strip_box_8x12     strip2_box_8x12
#define strip_popup_8x12   strip2_popup_8x12
#define strip_down         strip2_down
#define strip_long         strip2_long
#define strip_double       strip2_double
#endif

struct rect { int32_t x, y, w, h; };

#define STRIP_BTN_BYTES 0xb4                /* stock's button is 0xa0; room kept as pianostrip.c always had */
#define STRIP_BOX_BYTES 0x1310              /* stock's menu */
#define STRIP_H         32
#define STRIP_BTN_W     80                  /* four across the page */
#define STRIP_ROW_H     36                  /* a box's row: items ROW_H - 4 high */
#define STRIP_BOX_W     (STRIP_BTN_W + 8)
#define STRIP_TAP2_MS   400                 /* the second tap of a double tap comes within this */
#define STRIP_LONG_MS   500                 /* a press held this long is a long press */

#define W_HIDDEN        0x30                /* stock's widget flags */
#define W_DIRTY         0x31
#define BTN_PRESSED     0x96

/* 4-aligned: stock writes a button's rect with strd, which faults on an unaligned address (SEQ 0g boot loop: seqpage.c's
   buttons sat 41 bytes into its struct). The emulator does not trap that, so the alignment is in the type. */
typedef uint8_t strip_btn[STRIP_BTN_BYTES] __attribute__((aligned(4)));
typedef uint8_t strip_menu[STRIP_BOX_BYTES] __attribute__((aligned(4)));     /* a box (stock's menu): the same rule */
_Static_assert(STRIP_BTN_BYTES % 4 == 0 && STRIP_BOX_BYTES % 4 == 0, "strip buttons and boxes keep 4-byte alignment in arrays");

/* the time a button went down and its last tap, for the gestures */
struct tap { uint32_t down, last; };

uint32_t strip_now(void);                                   /* 1 ms ticks */

/* n buttons, ids first_id .. first_id + n - 1, appended to the view's children (under menus and panels) */
void strip_buttons(uint8_t *view, strip_btn *btn, int n, int first_id, const char *const *names);
/* side by side from x, at y, STRIP_BTN_W x STRIP_H each */
void strip_place(strip_btn *btn, int n, int32_t x, int32_t y);
void strip_label(uint8_t *btn, const char *s);
/* one button's rect, set as stock sets it: its set-rect also lays out the label (written straight in, the label is
   never placed and the button draws blank: SEQ 0h's side menu) */
void strip_rect(uint8_t *btn, struct rect r);
void strip_pressed(uint8_t *btn, int on);
void strip_hide(uint8_t *w, int hidden);                    /* any widget */
void strip_hide_all(strip_btn *btn, int n, int hidden);
/* a widget and everything in its child list (a row of stock's header buttons) */
void strip_hide_tree(uint8_t *w, int hidden);
/* a child of view moved to the front: drawn last (over what stock draws, e.g. a header's background), touched first */
void strip_front(uint8_t *view, uint8_t *w);

/* a box of n items (ids first_id ..), centred over area, at the front of the view, hidden */
void strip_box(uint8_t *view, uint8_t *box, const char *const *items, int n, int first_id, struct rect area);
/* ... at rect r, its items col_w wide (r.w = col_w + 8), one column of n, (r.h - 4) / n apart */
void strip_box_at(uint8_t *view, uint8_t *box, const char *const *items, int n, int first_id, struct rect r, int col_w);
/* item k of a box's n lit (the current one, as the piano roll's A - D shows its pattern); -1: none */
void strip_box_current(uint8_t *box, int n, int k);
int strip_box_open(const uint8_t *box);
/* open or close a box and show its button down / up with it */
void strip_box_show(uint8_t *box, uint8_t *btn, int open);

/* gestures, on a button's press (type 1) and release (type 2) */
void strip_down(struct tap *t, uint32_t now);
int strip_long(const struct tap *t, uint32_t now);         /* on the release: it was held STRIP_LONG_MS or more */
/* on the release: 1 = this is the second tap of a double tap. A third tap starts again (it is not a second
   double tap), so tap, tap, tap = double, then single. */
int strip_double(struct tap *t, uint32_t now);

#ifdef STRIP_B2
/* Bank 2 only: apply crisp 8x12 centered bitmap font to a menu's n item labels (0 B Bank 1, 0 B SDRAM). */
void strip_box_8x12(uint8_t *box, int n);
/* Bank 2 only: centered (col_w + 8) x (n * row_h + 4) popup inside area using crisp 8x12 labels. */
void strip_popup_8x12(uint8_t *view, uint8_t *box, const char *const *items, int n, int first_id,
                      int col_w, int row_h, struct rect area);
#endif

#endif
