/*
 * Env 2 PadView UI (Bank 2):
 * - '...' button in PadView header (226, 182, 46, 38), shown on Sample / Granular / Multi-sample Page 0.
 * - Option B strip (y = 156..182, 4 x 80 x 26): Sync | Loop | Env 2 | Env 1; knobs resized to (0, 40, 320, 116).
 */
#include "env2.h"
#include "lxr_engine.h"
#include "lxr_fx.h"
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
typedef void (*list_clear_fn)(void *list);
typedef void (*list_add_fn)(void *list, unsigned param, int val);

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
#define fw_list_clear ((list_clear_fn)FN(0x080a4fc2))
#define fw_list_add   ((list_add_fn)FN(0x080a5038))

#define APP_PADS      (0x24020088u + 0x1840u)
#define VIEW_NAME     0xad0u
#define VIEW_KNOBS    0xa5e8u
#define VIEW_CELL     0xd814u
#define VIEW_PAGE     0xf6ccu
#define VIEW_LIST_HID 0xd80u       /* 1 = list widget hidden (knob grid visible) */
#define VIEW_KNOB_HID 0xa618u      /* 1 = knob grid hidden (list widget visible) */
#define VIEW_TAB1     0x10598u     /* bar 1 tab 1 (Pos / LFO on LXR) */
#define VIEW_TAB2     0x10638u     /* bar 1 tab 2 (LFO / FX on LXR) */
#define VIEW_TAB3     0x106d8u     /* bar 1 tab 3 (FX / LXR on LXR) */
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

#define P_LFO_BEAT  0xcu
#define P_LFO_TRIG  0xdu
#define P_LFO2_BASE 0x1a9u
#define P_LFO3_BASE 0x1adu
#define P_INS       0x1b6u
#define P_INS_PH    0x1b7u
#define P_INS_FL    0x1b8u
#define P_INS_RATE  0x1b9u
#define P_INS_GATE  0x1c2u
#define P_INS_TR    0x170u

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

static struct lxr_state *lxr_of(uint8_t *mem)
{
    uint32_t p = *dyn_slot_ptr(mem, DYN_LXR);
    return (p >= 0xc0000000u && p < 0xc4000000u) ? (struct lxr_state *)p : 0;
}

static void apply_layout(struct env2_state *s, uint8_t *view, int eligible)
{
    int has_more = (eligible == 1 || eligible == 2 || eligible == 4);
    int32_t name_r[4]  = {87, 182, has_more ? 138 : 185, 38};
    int32_t knobs_r[4] = {0, 40, 320, (has_more && s->ui_open) ? 116 : 140};
    fw_set_rect(view + VIEW_NAME, name_r);
    fw_set_hidden(s->btns[0], !has_more);
    fw_set_lit(s->btns[0], has_more && s->ui_open);
    if (eligible == 1) {
        static const char *const l[4] = {"Sync", "Loop", "Env 2", "Env 1"};
        for (unsigned i = 0; i < 4; i++)
            fw_set_text(s->btns[1 + i], l[i]);
    } else if (eligible == 2) {
        static const char *const l[4] = {"Beat", "Trig", "LFO 2", "LFO 3"};
        for (unsigned i = 0; i < 4; i++)
            fw_set_text(s->btns[1 + i], l[i]);
    } else if (eligible == 4) {
        static const char *const l[4] = {"Model", "Reset", "Page 1", "Page 2"};
        for (unsigned i = 0; i < 4; i++)
            fw_set_text(s->btns[1 + i], l[i]);
    }
    for (unsigned i = 1; i < 5; i++)
        fw_set_hidden(s->btns[i], !(has_more && s->ui_open));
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
    uint8_t *mem = (uint8_t *)s - ENV2_OFFSET;
    int is_lxr = is_pad && DYN_LXR_VOICE(mem)[p] != 0u;

    /* Update bar 1 tab labels when switching between LXR (Main|LFO|FX|LXR|Conf) and stock (Main|Pos|LFO|FX|Conf).
     * Also re-assert "LXR" if stock's lfo_tabs overwrote VIEW_TAB3 back to "FX". */
    if (is_pad && ((uint8_t)is_lxr != s->ui_lxr_on || (is_lxr && view[VIEW_TAB3 + 0x65u] != 'L'))) {
        int changed = ((uint8_t)is_lxr != s->ui_lxr_on);
        s->ui_lxr_on = (uint8_t)is_lxr;
        if (is_lxr) {
            fw_set_text(view + VIEW_TAB1, "LFO");
            fw_set_text(view + VIEW_TAB2, "FX");
            fw_set_text(view + VIEW_TAB3, "LXR");
        } else {
            fw_set_text(view + VIEW_TAB1, "Pos");
            fw_set_text(view + VIEW_TAB2, "LFO");
            fw_set_text(view + VIEW_TAB3, mode == 3 ? (const char *)0x080cf748 : "FX");
        }
        if (changed)
            fw_pad_refresh(view);
    }

    /* On LXR pads, Page 1 is LFO (8-knob grid, not stock's Pos list) */
    if (is_lxr && page == 1) {
        view[VIEW_LIST_HID] = 1;
        view[VIEW_KNOB_HID] = 0;
    }

    /* 1 = Env2 (p0), 2 = LFO (p2, or p1 on LXR), 3 = FX (p3, or p2 on LXR), 4 = LXR (p3 on LXR) */
    int eligible = 0;
    if (is_pad) {
        if (page == 0 && (mode == 0 || mode == 3 || mode == 4))
            eligible = 1;
        else if (is_lxr) {
            if (page == 1)      eligible = 2;
            else if (page == 2) eligible = 3;
            else if (page == 3) eligible = 4;
        } else {
            if (page == 2 && mode != 3)      eligible = 2;
            else if (page == 3 && mode != 3) eligible = 3;
        }
    }

    if (eligible != (int)s->ui_eligible || p != s->ui_pad) {
        if (eligible != 1)
            s->ui_env2 = 0;
        if (eligible != 1 && eligible != 2 && eligible != 4)
            s->ui_open = 0;
        s->ui_eligible = (uint8_t)eligible;
        s->ui_pad = (uint8_t)p;
        if (eligible == 3)
            s->ui_ins_type = (uint8_t)fw_setting(store, P_INS);
        apply_layout(s, view, eligible);
        if (eligible == 1)
            bind_adsr_knobs(s, view, store);
    }

    if (eligible == 1 && s->ui_open) {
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
    } else if (eligible == 2) {
        /* Hide slot 3 (bottom-right of LFO 1 2x2) */
        fw_set_hidden(view + VIEW_KNOBS + KNOB_BASE + 3u * KNOB_STRIDE, 1);
        if (s->ui_open) {
            fw_set_lit(s->btns[1], fw_setting(store, P_LFO_BEAT) != 0);
            fw_set_lit(s->btns[2], fw_setting(store, P_LFO_TRIG) != 0);
            fw_set_lit(s->btns[3], !s->ui_lfo3);
            fw_set_lit(s->btns[4], s->ui_lfo3);
        }
    } else if (eligible == 3) {
        uint8_t cur_ins = (uint8_t)fw_setting(store, P_INS);
        if (cur_ins != s->ui_ins_type) {
            s->ui_ins_type = cur_ins;
            fw_pad_refresh(view);
        }
    } else if (eligible == 4) {
        typedef int  (*lxr_mod_read_fn)(uint8_t *app, const void *cref, uint16_t param, int slot, void *out);
        typedef void (*lxr_cubes_set_fn)(uint8_t *cubes, const uint16_t *slots);
        static const char *const mnames[6] = {"Drum 1", "Drum 2", "Drum 3", "Snare", "Cymbal", "HiHat"};
        struct { int32_t amt; uint16_t src, dst; int16_t slot, pad; } rec;
        uint32_t cref[2] = { 0, ref };
        uint8_t *knobs = view + VIEW_KNOBS;
        for (unsigned k = 0; k < 8u; k++) {
            uint8_t *knob = knobs + KNOB_BASE + k * KNOB_STRIDE;
            if (knob[0x30u])
                continue;
            uint16_t pid = *(const uint16_t *)(knob + 0x94u);
            if (pid != P_LXR_PWM && pid != P_LXR_FM_AMT && pid != P_LXR_FM_FRQ && pid != P_LXR_DRIVE)
                continue;
            uint8_t *cubes = knobs + 0x2a80u + k * 0xdcu;
            uint16_t slots[3] = { 0, 0, 0 };
            for (unsigned sl = 0; sl < 3u; sl++) {
                rec.src = 0;
                if (((lxr_mod_read_fn)FN(0x0809a518u))((uint8_t *)0x24020088u, cref, pid, (int)sl, &rec))
                    slots[sl] = rec.src;
            }
            ((lxr_cubes_set_fn)FN(0x080b7d78u))(cubes, slots);
            fw_set_hidden(cubes, 0);
        }
        if (s->ui_open) {
            unsigned mv = DYN_LXR_VOICE(mem)[p];
            fw_set_text(s->btns[1], (mv >= 1u && mv <= 6u) ? mnames[mv - 1u] : "Model");
            fw_set_lit(s->btns[1], 0);
            fw_set_lit(s->btns[2], 0);
            fw_set_lit(s->btns[3], !s->ui_lxr_p2);
            fw_set_lit(s->btns[4], s->ui_lxr_p2);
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

/* Called from chop_pages_b2 (0x080b8956):
 * - Page 0: when Env 2 is active, replace Env 1's four ADSR entries.
 * - Page 2 (LFO, non-Granular): LFO 1 (Waveform, Rate, Depth + hidden slot 3) + LFO 2 or LFO 3.
 * - Page 3 (FX, non-Granular): Insert FX knobs for the pad's active Insert type. */
static int cell_pad_q(const void *cell)
{
    uint32_t a = (uint32_t)cell;
    if (a < APP_PADS || a >= APP_PADS + 4u * 0xf0u)
        return -1;
    uint32_t off = a - APP_PADS;
    unsigned row = off / 0xf0u, rem = off % 0xf0u;
    if (rem % 0x30u != 0u || rem / 0x30u >= 4u)
        return -1;
    return (int)(row * 4u + rem / 0x30u);
}

void env2_pages_b2(uint8_t *mem, const void *cell, uint32_t *list, int page)
{
    if (!mem || !cell)
        return;
    struct env2_state *s = (struct env2_state *)(mem + ENV2_OFFSET);
    struct lxr_state *lst = lxr_of(mem);
    int q = cell_pad_q(cell);
    int is_lxr = (q >= 0 && q < 16 && DYN_LXR_VOICE(mem)[q] != 0u);
    int eff_page = page;
    if (is_lxr) {
        if (page == 1)      eff_page = 2;  /* LFO tab */
        else if (page == 2) eff_page = 3;  /* FX tab */
        else if (page == 3) eff_page = 4;  /* LXR tab */
        else if (page == 4) eff_page = 5;  /* Conf tab (hide Poly Mode 0xa0) */
    }
    if (eff_page == 0) {
        if (s->magic != ENV2_MAGIC || !s->ui_env2 || s->ui_eligible != 1)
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
    } else if (eff_page == 2 && fw_setting(cell, P_MODE) != 3) {
        unsigned base = (s->magic == ENV2_MAGIC && s->ui_lfo3) ? P_LFO3_BASE : P_LFO2_BASE;
        unsigned rate_id = fw_setting(cell, P_LFO_BEAT) ? 0xau : 0x9u;
        fw_list_clear(list);
        fw_list_add(list, 0x8u, fw_setting(cell, 0x8u));
        fw_list_add(list, rate_id, fw_setting(cell, rate_id));
        fw_list_add(list, 0xbu, fw_setting(cell, 0xbu));
        fw_list_add(list, 0x8u, fw_setting(cell, 0x8u)); /* placeholder slot 3, hidden in tick */
        for (unsigned k = 0; k < 4u; k++)
            fw_list_add(list, base + k, fw_setting(cell, base + k));
    } else if (eff_page == 3 && fw_setting(cell, P_MODE) != 3) {
        int type = fw_setting(cell, P_INS);
        fw_list_clear(list);
        fw_list_add(list, P_INS, type);
        if (type == 1 || type == 2) {
            unsigned model = (type == 1) ? P_INS_PH : P_INS_FL;
            fw_list_add(list, model, fw_setting(cell, model));
            for (unsigned k = 0; k < 6u; k++)
                fw_list_add(list, P_INS_RATE + k, fw_setting(cell, P_INS_RATE + k));
        } else if (type == 3) {
            for (unsigned k = 0; k < 5u; k++)
                fw_list_add(list, P_INS_GATE + k, fw_setting(cell, P_INS_GATE + k));
        } else if (type == 4) {
            for (unsigned k = 0; k < 7u; k++)
                fw_list_add(list, P_INS_TR + k, fw_setting(cell, P_INS_TR + k));
        } else if (type == 5) {
            for (unsigned k = 0; k < 5u; k++)
                fw_list_add(list, P_INS_LD_MODEL + k, fw_setting(cell, P_INS_LD_MODEL + k));
            fw_list_add(list, P_INS_RATE + 5u, fw_setting(cell, P_INS_RATE + 5u));
        } else if (type == 6) {
            fw_list_add(list, P_INS_RM_WAVE, fw_setting(cell, P_INS_RM_WAVE));
            fw_list_add(list, P_INS_RM_FREQ, fw_setting(cell, P_INS_RM_FREQ));
            fw_list_add(list, P_INS_RATE + 5u, fw_setting(cell, P_INS_RATE + 5u));
        }
    } else if (eff_page == 4 && is_lxr) {
        static const uint16_t drum_p1[7] = {
            P_LXR_WAVE, P_LXR_COARSE, P_LXR_PWM, P_LXR_FM_AMT,
            P_LXR_FM_FRQ, P_LXR_FM_WAV, P_LXR_MOD
        };
        static const uint16_t drum_p2[6] = {
            P_LXR_P_AMT, P_LXR_P_DEC, P_LXR_CLICK, P_LXR_CLK_NUM,
            P_LXR_SNAP, P_LXR_DRIVE
        };
        static const uint16_t snare_p1[6] = {
            P_LXR_WAVE, P_LXR_COARSE, P_LXR_PWM, P_LXR_NOI_FRQ,
            P_LXR_OSC_NOI, P_LXR_RPT
        };
        static const uint16_t snare_p2[6] = {
            P_LXR_P_AMT, P_LXR_P_DEC, P_LXR_CLICK, P_LXR_CLK_NUM,
            P_LXR_SNAP, P_LXR_DRIVE
        };
        static const uint16_t cym_p1[8] = {
            P_LXR_WAVE, P_LXR_COARSE, P_LXR_PWM, P_LXR_FM_AMT,
            P_LXR_FM_FRQ, P_LXR_FM_WAV, P_LXR_MOD, P_LXR_FM2_FRQ
        };
        static const uint16_t cym_p2[6] = {
            P_LXR_FM2_WAV, P_LXR_RPT, P_LXR_CLICK, P_LXR_CLK_NUM,
            P_LXR_SNAP, P_LXR_DRIVE
        };
        static const uint16_t hh_p2[5] = {
            P_LXR_FM2_WAV, P_LXR_CLICK, P_LXR_CLK_NUM, P_LXR_SNAP,
            P_LXR_DRIVE
        };
        unsigned v = DYN_LXR_VOICE(mem)[q];
        int p2 = (s->magic == ENV2_MAGIC && s->ui_lxr_p2);
        const uint16_t *ids;
        unsigned cnt;
        if (v == 4u) {
            ids = p2 ? snare_p2 : snare_p1;
            cnt = 6u;
        } else if (v == 5u) {
            ids = p2 ? cym_p2 : cym_p1;
            cnt = p2 ? 6u : 8u;
        } else if (v == 6u) {
            ids = p2 ? hh_p2 : cym_p1;
            cnt = p2 ? 5u : 8u;
        } else {
            ids = p2 ? drum_p2 : drum_p1;
            cnt = p2 ? 6u : 7u;
        }
        fw_list_clear(list);
        for (unsigned k = 0; k < cnt; k++)
            fw_list_add(list, ids[k], lxr_get_param_b2(mem, lst, (unsigned)q, ids[k]));
    } else if (eff_page == 5 && is_lxr) {
        /* Hide Poly Mode (0xa0) on Conf tab for LXR pads (always Mono, same as Granular) */
        uint32_t n = list[0], w = 0;
        for (uint32_t i = 0; i < n && i < 47u; i++) {
            uint8_t *src = (uint8_t *)(list + 1) + i * 12u;
            if (*(uint16_t *)src == 0xa0u)
                continue;
            if (w != i) {
                uint8_t *dst = (uint8_t *)(list + 1) + w * 12u;
                for (unsigned b = 0; b < 12u; b++)
                    dst[b] = src[b];
            }
            w++;
        }
        list[0] = w;
    }
}

int env2_ui_msg_b2(struct env2_state *s, uint8_t *view, const uint16_t *msg)
{
    /* On LXR Page 1 (LFO tab), block stock PadView::msg's 0x14e -> sync_vis (0x080b8898),
     * which otherwise hides the knob grid (0xa618=1) and shows the Pos list (0xd80=0) on every knob touch/turn! */
    if (msg[0] == 0x14eu && *(const int32_t *)(view + VIEW_PAGE) == 1) {
        uint16_t ref_id = *(const uint16_t *)(view + VIEW_CELL);
        unsigned row = (ref_id >> 4) & 0xfu, col = ref_id & 0xfu;
        uint8_t *mem = (uint8_t *)s - ENV2_OFFSET;
        if ((ref_id >> 8) == 0u && row < 4u && col < 4u && DYN_LXR_VOICE(mem)[row * 4u + col] != 0u) {
            view[VIEW_LIST_HID] = 1;
            view[VIEW_KNOB_HID] = 0;
            uint16_t pid = ((uint16_t (*)(uint8_t *))FN(0x080a82acu))(view + VIEW_KNOBS);
            uint32_t can = (pid == 0x09u || pid == 0x0au || pid == 0x0bu || pid == 0x1aau || pid == 0x1aeu) ? 1u : 0u;
            uint32_t m[6] = { 0x152u, 0x080cfba4u, ref_id, can, 0u, 0u };
            fw_post(view, m);
            return 1;
        }
    }
    if (s->ui_eligible != 1 && s->ui_eligible != 2 && s->ui_eligible != 4)
        return 0;
    /* Guard: while Env 2 is active, never let a knob edit (0x6e from grid or 0x3c/0x3d from list) touch Env 1 */
    if (s->ui_eligible == 1 && s->ui_env2 && msg[0] == MSG_EDIT) {
        uint32_t *m32 = (uint32_t *)msg;
        for (unsigned k = 0; k < 4u; k++) {
            if (m32[3] == env1_ids[k]) {
                m32[3] = env2_ids[k];
                break;
            }
        }
        return 0;
    }
    if (s->ui_eligible == 1 && s->ui_env2 && (msg[0] == 0x3cu || msg[0] == 0x3du)) {
        uint32_t *m32 = (uint32_t *)msg;
        for (unsigned k = 0; k < 4u; k++) {
            if (m32[4] == env1_ids[k]) {
                m32[4] = env2_ids[k];
                break;
            }
        }
        return 0;
    }
    if (s->ui_eligible == 4 && (msg[0] == MSG_EDIT || msg[0] == 0x3cu || msg[0] == 0x3du)) {
        const uint32_t *m32 = (const uint32_t *)msg;
        unsigned pid = (msg[0] == MSG_EDIT) ? m32[3] : m32[4];
        int val = (int)((msg[0] == MSG_EDIT) ? m32[4] : m32[3]);
        if (pid == P_LXR_VOICE || lxr_param_idx(pid) >= 0) {
            uint8_t *mem = (uint8_t *)s - ENV2_OFFSET;
            uint16_t ref_id = *(const uint16_t *)(view + VIEW_CELL);
            unsigned p = (unsigned)(((ref_id >> 4) & 3u) * 4u + (ref_id & 3u)) & 15u;
            lxr_set_param_b2(mem, lxr_of(mem), p, pid, val);
            return 1;
        }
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
            if (s->ui_eligible == 1 && !s->ui_open && s->ui_env2) {
                s->ui_env2 = 0;
                fw_pad_refresh(view);
            }
            apply_layout(s, view, s->ui_eligible);
        } else if (s->ui_eligible == 1) {
            if (id == ID_SYNC) {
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
        } else if (s->ui_eligible == 2) {
            if (id == ID_SYNC) {          /* Beat */
                int cur = fw_setting(store, P_LFO_BEAT) != 0;
                post_pad_param(view, (void *)store, ref_id, P_LFO_BEAT, !cur);
                fw_pad_refresh(view);
                if (*(const int32_t *)(view + VIEW_PAGE) == 1) {
                    view[VIEW_LIST_HID] = 1;
                    view[VIEW_KNOB_HID] = 0;
                }
                apply_layout(s, view, 2);
            } else if (id == ID_LOOP) {   /* Trig */
                int cur = fw_setting(store, P_LFO_TRIG) != 0;
                post_pad_param(view, (void *)store, ref_id, P_LFO_TRIG, !cur);
            } else if (id == ID_ENV2) {   /* LFO 2 */
                s->ui_lfo3 = 0;
                fw_pad_refresh(view);
                if (*(const int32_t *)(view + VIEW_PAGE) == 1) {
                    view[VIEW_LIST_HID] = 1;
                    view[VIEW_KNOB_HID] = 0;
                }
                apply_layout(s, view, 2);
            } else if (id == ID_ENV1) {   /* LFO 3 */
                s->ui_lfo3 = 1;
                fw_pad_refresh(view);
                if (*(const int32_t *)(view + VIEW_PAGE) == 1) {
                    view[VIEW_LIST_HID] = 1;
                    view[VIEW_KNOB_HID] = 0;
                }
                apply_layout(s, view, 2);
            }
        } else if (s->ui_eligible == 4) {
            uint8_t *mem = (uint8_t *)s - ENV2_OFFSET;
            struct lxr_state *lst = lxr_of(mem);
            if (id == ID_SYNC) {          /* Model cycle 1..6 */
                int v = lxr_get_param_b2(mem, lst, p, P_LXR_VOICE);
                v = (v >= LXR_NUM_VOICES) ? 1 : (v + 1);
                lxr_set_param_b2(mem, lst, p, P_LXR_VOICE, v);
                fw_pad_refresh(view);
                apply_layout(s, view, 4);
            } else if (id == ID_LOOP) {   /* Reset pad LXR params */
                lxr_reset_pad_b2(lst, p);
                fw_pad_refresh(view);
                apply_layout(s, view, 4);
            } else if (id == ID_ENV2) {   /* Page 1 */
                s->ui_lxr_p2 = 0;
                fw_pad_refresh(view);
                apply_layout(s, view, 4);
            } else if (id == ID_ENV1) {   /* Page 2 */
                s->ui_lxr_p2 = 1;
                fw_pad_refresh(view);
                apply_layout(s, view, 4);
            }
        }
    }
    return 1;
}
