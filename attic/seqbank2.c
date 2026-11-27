/*
 * Bank 2 half of the sequencer's screen code (SEQ 0c.3, for room in bank 1: the installer keeps bank 1's last 1 KB).
 * Called from bank 1 only when b2_live(); calls only the firmware, never the cave (test_bank2.py).
 *  - ratchet_step2: ratchetui.c's REP knob, the selected note's ratchet count (see ratchetui.c).
 *  - mseq_store: seqbank.c's MSeq cells for fw_cell (see seqbank.c): made on first use in the MIDI bank, as the app
 *    constructor makes its own; an MSeq's own (layer 8) id gets its cell once they exist, stock's dummy before.
 */
#include <stdint.h>
#include "seqmod.h"

#define FN(addr) ((addr) | 1u)

struct event {                   /* 0x18 bytes */
    uint8_t type, cond;
    uint16_t chan;
    uint32_t start, length, id;
    uint16_t pitch, velocity;
    uint16_t ratchet, silayer;   /* +0x14: value2_lo on automation events; the ratchet count on a note */
};

struct list {
    uint16_t *handles;           /* the low 14 bits index the pool */
    uint32_t count, index, _r;
    struct event **pool;
};

struct ref {
    uint32_t tag;
    uint16_t id, _r;
};

struct msg {
    uint16_t id, _r0;
    uint32_t tag;
    uint16_t seq, _r1;
    int32_t a, b, c;
};

typedef void (*roll_knob_fn)(uint8_t *roll, int counts);
typedef uint8_t *(*cell_fn)(uint8_t *app, const void *ref, unsigned layer);
typedef uint32_t (*cell_param_fn)(uint8_t *cell, unsigned param);
typedef void (*engine_event_fn)(uint8_t *engine, uint32_t seq, const struct event *event, uint32_t zero,
                                unsigned layer);
typedef void (*app_post_fn)(uint8_t *queue, const struct msg *m);
typedef void (*knob_bind_fn)(int param, int value, uint8_t *knob);
typedef void (*knob_clear_fn)(uint8_t *knob);

#define fw_roll_length  ((roll_knob_fn)FN(0x080bacd8))       /* stock handler for encoder 2 */
#define fw_cell         ((cell_fn)FN(0x08097ce8))
#define fw_cell_param   ((cell_param_fn)FN(0x08093e9c))
#define fw_engine_event ((engine_event_fn)FN(0x0804c798))    /* add / update one note in the engine, by id */
#define fw_app_post     ((app_post_fn)FN(0x080b5758))        /* queue a message for the views */
#define fw_knob_bind    ((knob_bind_fn)FN(0x080b1084))       /* a readout shows param = value */
#define fw_knob_clear   ((knob_clear_fn)FN(0x080b04c8))

#define APP    ((uint8_t *)0x24020088u)
#define ENGINE ((uint8_t *)0x2400a9c0u)

#define VIEW_ROLL        0x38        /* the piano roll widget: what the knob handlers are given */
#define VIEW_SEQ         0xb490      /* the shown sequence: struct ref */
#define VIEW_EVENT_MODE  0xb8b2      /* Event is on */
#define VIEW_PANEL       0x10d30     /* the Event panel */
#define PANEL_PLAY       0x8d8       /* its PLAY readout */
#define PANEL_RATCH      0x5f8       /* the readout stock leaves empty: ours */
#define PANEL_NOTE       0xbf8       /* the selected note's id (0 = none) */
#define APP_QUEUE        0x30
#define APP_DIRTY        0x8cc4
#define CELL_LIST        0x18

#define PARAM_LAYER      0xc0
#define P_RATCHET        0x193       /* registered by seqmod_register; free in stock (test_param_ids.py) */
#define RATCHET_MAX      8
#define MSG_REFRESH      0x66
#define MSG_TAG          0x080cfba4u
#define COUNTS_PER_STEP  400         /* encoder counts per detent, as the stock integer knobs use */

void ratchet_step2(uint8_t *view, int steps)
{
    uint32_t note = *(const uint32_t *)(view + VIEW_PANEL + PANEL_NOTE);
    const struct ref *shown = (const struct ref *)(view + VIEW_SEQ);
    unsigned id = shown->id;
    if (!note || (id & 0xff) >> 4 > 3 || (id & 0xf) > 4)
        return;                                              /* no note, or not a sequence cell */
    struct ref ref = {0, (uint16_t)id, 0};
    unsigned layer = fw_cell_param(fw_cell(APP, &ref, 0), PARAM_LAYER) & 0xff;
    if (layer > 3)
        return;
    struct list *l = (struct list *)(fw_cell(APP, &ref, layer) + CELL_LIST);
    struct event *pool = *l->pool;
    for (uint32_t i = 0; i < l->count; i++) {
        struct event *e = &pool[l->handles[i] & 0x3fff];
        if (e->id != note || e->type != 1)
            continue;
        int n = e->ratchet ? e->ratchet : 1;
        n += steps;
        n = n < 1 ? 1 : n > RATCHET_MAX ? RATCHET_MAX : n;
        if (n == (e->ratchet ? e->ratchet : 1))
            return;
        e->ratchet = (uint16_t)(n > 1 ? n : 0);
        uint32_t seq = (id & 0xf) | (id >> 8 & 0x1f) << 16 | (id >> 4 & 0xf) << 8;
        fw_engine_event(ENGINE, seq, e, 0, layer);
        struct msg m = {MSG_REFRESH, 0, MSG_TAG, (uint16_t)id, 0, 0, 0, 0};
        fw_app_post(APP + APP_QUEUE, &m);
        APP[APP_DIRTY] = 1;
        return;
    }
}


/* ---- MSeq cells ---- */
#define MSEQS        16
#define CELL_BYTES   0xb0
#define STORE_BYTES  0x2c
#define STORE_LIST   0x18
#define LIST_POOL    0x10
#define TYPE_SEQ     0x47
#define LAYER_SEQ    0x100
#define LAYER_MSEQ   0x800
#define APP_CELL0    0x1c00
#define APP_DUMMY    0x8cc8      /* what stock's fw_cell gives an id it does not know */

typedef uint8_t *(*perm_alloc_fn)(uint32_t bytes, uint32_t one);
typedef void (*store_fn)(uint8_t *store);
typedef void (*list_init_fn)(uint8_t *list, void *pool, int flag);
typedef void (*set_type_fn)(uint8_t *store, const uint8_t *type);
#define fw_perm_alloc  ((perm_alloc_fn)FN(0x0804436c))
#define fw_store_reset ((store_fn)FN(0x080949e4))
#define fw_list_init   ((list_init_fn)FN(0x08063afc))
#define fw_set_type    ((set_type_fn)FN(0x08094a1c))
#define fw_list_clear  ((store_fn)FN(0x08063cc0))

static uint8_t *make_cells(seqmod_state_t *s, uint8_t *app)
{
    void *pool = *(void **)(app + APP_CELL0 + STORE_LIST + LIST_POOL);
    if (!pool)
        return 0;                                        /* the app is not built yet */
    uint8_t *cells = fw_perm_alloc(MSEQS * CELL_BYTES, 1);
    if (!cells)
        return 0;
    static const uint8_t type = TYPE_SEQ;
    for (unsigned i = 0; i < MSEQS * CELL_BYTES; i++)
        cells[i] = 0;
    for (unsigned c = 0; c < MSEQS; c++)
        for (unsigned p = 0; p < 4; p++) {
            uint8_t *store = cells + c * CELL_BYTES + p * STORE_BYTES;
            fw_store_reset(store);
            fw_list_init(store + STORE_LIST, pool, 0);
            fw_set_type(store, &type);
            fw_list_clear(store + STORE_LIST);
        }
    s->mseq = cells;
    return cells;
}

uint8_t *mseq_store(seqmod_state_t *s, uint8_t *app, unsigned id, unsigned pattern, int swapped)
{
    unsigned layer = id & 0x1f00u, row = (id >> 4) & 0xfu, col = id & 0xfu;
    if (row > 3 || col > 3 || pattern > 3)
        return 0;
    uint8_t *cells;
    if (layer == LAYER_SEQ && swapped) {
        cells = s->mseq ? s->mseq : make_cells(s, app);  /* first use in the MIDI bank (the GUI / app at work) */
    } else if (layer == LAYER_MSEQ) {
        /* An MSeq's own messages back to the app. NEVER make the cells from here: that is the app's message handling,
           at boot too, and making a cell sends its defaults to the engine. Before they exist: stock's dummy. */
        cells = s->mseq;
        if (!cells)
            return app + APP_DUMMY;
    } else {
        return 0;
    }
    return cells ? cells + (row * 4u + col) * CELL_BYTES + pattern * STORE_BYTES : 0;
}
