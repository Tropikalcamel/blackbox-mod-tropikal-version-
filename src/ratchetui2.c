/*
 * Bank 2 half of ratchetui.c (moved for room in bank 1): ratchet_step2, the REP knob's change to the selected note's
 * ratchet count (see ratchetui.c). Called only when b2_live(); calls only the firmware, never the cave.
 */
#include <stdint.h>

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
