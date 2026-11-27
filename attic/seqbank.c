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
    if (b < 2 || !dc[1])
        return;                                          /* the MIDI bank shows its MSeqs (0c.2): only Automation is filled */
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
    if (bank() < 2)
        fw_seqs_down(view, pt, arg);
}

void seqbank_touch_move(uint8_t *view, void *pt, void *arg)
{
    if (bank() < 2)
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

static const char *const bank_title[BANKS] = {0, "MSeq %d", "AUTO"};
#define SEQ_FMT ((const char *)0x080cf2ccu)              /* stock's "Seq %d" */

int seqbank_title(char *buf, unsigned size, const char *fmt, int n)
{
    unsigned b = bank();
    if (b && APP[APP_SCREEN] == SCREEN_SEQS && (b == 2 || fmt == SEQ_FMT))
        fmt = bank_title[b];                             /* a named MSeq keeps its name */
    return fw_snprintf(buf, size, fmt, n);
}

/* ======================================================================================================================
 * Stage 0c.2: the MIDI bank's 16 sequences (MSeq 1 .. 16), by "bank swap".
 *
 * Stock code hard-codes "a sequence is layer 1" in 20-40 places (the SEQS view builds ids with orr 0x100, settings
 * reject anything else), so MSeqs do not get ids of their own on the app side. Instead, while the swap is on (the
 * MIDI bank, on any screen but PADS / SONG / MIX / FX / PSET / TOOLS), the layer-1 ids of the 16 grid cells stand for
 * the MSeqs: every stock screen (piano roll, Event, REP, settings, A-D, launch) then works on them unchanged.
 *  - App: every editor path reaches a cell's four pattern stores through FUN_08097ce8 (fw_cell). seqbank_cell answers
 *    first: a layer-1 id while the swap is on, or a layer-8 id at any time (what the engine's messages from an MSeq
 *    become), gets the MSeq cell. The cells are made on first use the way the app constructor (0x0808fd60) makes its
 *    own: per pattern store, reset (0x080949e4), note list on the app's shared event pool (0x08063afc), sequence type
 *    0x47 with its defaults (0x08094a1c), list clear (0x08063cc0). Store items and list handles come from the
 *    permanent pool, as stock's do (about 100 KB for all 16).
 *  - App -> engine: the two queue posts (0x08051738: settings and transport, key at +8; 0x08051788: notes, key at
 *    +0x1c) re-address a layer-1 sequence key (0x1_0000 | col << 8 | row) to the MSeq's (0x8_0000 | ...) while the
 *    swap is on.
 *  - Engine: 16 more nodes of stock's sequence class, after Internal Seq 16 in the graph builder's chain (the 0c.2
 *    proof, seqproof.c, generalised), keyed 0x8_0000 | col << 8 | row. MIDI out and its channel come from each MSeq's
 *    own MIDI Out setting (stock's param 0x6b: None = off); seqbank_hold keeps the pad output off (+0x59).
 * Not yet: the step cursor of a playing MSeq on screen (its messages carry the layer-8 key), save / load (0c.3).
 */
#define MSEQS        16
#define CELL_BYTES   0xb0        /* four pattern stores of 0x2c */
#define STORE_BYTES  0x2c
#define STORE_LIST   0x18
#define LIST_POOL    0x10
#define TYPE_SEQ     0x47
#define LAYER_SEQ    0x100       /* app id: layer << 8 | row << 4 | col */
#define LAYER_MSEQ   0x800
#define KEY_SEQ      0x10000u    /* engine key: layer << 16 | col << 8 | row */
#define KEY_MSEQ     0x80000u
#define APP_CELL0    0x1c00      /* stock's cell (0, 0), pattern 0 */

typedef uint8_t *(*perm_alloc_fn)(uint32_t bytes, uint32_t one);
typedef void (*store_fn)(uint8_t *store);
typedef void (*list_init_fn)(uint8_t *list, void *pool, int flag);
typedef void (*set_type_fn)(uint8_t *store, const uint8_t *type);

#define fw_perm_alloc  ((perm_alloc_fn)FN(0x0804436c))
#define fw_store_reset ((store_fn)FN(0x080949e4))
#define fw_list_init   ((list_init_fn)FN(0x08063afc))
#define fw_set_type    ((set_type_fn)FN(0x08094a1c))
#define fw_list_clear  ((store_fn)FN(0x08063cc0))

static const uint8_t swap_off_screens[] = {0x02, 0x2d, 0x2e, 0x2f, 0x07, 0x25, 0x30, 0x36, 0x37};

int seqbank_swapped(void)
{
    if (bank() != 1)
        return 0;
    uint8_t screen = APP[APP_SCREEN];
    for (unsigned i = 0; i < sizeof swap_off_screens; i++)
        if (screen == swap_off_screens[i])
            return 0;
    return 1;
}

int b2_live(void);                           /* cpu.c */
uint8_t *mseq_store(seqmod_state_t *s, uint8_t *app, unsigned id, unsigned pattern, int swapped);   /* seqbank2.c */

/* From seqbank_cell_thunk, at FUN_08097ce8's entry: the MSeq store for this id and pattern, or 0 for stock's. The
   work is in bank 2 (seqbank2.c, for room in bank 1); without it stock's cells (and the MIDI bank shows Internal). */
uint8_t *seqbank_cell(uint8_t *app, const uint8_t *ref, unsigned pattern)
{
    unsigned id = *(const uint16_t *)(ref + 4), layer = id & 0x1f00u;
    if (layer != LAYER_SEQ && layer != LAYER_MSEQ)
        return 0;
    if (!b2_live())
        return layer == LAYER_MSEQ ? app + 0x8cc8 : 0;  /* an MSeq's message never lands on an Internal cell */
    seqmod_state_t *s = seqmod_state();
    if (!s)
        return 0;
    return mseq_store(s, app, id, pattern, layer == LAYER_SEQ && seqbank_swapped());
}

/* From the two queue thunks, before stock posts an app -> engine message: a layer-1 sequence key becomes the MSeq's
   while the swap is on. */
void seqbank_rekey(uint8_t *msg, unsigned at)
{
    uint32_t *k = (uint32_t *)(msg + at);
    uint32_t v = *k;
    if ((v >> 16) == 1u && (v & 0xffu) < 4u && ((v >> 8) & 0xffu) < 4u && seqbank_swapped())
        *k = KEY_MSEQ | (v & 0xffffu);
}

/* ---- the engine side: 16 MSeq nodes after Internal Seq 16 (as seqproof.c's follower) ---- */
typedef void (*seq_init_fn)(uint8_t *node, void *init);
typedef void (*connect_fn)(uint8_t *from, uint8_t *to);
#define fw_seq_ctor  ((store_fn)FN(0x0805c518))
#define fw_seq_init  ((seq_init_fn)FN(0x0805c674))
#define MSEQ_BUILD   0x7f5e0100u     /* our build keys, + 0 .. 15: outside stock's counter */
#define NODE_NEXT    0x10
#define NODE_BUILD   0x14
#define NODE_CELL    0x18
#define NODE_CELL16  0x1c
#define NODE_PAD     0x59
#define ROUTER_N     0x8d0
#define ROUTER_AT    0x49f4
#define ROUTER_MAX   0x3f

uint8_t *seqbank_nodes(uint8_t *counter, uint8_t *list, uint8_t *table, uint8_t *last, void *init)
{
    for (unsigned i = 0; i < MSEQS; i++) {
        uint8_t *node = *(uint8_t **)(list + 0xc08);
        while (node && *(uint32_t *)(node + NODE_BUILD) != MSEQ_BUILD + i)
            node = *(uint8_t **)(node + NODE_NEXT);
        if (!node) {
            uint8_t *tail = *(uint8_t **)(list + 0xc0c);
            if (!tail)
                return last;
            node = fw_perm_alloc(0xcb8, 0);
            if (!node)
                return last;
            fw_seq_ctor(node);
            *(uint32_t *)(node + NODE_BUILD) = MSEQ_BUILD + i;
            *(uint8_t **)(tail + NODE_NEXT) = node;
            *(uint8_t **)(list + 0xc0c) = node;
        }
        node[5] = 1;
        fw_seq_init(node, init);
#ifdef MSEQ_KEY1
        uint32_t row = i / 4u, col = i % 4u, key = KEY_SEQ | col << 8 | row;   /* diagnostic: stock's own keys */
#else
        uint32_t row = i / 4u, col = i % 4u, key = KEY_MSEQ | col << 8 | row;
#endif
        *(uint32_t *)(node + NODE_CELL) = key;
        *(uint16_t *)(node + NODE_CELL16) = (uint16_t)key;
        node[NODE_PAD] = 0;
        node[NODE_PAD + 1] = 0;
        uint32_t n = *(uint32_t *)(counter + ROUTER_N);
        if (n < ROUTER_MAX) {
            ((uint8_t **)table)[ROUTER_AT + n] = node;
            *(uint32_t *)(counter + ROUTER_N) = n + 1;
        }
        connect_fn connect = (connect_fn)(*(uint32_t **)last)[6];
        connect(last, node);
        last = node;
    }
    return last;
}

/* Every block an MSeq plays (seqmod_ratchet_tick): MIDI only, never a pad (stock's defaults would turn it back on). */
void seqbank_hold(uint8_t *seq)
{
    uint32_t b = *(const uint32_t *)(seq + NODE_BUILD) - MSEQ_BUILD;
    if (b < MSEQS)
        seq[NODE_PAD] = 0;
}
