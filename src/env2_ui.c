/*
 * Env 2 PadView UI (Bank 2):
 * - '...' button in PadView header (226, 182, 46, 38), shown on Sample / Granular / Multi-sample Page 0.
 * - Option B strip (y = 156..182, 4 x 80 x 26): Sync | Loop | Env 2 | Env 1; knobs resized to (0, 40, 320, 116).
 */
#include "env2.h"
#include <stdint.h>

#define FN(addr) ((addr) | 1u)

typedef void (*btn_ctor_fn)(void *b);
typedef void (*add_child_fn)(void *parent, void *child);
typedef void (*set_rect_fn)(void *w, const int32_t *r);
typedef void (*set_hidden_fn)(void *w, int hidden);
typedef void (*set_text_fn)(void *w, const char *s);
typedef void (*set_lit_fn)(void *w, int on);
typedef int  (*setting_fn)(const void *store, unsigned param);
typedef void (*store_set_fn)(void *store, unsigned param, int val);
typedef void (*knob_bind_fn)(void *knob, unsigned param, int val, int force);
typedef void (*knobs_rect_fn)(void *knobs, const int32_t *r);
typedef void (*post_fn)(void *view, const void *msg);
typedef void (*refresh_fn)(void *view);

#define fw_btn_ctor   ((btn_ctor_fn)FN(0x080a3d34))
#define fw_add_child  ((add_child_fn)FN(0x080aec44))
#define fw_to_front   ((add_child_fn)FN(0x080aec90))
#define fw_set_rect   ((set_rect_fn)FN(0x080a3758))
#define fw_set_hidden ((set_hidden_fn)FN(0x080ae586))
#define fw_set_text   ((set_text_fn)FN(0x080a3dec))
#define fw_text_set   ((set_text_fn)FN(0x080c3b98))
#define fw_set_lit    ((set_lit_fn)FN(0x080a3e00))
#define fw_setting    ((setting_fn)FN(0x08093e9c))
#define fw_store_set  ((store_set_fn)FN(0x08093ecc))
#define fw_knob_bind  ((knob_bind_fn)FN(0x080a93fc))
#define fw_knobs_rect ((knobs_rect_fn)FN(0x080a8678))
#define fw_post       ((post_fn)FN(0x080aed14))
#define fw_pad_refresh ((refresh_fn)FN(0x080b892c))

#define APP_PADS      (0x24020088u + 0x1840u)
#define VIEW_NAME     0xad0u
#define VIEW_KNOBS    0xa5e8u
#define VIEW_CELL     0xd814u
#define VIEW_PAGE     0xf6ccu
#define BTN_ID        0x14u
#define KNOB_BASE     0x40u
#define KNOB_STRIDE   0x3d0u
#define KNOB_TEXT     0xa0u
#define P_MODE        0x8bu
#define MSG_EDIT      0x6eu

/* Button IDs for PadView message handling */
#define ID_MORE       0x7f0u
#define ID_SYNC       0x7f1u
#define ID_LOOP       0x7f2u
#define ID_ENV2       0x7f3u
#define ID_ENV1       0x7f4u

static const uint16_t env1_ids[4] = {0x3cu, 0x3eu, 0x3fu, 0x40u};
static const uint16_t env2_ids[4] = {P_ENV2_ATK, P_ENV2_DEC, P_ENV2_SUS, P_ENV2_REL};

static void build_ui(struct env2_state *s, uint8_t *view)
{
    static const char *const labels[5] = {"...", "Sync", "Loop", "Env 2", "Env 1"};
    static const int32_t rects[5][4] = {
        {226, 182, 46, 38},
        {  0, 156, 80, 26},
        { 80, 156, 80, 26},
        {160, 156, 80, 26},
        {240, 156, 80, 26}
    };
    for (unsigned i = 0; i < 5; i++) {
        uint8_t *b = s->btns[i];
        fw_btn_ctor(b);
        *(int32_t *)(b + BTN_ID) = (int32_t)(ID_MORE + i);
        fw_set_text(b, labels[i]);
        fw_add_child(view, b);
        fw_to_front(view, b);
        fw_set_rect(b, rects[i]);
        fw_set_hidden(b, 1);
    }
    s->ui_built = 1;
}

static void apply_layout(struct env2_state *s, uint8_t *view, int eligible)
{
    int32_t name_r[4]  = {87, 182, eligible ? 138 : 185, 38};
    int32_t knobs_r[4] = {0, 40, 320, (eligible && s->ui_open) ? 116 : 140};
    fw_set_rect(view + VIEW_NAME, name_r);
    fw_set_hidden(s->btns[0], !eligible);
    fw_set_lit(s->btns[0], eligible && s->ui_open);
    for (unsigned i = 1; i < 5; i++)
        fw_set_hidden(s->btns[i], !(eligible && s->ui_open));
    fw_knobs_rect(view + VIEW_KNOBS, knobs_r);
}

static void bind_adsr_knobs(struct env2_state *s, uint8_t *view, const void *store)
{
    const uint16_t *ids = s->ui_env2 ? env2_ids : env1_ids;
    int sync_on = s->ui_env2 && fw_setting(store, P_ENV2_SYNC);
    for (unsigned k = 0; k < 4; k++) {
        uint8_t *knob = view + VIEW_KNOBS + KNOB_BASE + (4u + k) * KNOB_STRIDE;
        int val = fw_setting(store, ids[k]);
        fw_knob_bind(knob, ids[k], val, 1);
        if (sync_on && k != 2u) {
            fw_text_set(knob + KNOB_TEXT, env2_sync_name_b2((unsigned)(val < 0 ? 0 : val)));
        }
    }
}

void env2_ui_tick_b2(struct env2_state *s, uint8_t *view)
{
    if (!s->ui_built)
        build_ui(s, view);

    uint16_t ref = *(const uint16_t *)(view + VIEW_CELL);
    int page = *(const int32_t *)(view + VIEW_PAGE);
    int row = (ref >> 4) & 0xf, col = ref & 0xf;
    int is_pad = (ref >> 8) == 0u && row < 4 && col < 4;
    unsigned p = (unsigned)(row * 4 + col) & 15u;
    const void *store = (const void *)(APP_PADS + (p >> 2) * 0xf0u + (p & 3u) * 0x30u);
    int mode = is_pad ? fw_setting(store, P_MODE) : -1;
    /* Sample (0), Granular (3), Multi-sample (4) on Page 0 only; Clip (1) and Slicer (2) excluded */
    int eligible = is_pad && page == 0 && (mode == 0 || mode == 3 || mode == 4);

    if (eligible != (int)s->ui_eligible || p != s->ui_pad) {
        if (!eligible) {
            s->ui_open = 0;
            s->ui_env2 = 0;
        }
        s->ui_eligible = (uint8_t)eligible;
        s->ui_pad = (uint8_t)p;
        apply_layout(s, view, eligible);
        if (eligible)
            bind_adsr_knobs(s, view, store);
    }

    if (eligible && s->ui_open) {
        int sync_on = fw_setting(store, P_ENV2_SYNC) != 0;
        int loop_on = fw_setting(store, P_ENV2_LOOP) != 0;
        fw_set_lit(s->btns[1], sync_on);
        fw_set_lit(s->btns[2], loop_on);
        fw_set_lit(s->btns[3], s->ui_env2);
        fw_set_lit(s->btns[4], !s->ui_env2);
        if (s->ui_env2) {
            uint8_t *k4 = view + VIEW_KNOBS + KNOB_BASE + 4u * KNOB_STRIDE;
            if (*(const uint16_t *)(k4 + 0x94u) != P_ENV2_ATK)
                bind_adsr_knobs(s, view, store);
            if (sync_on) {
                for (unsigned k = 0; k < 4; k++) {
                    if (k == 2u)
                        continue;
                    uint8_t *knob = view + VIEW_KNOBS + KNOB_BASE + (4u + k) * KNOB_STRIDE;
                    int val = fw_setting(store, env2_ids[k]);
                    fw_text_set(knob + KNOB_TEXT, env2_sync_name_b2((unsigned)(val < 0 ? 0 : val)));
                }
            }
        }
    }
}

static void post_pad_param(uint8_t *view, void *store, uint16_t ref_id, unsigned param, int val)
{
    fw_store_set(store, param, val);
    uint32_t m[6];
    m[0] = MSG_EDIT;
    m[1] = 0x080cfba4u;   /* MSG_TAG (mix2.c) */
    m[2] = ref_id & 0xffu;
    m[3] = param;
    m[4] = (uint32_t)val;
    m[5] = 0;
    fw_post(view, m);
}

/* Called from chop_pages_b2 (0x080b8956): when Env 2 is active on Page 0, replace Env 1's four
 * ADSR entries (0x3c, 0x3e, 0x3f, 0x40) right in the page list before stock binds the knobs/rows. */
void env2_pages_b2(uint8_t *mem, const void *cell, uint32_t *list, int page)
{
    if (!mem || !cell || page != 0)
        return;
    struct env2_state *s = (struct env2_state *)(mem + ENV2_OFFSET);
    if (s->magic != ENV2_MAGIC || !s->ui_env2 || !s->ui_eligible)
        return;
    uint32_t n = list[0];
    for (uint32_t i = 0; i < n && i < 47u; i++) {
        uint8_t *e = (uint8_t *)(list + 1) + i * 12u;
        uint16_t pid = *(uint16_t *)e;
        for (unsigned k = 0; k < 4u; k++) {
            if (pid == env1_ids[k]) {
                *(uint16_t *)e = env2_ids[k];
                *(int32_t *)(e + 8) = fw_setting(cell, env2_ids[k]);
                break;
            }
        }
    }
}

int env2_ui_msg_b2(struct env2_state *s, uint8_t *view, const uint16_t *msg)
{
    if (!s->ui_eligible)
        return 0;
    /* Guard: while Env 2 is active, never let a knob edit (0x6e from grid or 0x3c/0x3d from list) touch Env 1 */
    if (s->ui_env2 && msg[0] == MSG_EDIT) {
        uint32_t *m32 = (uint32_t *)msg;
        for (unsigned k = 0; k < 4u; k++) {
            if (m32[3] == env1_ids[k]) {
                m32[3] = env2_ids[k];
                break;
            }
        }
        return 0;
    }
    if (s->ui_env2 && (msg[0] == 0x3cu || msg[0] == 0x3du)) {
        uint32_t *m32 = (uint32_t *)msg;
        for (unsigned k = 0; k < 4u; k++) {
            if (m32[4] == env1_ids[k]) {
                m32[4] = env2_ids[k];
                break;
            }
        }
        return 0;
    }
    unsigned id = msg[6];
    if ((unsigned)(msg[0] - 1u) > 1u || id < ID_MORE || id > ID_ENV1)
        return 0;
    if (msg[0] == 2u) {
        uint16_t ref_id = *(const uint16_t *)(view + VIEW_CELL);
        unsigned p = (unsigned)(((ref_id >> 4) & 3u) * 4u + (ref_id & 3u)) & 15u;
        const void *store = (const void *)(APP_PADS + (p >> 2) * 0xf0u + (p & 3u) * 0x30u);
        if (id == ID_MORE) {
            s->ui_open = !s->ui_open;
            if (!s->ui_open && s->ui_env2) {
                s->ui_env2 = 0;
                fw_pad_refresh(view);
            }
            apply_layout(s, view, 1);
        } else if (id == ID_SYNC) {
            int cur = fw_setting(store, P_ENV2_SYNC) != 0;
            post_pad_param(view, (void *)store, ref_id, P_ENV2_SYNC, !cur);
            bind_adsr_knobs(s, view, store);
        } else if (id == ID_LOOP) {
            int cur = fw_setting(store, P_ENV2_LOOP) != 0;
            post_pad_param(view, (void *)store, ref_id, P_ENV2_LOOP, !cur);
        } else if (id == ID_ENV2) {
            s->ui_env2 = 1;
            fw_pad_refresh(view);
            bind_adsr_knobs(s, view, store);
        } else if (id == ID_ENV1) {
            s->ui_env2 = 0;
            fw_pad_refresh(view);
            bind_adsr_knobs(s, view, store);
        }
    }
    return 1;
}
