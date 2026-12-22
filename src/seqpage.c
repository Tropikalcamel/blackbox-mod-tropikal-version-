/*
 * The SEQS page (SEQ 0g): a third side menu, and the Mode Matrix. Bank 1 half (SEQ 0n): what the hooks call. Each
 * stand-in does stock's work and, while the matching bank 2 is live and master.c's block is there, hands seqpage2.c
 * its part. Without them the page and SEQS are stock. What the page does is told in seqpage2.c.
 * Hooks (patches/seqmod.py): the page's vtable (0x080f0e90) tick slot 0, messages slot 12, notifications slot 13;
 * SEQS pressed (bl set_screen @0x080a3292); the settings list's cell (bl @0x0808bb44), rows (bl @0x080a7314), tabs
 * (bl @0x080a7344), messages (vtable word 0x080f00b4) and notifications (0x080f00b8); the title bar (bl @0x080ab7b2).
 * Memory: master.c's SDRAM block, SEQPAGE_OFFSET (0x2000).
 */
#include "seqpage.h"
#include "gen.h"

#define FN(addr) ((addr) | 1u)

typedef void (*tick_fn)(uint8_t *page, void *arg);
typedef int (*msg_fn)(uint8_t *w, const uint16_t *msg);
typedef void (*screen_fn)(uint8_t *app, int id, int a, int b);
typedef int (*rows_fn)(void *model, const void *cell, void *buf, int tab);
typedef int (*title_fn)(void *model, uint8_t *info);
typedef void (*cell_fn)(uint8_t *view, const void *msg);
typedef int (*tabs_fn)(void *model, const void *cell, uint8_t *info, int tab);
typedef uint32_t (*ticks_fn)(void);

#define fw_page_tick   ((tick_fn)FN(0x080b55f4))
#define fw_page_msg    ((msg_fn)FN(0x080b4dec))
#define fw_page_note   ((msg_fn)FN(0x080b5284))
#define fw_set_screen  ((screen_fn)FN(0x0809eaec))
#define fw_rows        ((rows_fn)FN(0x08098d40))
#define fw_title       ((title_fn)FN(0x0809bbf8))
#define fw_list_cell   ((cell_fn)FN(0x080a7230))
#define fw_list_msg    ((msg_fn)FN(0x080a7468))
#define fw_list_note   ((msg_fn)FN(0x080a789c))
#define fw_tabs        ((tabs_fn)FN(0x080996b0))
#define fw_ticks       ((ticks_fn)FN(0x08088d20))  /* xTaskGetTickCount: 1 ms */

uint8_t *master_block(void);                      /* master.c */
int b2_live(void);                                /* cpu.c */
int mp_title_b2(uint8_t *mem, uint8_t *info, int on_eq);   /* macropage2.c */

#define PRISM_BYTES    0x56800u
#define SEQPAGE_OFFSET (PRISM_BYTES + 0x42110u)   /* master.c: EXTRA_BYTES gives it 0x2000 */
_Static_assert(sizeof(struct seqpage) <= 0x2000, "master.c gives seqpage.c 0x2000 bytes");
_Static_assert(sizeof(struct seqpage) <= 0x2000 - GEN2_BYTES, "GEN patterns B-D take the tail of seqpage's block");
_Static_assert(GEN2_OFFSET == SEQPAGE_OFFSET + 0x2000u - GEN2_BYTES, "gen.h and seqpage.c agree on the block");

#define SCREEN         0x8ca4                     /* the app's current screen */
#define SCR_SEQS       0x2c
#define SCR_LIST       0x1e
#define GUI_PTR        (*(uint8_t *const volatile *)0x24002e6cu)
#define GUI_ROOT       0x280
#define GUI_LIST       0x2a040                    /* the settings list view */
#define ROOT_PAGE      0x34
#define GUI_EQ         0x8de50                   /* the EQ view: the Macros page lives in it (macropage2.c) */

static struct seqpage *block(void)
{
    uint8_t *mem = master_block();
    return mem ? (struct seqpage *)(mem + SEQPAGE_OFFSET) : 0;
}

/* the block, made ready once a boot (its magic word is zeroed by master_alloc), while bank 2 can run the page */
static struct seqpage *live(void)
{
    struct seqpage *p = b2_live() ? block() : 0;
    if (p && p->magic != SP_MAGIC) {
        p->page = 0;
        p->want = p->matrix = p->hid = p->tab = p->pat = p->built = p->centred = 0;
        p->magic = SP_MAGIC;
    }
    return p;
}

/* ---- the side menu ---- */

void sp_tick(uint8_t *page, void *arg)
{
    fw_page_tick(page, arg);
    struct seqpage *p = live();
    if (p)
        sp_tick_b2(p, page, fw_ticks());
}

int sp_note(uint8_t *page, const uint16_t *msg)
{
    int r = fw_page_note(page, msg);
    struct seqpage *p = live();
    if (p && p->page == page)
        sp_sync_b2(p, page);
    return r;
}

int sp_msg(uint8_t *page, const uint16_t *msg)
{
    struct seqpage *p = live();
    int r = p ? sp_msg_b2(p, page, msg) : SP_STOCK;
    return r != SP_STOCK ? r : fw_page_msg(page, msg);
}

/* ---- the Mode Matrix ---- */

/* SEQS pressed (app task; bl set_screen(app, 0x2c) @0x080a3292). */
void sp_seqs(uint8_t *app, int id, int a, int b)
{
    struct seqpage *p = live();
    if (p && app[SCREEN] == SCR_SEQS) {
        p->want = 1;
        fw_set_screen(app, SCR_LIST, 0, 0);       /* stock's list (as INFO opens it); BACK comes back to SEQS */
        return;
    }
    if (p && app[SCREEN] == SCR_LIST && p->matrix)
        id = SCR_SEQS;
    fw_set_screen(app, id, a, b);
}

void sp_list_cell(uint8_t *view, const void *msg)
{
    fw_list_cell(view, msg);
    struct seqpage *p = live();
    if (p)
        sp_list_cell_b2(p, view);
}

/* App task (seqmod_ui_set): the pattern the matrix shows, whose store its edits go to. */
unsigned sp_pattern(void)
{
    const struct seqpage *p = block();
    return p && p->magic == SP_MAGIC && p->pat < SP_PATTERNS ? p->pat : 0u;
}

int sp_tabs(void *model, const void *cell, uint8_t *info, int tab)
{
    int r = fw_tabs(model, cell, info, tab);
    struct seqpage *p = live();
    if (r && p && p->matrix)
        sp_tabs_b2(p, info);
    return r;
}

int sp_list_note(uint8_t *view, const uint16_t *msg)
{
    struct seqpage *p = live();
    int r = p && p->matrix ? sp_list_note_b2(p, view, msg) : SP_STOCK;
    return r != SP_STOCK ? r : fw_list_note(view, msg);
}

void song_rows_fix(void *model, void *buf);
void song_title_fix(void *model, uint8_t *info);

int sp_rows(void *model, const void *cell, void *buf, int tab)
{
    struct seqpage *p = live();
    if (!p || !p->matrix) {
        int r = fw_rows(model, cell, buf, tab);
        if (r)
            song_rows_fix(model, buf);
        return r;
    }
    sp_rows_b2(p, buf, tab);
    return 1;
}

int sp_list_msg(uint8_t *view, const uint16_t *msg)
{
    struct seqpage *p = live();
    int r = p ? sp_list_msg_b2(p, view, msg) : SP_STOCK;
    return r != SP_STOCK ? r : fw_list_msg(view, msg);
}

int sp_title(void *model, uint8_t *info)
{
    int r = fw_title(model, info);
    struct seqpage *p = live();
    if (p) {
        uint8_t *gui = GUI_PTR, *view = gui ? gui + GUI_LIST : 0;
        mp_title_b2(master_block(), info, gui && *(uint8_t **)(gui + GUI_ROOT + ROOT_PAGE) == gui + GUI_EQ);   /* macro.h */
        sp_title_b2(p, info, view, p->matrix && view && *(uint8_t **)(gui + GUI_ROOT + ROOT_PAGE) == view);
    }
    if (r)
        song_title_fix(model, info);
    return r;
}
