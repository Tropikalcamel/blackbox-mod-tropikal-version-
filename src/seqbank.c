/*
 * Stage 0c.1: sequence banks on the SEQS screen. Original 1010music Blackbox, firmware 3.1.9.
 *
 * SEQS pressed while the SEQS screen is up goes to the next bank: Internal (stock's 16 sequences) -> MIDI ->
 * Automation -> Internal. Pressed from another screen it shows SEQS in the bank it was left in. The MIDI and
 * Automation banks have no sequences yet (their player and storage are 0c.2 / 0c.3): their 16 cells are filled in the
 * bank's colour and taps on the grid do nothing, so a stock sequence is never edited from the wrong bank.
 *
 * Stock: the front panel's SEQS button sets screen 0x2c (bl FUN_0809eaec @0x080a3292); the GUI shows the SEQS view
 * (gui + 0x39f90, built by FUN_080b4f34: a 4 x 4 grid of 0x1a0-byte cells from view + 0x34, rows 0x680 apart, the
 * same cell class as the Mixer's). Its vtable (0x080f0e90): +4 draw (the generic FUN_080aeaf8), +0x10 / +0x14 touch
 * down / move, as the Mixer's (solo.c).
 * The bank lives in the seqmod state block (seqmod.h); no block = Internal, as stock.
 */
#include <stdint.h>
#include "seqmod.h"

#define FN(addr) ((addr) | 1u)

typedef void (*set_screen_fn)(uint8_t *app, int screen, int a, int b);
typedef void (*view_fn)(uint8_t *view, uint8_t *dc);
typedef void (*touch_fn)(uint8_t *view, void *pt, void *arg);
typedef void (*fill_fn)(const int32_t *rect, int color, void *canvas);

#define fw_set_screen ((set_screen_fn)FN(0x0809eaec))
#define fw_view_draw  ((view_fn)FN(0x080aeaf8))
#define fw_seqs_down  ((touch_fn)FN(0x080b4c2c))
#define fw_seqs_move  ((touch_fn)FN(0x080b4ba4))
#define fw_fill       ((fill_fn)FN(0x0808ea22))

#define SCREEN_SEQS  0x2c
#define APP_SCREEN   0x8ca4      /* app: the current screen */
#define VIEW_CELLS   0x34
#define CELL_HIDDEN  0x30
#define CELL_RECT    4           /* int32 x, y, w, h */

static const uint8_t bank_colour[BANKS] = {0, 11, 12};   /* MIDI green, Automation red (meter.c's palette indices) */

seqmod_state_t *seqmod_state(void);                      /* seqmod.c */

static unsigned bank(void)
{
    seqmod_state_t *s = seqmod_state();
    return s && s->bank < BANKS ? s->bank : 0u;
}

/* Replaces the SEQS button's set_screen (bl @0x080a3292). */
void seqbank_pressed(uint8_t *app, int screen, int a, int b)
{
    seqmod_state_t *s = seqmod_state();
    if (s && app[APP_SCREEN] == SCREEN_SEQS)
        s->bank = (uint8_t)((bank() + 1u) % BANKS);
    fw_set_screen(app, screen, a, b);
}

/* SEQS view vtable +4: stock's draw, then the bank's colour over every cell. */
void seqbank_draw(uint8_t *view, uint8_t *dc)
{
    fw_view_draw(view, dc);
    unsigned b = bank();
    if (!b || !dc[1])
        return;
    void *canvas = *(void **)(dc + 4);
    for (unsigned row = 0; row < 4; row++)
        for (unsigned col = 0; col < 4; col++) {
            uint8_t *cell = view + VIEW_CELLS + row * 0x680u + col * 0x1a0u;
            if (!cell[CELL_HIDDEN])
                fw_fill((const int32_t *)(cell + CELL_RECT), bank_colour[b], canvas);
        }
}

/* SEQS view vtable +0x10 / +0x14: the grid answers taps only in the Internal bank. */
void seqbank_touch_down(uint8_t *view, void *pt, void *arg)
{
    if (!bank())
        fw_seqs_down(view, pt, arg);
}

void seqbank_touch_move(uint8_t *view, void *pt, void *arg)
{
    if (!bank())
        fw_seqs_move(view, pt, arg);
}

/*
 * The header: the app writes the shown sequence's title into its header record with snprintf(buf, 0x18, ...): the
 * sequence's own name when it has one (the name as the format, bl @0x0809bd38), else "Seq %d" (bl @0x0809c0da;
 * the piano roll's "Seq %d: %c" is a third call, left alone). The number and the name are the Internal bank's
 * selected sequence, so on the SEQS screen in another bank both read just the bank: "MIDI" / "AUTO" (0c.2 gives the
 * banks their own sequences and numbers).
 */
typedef int (*snprintf_fn)(char *buf, unsigned size, const char *fmt, ...);
#define fw_snprintf ((snprintf_fn)FN(0x080c89f4))
#define APP ((uint8_t *)0x24020088u)

static const char *const bank_title[BANKS] = {0, "MIDI", "AUTO"};

int seqbank_title(char *buf, unsigned size, const char *fmt, int n)
{
    unsigned b = bank();
    if (b && APP[APP_SCREEN] == SCREEN_SEQS)
        fmt = bank_title[b];
    return fw_snprintf(buf, size, fmt, n);
}
