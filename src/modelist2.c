/*
 * The sequence mode list (PADS / KEYS / MIDI / DRUM / EUCLID PADS), laid out again, in a frame. Bank 2.
 * Stock's header mode button opens stock's menu at view + 0xe2d0 (the click handler): it fills it with
 * FUN_080bd398(menu, names, n), which stands the items in a column 160 wide, 31 high, 35 apart. seqmod.c's
 * mode_list_populate runs stock's fill, then (only for this list: its names table is ours, and bank 2 is live) calls
 * this. Rows 128 x 26, 28 apart, centred across the screen and in the page below the header (the menu's own rect,
 * 320 x 182, which is also what catches a tap outside and shuts it); room for six rows. Letters: stock's 6 x 8 at 1x.
 * The row names are the list's own: the 5th reads EUCLID PADS, the header button EUCL (the names table).
 * The frame: the menu's draw slot is ours for this menu: stock's draw (it clears the menu's rect in the background
 * colour, which fills the gap, 4 px round the rows and 2 px between them, then draws the items), then a 2 px border round
 * all the rows. It is drawn with the menu, so it goes with it: hiding the list redraws the whole view. It is not a
 * widget: a tap on it or on the gap between rows is a tap outside, not a row.
 * The current mode stays marked by stock (FUN_080bd74e sets it after this). A tap on a row, BACK, a knob: stock's.
 */
#include <stdint.h>

#define STRIP_B2
#include "strip.h"

#define MENU_ITEMS  0x34                  /* stock's menu: the item buttons, 0xa0 apart (strip.c) */
#define MENU_ITEM_B 0xa0
#define MENU_COUNT  0x12f4                /* its item count */
#define PAGE_W   320
#define PAGE_H   182
#define ROW_W    128
#define ROW_H    26
#define ROW_STEP 28                       /* 2 px between rows: filled by the frame */
#define MAX_ROWS 6
#define GAP      4                        /* the frame's fill outside the rows */
#define BORDER   2
#define C_TEXT   3                        /* the theme's text colour: the border */

typedef void (*fill_fn)(const int32_t *rect, int colour, void *canvas);
typedef void (*draw_fn)(uint8_t *w, const uint8_t *dc);
#define fw_fill       ((fill_fn)(0x0808ea22u | 1u))
#define stock_menu_draw ((draw_fn)0x080bd7b5u)

struct font_desc { const uint8_t *data; uint16_t w, h; };
typedef void (*glyph_fn)(uint16_t x, uint16_t y, const struct font_desc *font, uint8_t ch, uint8_t color, void *canvas);
#define fw_glyph ((glyph_fn)(0x0808f158u | 1u))
static const struct font_desc font_6x8 = {(const uint8_t *)0x080ecdc4u, 6, 8};      /* stock's own font table */

static const char *const row_names[5] = {"PADS", "KEYS", "MIDI", "DRUM", "EUCLID PADS"};

static void row_draw(uint8_t *label, const uint8_t *ctx)
{
    if (ctx[1]) {                                     /* the same two-pass rule as a stock label */
        if (!label[0x52] && !ctx[0])
            return;
    } else if (!ctx[0] || label[0x52]) {
        return;
    }
    const char *txt = (const char *)(label + 0x31);
    int n = 0;
    while (txt[n] && n < 31)
        n++;
    if (!n)
        return;
    const int32_t *br = (const int32_t *)(label - 0x34 + 4);
    int tx = br[0] + (br[2] - n * 6) / 2, ty = br[1] + (br[3] - 8) / 2;
    void *canvas = *(void *const *)(ctx + 4);
    for (int i = 0; i < n; i++)
        fw_glyph((uint16_t)(tx + i * 6), (uint16_t)ty, &font_6x8, (uint8_t)txt[i], label[0x53], canvas);
}

static const void *const row_vt[16] = {                /* stock's Label vtable (0x080f17a4) with the draw slot ours */
    (const void *)0x080c3b75u, (const void *)row_draw, (const void *)0x080c3fc7u, (const void *)0x080aebabu,
    (const void *)0x080a370du, (const void *)0x080a3315u, (const void *)0x080a370fu, (const void *)0x080c3b95u,
    (const void *)0x080a3715u, (const void *)0x080a3317u, (const void *)0x080aeb5fu, (const void *)0x080a331bu,
    (const void *)0x080aec05u, (const void *)0x080a3321u, (const void *)0u, (const void *)0u,
};

/* stock's draw first (it clears the menu's whole rect, 320 x 182, in the background colour, which is the gap round
   and between the rows, then draws the items), then the border: four strips, none on a row */
static void frame_draw(uint8_t *menu, const uint8_t *dc)
{
    stock_menu_draw(menu, dc);
    int n = *(const int32_t *)(menu + MENU_COUNT);
    if (dc[0] && n > 0 && n <= MAX_ROWS) {
        const int32_t *first = (const int32_t *)(menu + MENU_ITEMS + 4), *last = (const int32_t *)(menu + MENU_ITEMS + (n - 1) * MENU_ITEM_B + 4);
        void *cv = *(void *const *)(dc + 4);
        int x = first[0] - GAP, y = last[1] - GAP, w = first[2] + 2 * GAP, h = first[1] + first[3] - last[1] + 2 * GAP;
        int32_t strip[4][4] = {{x - BORDER, y + h, w + 2 * BORDER, BORDER}, {x - BORDER, y - BORDER, w + 2 * BORDER, BORDER},
                               {x - BORDER, y, BORDER, h}, {x + w, y, BORDER, h}};
        for (int i = 0; i < 4; i++)
            fw_fill(strip[i], C_TEXT, cv);
    }
}

static const void *const frame_vt[16] = {              /* stock's menu vtable (0x080f1458) with the draw slot ours */
    (const void *)0x080bd783u, (const void *)frame_draw, (const void *)0x080aeb1du, (const void *)0x080aebabu,
    (const void *)0x080a370du, (const void *)0x080a3315u, (const void *)0x080a370fu, (const void *)0x080bd249u,
    (const void *)0x080a3715u, (const void *)0x080a3317u, (const void *)0x080aeb5fu, (const void *)0x080bd24du,
    (const void *)0x080bd25du, (const void *)0x080a3321u, (const void *)0u, (const void *)0u,
};

void mode_list_fit(uint8_t *menu, int n)
{
    if (n < 1 || n > MAX_ROWS)
        return;
    int total = n * ROW_STEP - (ROW_STEP - ROW_H), top = PAGE_H / 2 + total / 2;      /* y up: the page's middle */
    for (int k = 0; k < n; k++) {
        uint8_t *item = menu + MENU_ITEMS + (uint32_t)k * MENU_ITEM_B;
        strip_rect(item, (struct rect){(PAGE_W - ROW_W) / 2, top - ROW_H - k * ROW_STEP, ROW_W, ROW_H});
        if (k < 5)
            strip_label(item, row_names[k]);
        *(const void *const **)(item + 0x34) = row_vt;
    }
    *(const void *const **)menu = frame_vt;
}
