/* The strip kit (strip.c) again, for bank 2 (SEQ 0l): the same code under strip2_ names (strip.h), so a bank-2 page
   (keystrip2.c) calls nothing in the cave. build.sh hashes strip.c and strip.h into the bank 2 id with it. */
#define STRIP_B2
#include "strip.c"
#include "font8x12.inc"

struct font_desc {
    const uint8_t *data;
    uint16_t w;
    uint16_t h;
};

typedef void (*glyph_fn)(uint16_t x, uint16_t y, const struct font_desc *font, uint8_t ch, uint8_t color, void *canvas);
#define fw_glyph ((glyph_fn)FN(0x0808f158u))

static const struct font_desc font_8x12 = { font8x12_data, 8, 12 };

static void popup_label_draw(uint8_t *label, const uint8_t *ctx)
{
    if (ctx[1]) {
        if (!label[0x52] && !ctx[0])
            return;
    } else {
        if (!ctx[0] || label[0x52])
            return;
    }
    const char *txt = (const char *)(label + 0x31);
    int len = 0;
    while (txt[len] && len < 31)
        len++;
    if (!len)
        return;
    const int32_t *br = (const int32_t *)(label - 0x34 + 4);
    int tx = br[0] + (br[2] - len * 8) / 2;
    int ty = br[1] + (br[3] - 12) / 2;
    uint8_t col = label[0x53];
    void *canvas = *(void *const *)(ctx + 4);
    for (int i = 0; i < len; i++)
        fw_glyph((uint16_t)(tx + i * 8), (uint16_t)ty, &font_8x12, (uint8_t)txt[i], col, canvas);
}

/* Copy of stock Label vtable (0x080f17a4) in Bank 2 with slot 1 (draw) replaced by popup_label_draw */
static const void *const popup_label_vt[16] = {
    (const void *)0x080c3b75u, (const void *)popup_label_draw, (const void *)0x080c3fc7u, (const void *)0x080aebabu,
    (const void *)0x080a370du, (const void *)0x080a3315u,      (const void *)0x080a370fu, (const void *)0x080c3b95u,
    (const void *)0x080a3715u, (const void *)0x080a3317u,      (const void *)0x080aeb5fu, (const void *)0x080a331bu,
    (const void *)0x080aec05u, (const void *)0x080a3321u,      (const void *)0u,          (const void *)0u,
};

void strip_box_8x12(uint8_t *box, int n)
{
    for (int i = 0; i < n; i++) {
        uint8_t *btn = box + MENU_ITEMS + (uint32_t)i * MENU_ITEM_B;
        *(const void *const **)(btn + 0x34) = popup_label_vt;
    }
}

void strip_text_8x12(int x, int y, const char *s, int col, void *cv)
{
    for (int i = 0; s[i]; i++)
        fw_glyph((uint16_t)(x + i * 8), (uint16_t)y, &font_8x12, (uint8_t)s[i], (uint8_t)col, cv);
}

void strip_popup_8x12(uint8_t *view, uint8_t *box, const char *const *items, int n, int first_id,
                      int col_w, int row_h, struct rect area)
{
    int w = col_w + 8;
    int h = n * row_h + 4;
    strip_box_at(view, box, items, n, first_id,
                 (struct rect){area.x + (area.w - w) / 2, area.y + (area.h - h) / 2, w, h}, col_w);
    strip_box_8x12(box, n);
}
