/*
 * Piano roll, Event editor: the top-right knob sets the selected note's ratchet (1 .. 8 hits over its length, played
 * by ratchet.c), shown as a third readout, "REP:", between VEL and PLAY. Original 1010music Blackbox, firmware 3.1.9.
 * Replaces rotate.c (SEQ 0b.8: the knob used to rotate the sequence; not needed in the Event editor).
 *
 * Stock: the piano roll hands encoder 2 (top right) to the note-length handler whether Event is on or not (bl
 * @0x080c179a), so in the Event editor it repeated what the note editor does. With Event off it still does.
 * The Event panel (view + 0x10d30, built at 0x080aac28) has four readouts, at +0x38, +0x318, +0x5f8 and +0x8d8; stock
 * binds two when a note is selected (0x080ab004: VEL, param 0x10d, at +0x318; PLAY, 0x10e, at +0x8d8), keeps the
 * note's id at +0xbf8 and clears both when none is (0x080ab034). The readout at +0x5f8 is built and placed but never
 * bound: ratchet_show binds it to P_RATCHET (registered by seqmod_register as "REP:", 1 .. 8) with the note's count,
 * and ratchet_clear clears it with the others.
 *
 * The count lives in the note event's +0x14 (0 = 1 hit). A turn finds the selected note by id in the shown
 * sequence's edited layer, as the app keeps it (a handle array into a pool, as seqfix.c / the old rotate.c), sets
 * the count, sends the note to the engine the way stock's edit handler sends one (by id), and posts one refresh
 * (message 0x66), which reloads the piano roll and re-binds the panel to the same note, so the readout follows.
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

void bkp_enable(void);
#define ACC (*(volatile int16_t *)0x388006f0u)               /* backup SRAM: counts not yet turned into a step */

void ratchet_step(uint8_t *view, int steps)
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

/* Replaces the piano roll's call to the note-length handler for encoder 2 (bl @0x080c179a). */
void ratchet_knob(uint8_t *roll, int counts)
{
    uint8_t *view = roll - VIEW_ROLL;
    if (!view[VIEW_EVENT_MODE]) {
        fw_roll_length(roll, counts);
        return;
    }
    bkp_enable();
    int acc = ACC;
    if (acc <= -COUNTS_PER_STEP || acc >= COUNTS_PER_STEP)
        acc = 0;                                             /* never written yet */
    acc += counts;
    int steps = acc / COUNTS_PER_STEP;
    ACC = (int16_t)(acc - steps * COUNTS_PER_STEP);
    if (steps)
        ratchet_step(view, steps);
}

/* From ratchet_show_thunk, which replaces the VEL bind (bl @0x080ab01a) and makes it first: the panel and the note
   it is being bound to. */
void ratchet_show(uint8_t *panel, const struct event *e)
{
    unsigned n = e->type == 1 && e->ratchet > 1 ? e->ratchet : 1u;
    fw_knob_bind(P_RATCHET, (int)(n > RATCHET_MAX ? RATCHET_MAX : n), panel + PANEL_RATCH);
}

/*
 * The panel's layout (FUN_080aaada, given its rect {x, y, w, h}) places four readouts, each half the width, with an
 * anchor byte at readout + 0x32: VEL (anchor 2) at the left, PLAY (4) at the right, +0x38 (1, unused) at the left,
 * +0x5f8 (3) at the right. On the unit the panel is one low bar, so they share a line: VEL left-aligned at the left
 * edge, PLAY right-aligned at the right edge - and ours, right-aligned too, drew over PLAY (photo, 2026-11-27).
 * Its call at 0x080aab6e hands it the rect at the bar's middle (x + w/2): here it is left-aligned like the
 * unused one (anchor 1) and starts REP_LEFT pixels before the middle, so "REP: 8" sits about centred. The rect is
 * given back as it came, since PLAY's placement after it reads the same x.
 */
typedef void (*place_fn)(uint8_t *widget, int32_t *rect);
#define fw_place      ((place_fn)FN(0x080afeb2))
#define READOUT_ANCHOR 0x32
#define ANCHOR_LEFT   1
#define REP_LEFT      18         /* half of "REP: 8", about 6 characters of the small font */

void ratchet_place(uint8_t *widget, int32_t *rect)
{
    widget[READOUT_ANCHOR] = ANCHOR_LEFT;
    rect[0] -= REP_LEFT;
    fw_place(widget, rect);
    rect[0] += REP_LEFT;
}

/* Replaces the clear of the PLAY readout when no note is selected (bl @0x080ab044): ours goes with it. */
void ratchet_clear(uint8_t *play)
{
    fw_knob_clear(play);
    fw_knob_clear(play - PANEL_PLAY + PANEL_RATCH);
}
