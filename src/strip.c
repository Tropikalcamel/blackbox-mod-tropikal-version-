/* The bottom-strip kit (SEQ 0f): see strip.h. */
#include "strip.h"

#define FN(addr) ((addr) | 1u)

typedef void (*w_fn)(uint8_t *w);
typedef void (*w_int_fn)(uint8_t *w, int v);
typedef void (*w_ptr_fn)(uint8_t *w, const void *p);
typedef void (*child_fn)(uint8_t *parent, uint8_t *child);
typedef void (*menu_add_fn)(uint8_t *menu, const char *label, int id, int style);
typedef uint32_t (*ticks_fn)(void);

#define fw_button     ((w_fn)FN(0x080a3d34))
#define fw_rect       ((w_ptr_fn)FN(0x080a3758))
#define fw_label      ((w_ptr_fn)FN(0x080a3dec))
#define fw_pressed    ((w_int_fn)FN(0x080a3e00))
#define fw_hide       ((w_int_fn)FN(0x080ae586))  /* + 0x30 = hidden, + 0x31 / + 0x32 = drawn again */
#define fw_menu       ((w_fn)FN(0x080bd2e4))
#define fw_menu_add   ((menu_add_fn)FN(0x080bd5b8))
#define fw_menu_hide  ((w_int_fn)FN(0x080bd24c))
#define fw_add_child  ((child_fn)FN(0x080aec44))  /* appends: under what is already there */
#define fw_to_front   ((child_fn)FN(0x080aec90))
#define fw_ticks      ((ticks_fn)FN(0x08088d20))  /* xTaskGetTickCount: 1 ms */

#define BTN_ID        0x14
#define KIDS          0x1c                        /* first child, in drawing order (FUN_080aeb44) */
#define NEXT          0x24                        /* the next one */
#define MENU_ROWS     0x1308
#define MENU_COL_W    0x130c
#define MENU_ITEMS    0x34                        /* its item buttons, 0xa0 apart (FUN_080bd25c) */
#define MENU_ITEM_B   0xa0
#define MENU_CUR      0x12f8                      /* the lit item (-1: none); a press puts that one out first */

uint32_t strip_now(void)
{
    return fw_ticks();
}

void strip_buttons(uint8_t *view, strip_btn *btn, int n, int first_id, const char *const *names)
{
    for (int i = 0; i < n; i++) {
        uint8_t *b = btn[i];
        fw_button(b);
        *(int32_t *)(b + BTN_ID) = first_id + i;
        fw_label(b, names[i]);
        fw_add_child(view, b);
    }
}

void strip_place(strip_btn *btn, int n, int32_t x, int32_t y)
{
    for (int i = 0; i < n; i++) {
        struct rect r = {x + i * STRIP_BTN_W, y, STRIP_BTN_W, STRIP_H};
        fw_rect(btn[i], &r);
    }
}

void strip_rect(uint8_t *btn, struct rect r)
{
    fw_rect(btn, &r);
}

void strip_label(uint8_t *btn, const char *s)
{
    fw_label(btn, s);
}

void strip_pressed(uint8_t *btn, int on)
{
    fw_pressed(btn, on);
}

void strip_hide(uint8_t *w, int hidden)
{
    fw_hide(w, hidden);
}

void strip_hide_all(strip_btn *btn, int n, int hidden)
{
    for (int i = 0; i < n; i++)
        strip_hide(btn[i], hidden);
}

void strip_hide_tree(uint8_t *w, int hidden)
{
    strip_hide(w, hidden);
    int guard = 0;
    for (uint8_t *c = *(uint8_t **)(w + KIDS); c && guard < 32; c = *(uint8_t **)(c + NEXT), guard++)
        strip_hide(c, hidden);
}

void strip_front(uint8_t *view, uint8_t *w)
{
    fw_to_front(view, w);
}

void strip_box_at(uint8_t *view, uint8_t *box, const char *const *items, int n, int first_id, struct rect r, int col_w)
{
    fw_menu(box);
    *(struct rect *)(box + 4) = r;
    *(int32_t *)(box + MENU_ROWS) = n;            /* one column */
    *(int32_t *)(box + MENU_COL_W) = col_w;
    for (int i = 0; i < n; i++)
        fw_menu_add(box, items[i], first_id + i, 0xf);
    fw_add_child(view, box);
    fw_menu_hide(box, 1);
    fw_to_front(view, box);                       /* over the roll, the header and the panels */
}

void strip_box(uint8_t *view, uint8_t *box, const char *const *items, int n, int first_id, struct rect area)
{
    int h = n * STRIP_ROW_H + 4;
    strip_box_at(view, box, items, n, first_id, (struct rect){area.x + (area.w - STRIP_BOX_W) / 2,
                                                              area.y + (area.h - h) / 2, STRIP_BOX_W, h}, STRIP_BTN_W);
}

void strip_box_current(uint8_t *box, int n, int k)
{
    for (int i = 0; i < n; i++)
        fw_pressed(box + MENU_ITEMS + i * MENU_ITEM_B, i == k);
    *(int32_t *)(box + MENU_CUR) = k;
}

int strip_box_open(const uint8_t *box)
{
    return !box[W_HIDDEN];
}

void strip_box_show(uint8_t *box, uint8_t *btn, int open)
{
    if (open)
        fw_menu_hide(box, 0);
    else if (strip_box_open(box))
        fw_menu_hide(box, 1);                     /* hiding redraws the whole view: what is under it comes back */
    fw_pressed(btn, open);
}

void strip_down(struct tap *t, uint32_t now)
{
    t->down = now;
}

int strip_long(const struct tap *t, uint32_t now)
{
    return now - t->down >= STRIP_LONG_MS;
}

int strip_double(struct tap *t, uint32_t now)
{
    int second = now - t->last < STRIP_TAP2_MS;
    t->last = second ? now - STRIP_TAP2_MS : now;
    return second;
}
