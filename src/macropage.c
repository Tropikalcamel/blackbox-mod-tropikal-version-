/*
 * The Macros page, bank 1 side: stand-ins only (macropage2.c has the page, bank 2). Roi 2026-12-09, "B2": its own page
 * after EQ in the FX cycle. FX on the EQ screen opens it, FX again goes on as stock (screen 0x37), BACK shuts it. It
 * lives inside the EQ view (GUI + 0x8de50, vtable 0x080f06bc). Without bank 2 every hook is stock's.
 *   mp_fx    bl set_screen @0x080a32b2 (the app's FX key, any screen but 0x37 / 0x30)
 *   mp_tick  the EQ view's tick, vtable word 0x080f06bc (stock 0x080aa88c)
 *   mp_note  its notifications, vtable word 0x080f06f0 (stock 0x080aa9b0): the knobs
 *   BACK in pianostrip.c's ps_key, the title in seqpage.c's sp_title (hooks that are there already)
 * The messages word 0x080f06ec is not needed: the page is one widget that takes its own touches.
 */
#include <stdint.h>

#include "macro.h"

#define FN(addr) ((addr) | 1u)
typedef void (*screen_fn)(uint8_t *app, int screen, int a, int b);
typedef void (*tick_fn)(uint8_t *view, uint8_t *flags);
typedef int (*note_fn)(uint8_t *view, const uint16_t *msg);
#define fw_set_screen ((screen_fn)FN(0x0809eaec))
#define fw_eq_tick    ((tick_fn)FN(0x080aa88c))
#define fw_eq_note    ((note_fn)FN(0x080aa9b0))
#define APP_SCREEN    0x8ca4

uint8_t *master_block(void);                      /* master.c */
int b2_live(void);                                /* cpu.c */

static uint8_t *live(void)
{
    return b2_live() ? master_block() : 0;
}

void mp_fx(uint8_t *app, int screen, int a, int b)
{
    uint8_t *m = live();
    if (!m || !mp_fx_b2(m, app[APP_SCREEN]))
        fw_set_screen(app, screen, a, b);
}

void mp_tick(uint8_t *view, uint8_t *flags)
{
    uint8_t *m = live();
    fw_eq_tick(view, flags);
    if (m)
        mp_tick_b2(m, view, flags);
}

int mp_note(uint8_t *view, const uint16_t *msg)
{
    uint8_t *m = live();
    return m && mp_note_b2(m, view, msg) ? 0 : fw_eq_note(view, msg);
}

int mp_back(unsigned key)
{
    uint8_t *m = live();
    return m && mp_back_b2(m, key);
}
