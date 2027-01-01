/*
 * Env 2 PadView UI (Bank 2):
 * - '...' button in PadView header (226, 182, 46, 38), shown on Sample / Granular / Multi-sample Page 0.
 * - Option B strip (y = 156..182, 4 x 80 x 26): Sync | Loop | Env 2 | Env 1; knobs resized to (0, 40, 320, 116).
 */
#include "env2.h"
#include "lxr_engine.h"
#include "goat.h"
#include "lotar.h"
#include "instr.h"
#include "lxr_fx.h"
#include "synkit.h"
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
#define fw_ticks      ((uint32_t (*)(void))FN(0x08088d20u))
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
#define VIEW_BAR1     0xfa48u      /* tab bar 1, the one lfo_tabs always shows */
#define VIEW_TAB(i)   (0x104f8u + (i) * 0xa0u)   /* bar 1's buttons: Main Pos LFO FX Conf; 5 is built by stock, never used */
#define TAB_MAIN      0u
#define TAB_POS       1u
#define TAB_FX        3u
#define TAB_LXR       5u
#define TABS          6u
#define ID_TAB0       0x12fu       /* stock's tab ids 0x12f..0x133 (pages 0..4); PadView::msg turns them into 0x12e */
#define ID_TAB_FX     (ID_TAB0 + TAB_FX)
#define ID_TAB_LXR    (ID_TAB0 + TAB_LXR)
#define MSG_PAGE      0x12eu
#define BTN_ID        0x14u
#define KNOB_BASE     0x40u
#define KNOB_STRIDE   0x3d0u
#define KNOB_TEXT     0xa0u
#define KNOB_NAME     0x1f8u
#define TEXT_CHARS    0x31u
#define P_MODE        0x8bu
#define MSG_EDIT      0x6eu

/* Button IDs for PadView message handling */
#define ID_MORE       0x7f0u
#define ID_SYNC       0x7f1u
#define ID_LOOP       0x7f2u
#define ID_ENV2       0x7f3u
#define ID_ENV1       0x7f4u
#define ID_PITCH      0x7f6u       /* GOAT/Lotar's sixth page */
#define ID_PULSE      0x7f5u       /* GOAT's Exc page: the pulse's file (instr.h `load`) */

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

/* A GOAT pad's knobs: Main's seven and the GOAT tab's eight. Stock's grid needs a number for each: the LXR's 0 .. 1000 ones, which this
 * pad does not use, stand in; name, value and what a turn does are goat.c's. */
static const uint16_t goat_ids[8] = {P_LXR_P_DEC, P_LXR_CLICK, P_LXR_SNAP, P_LXR_MOD, P_LXR_DECIM, P_LXR_OSC_NOI, P_LXR_P_SLP, P_LXR_FLT_DRV};
static const uint8_t goat_main[8] = {8, 2, 0, 1, 5, 6, 3, 4};    /* LEVEL LPG TUNE DECAY, then MIX FOLD SYMMETRY SIZE STRINGS; 8 = the pad's own */
static const uint16_t goat_filter[2] = {0xc8u, 0x11u};           /* the pad's FILTER and RES: the last two of the Tone page */

static int goat_idx(unsigned pid)
{
    for (int i = 0; i < 8; i++)
        if (goat_ids[i] == pid)
            return i;
    return -1;
}

static void text_if_new(uint8_t *t, const char *s)
{
    const char *now = (const char *)t + TEXT_CHARS;
    unsigned i = 0;
    while (s[i] && now[i] == s[i])
        i++;
    if (s[i] != now[i])
        fw_text_set(t, s);
}

/* the little squares of a knob's three modulation slots */
static void knob_cubes(uint8_t *view, unsigned k, uint16_t ref, unsigned pid)
{
    typedef int  (*mod_read_fn)(uint8_t *app, const void *cref, uint16_t param, int slot, void *out);
    typedef void (*cubes_set_fn)(uint8_t *cubes, const uint16_t *slots);
    struct { int32_t amt; uint16_t src, dst; int16_t slot, pad; } rec;
    uint32_t cref[2] = { 0, ref };
    uint8_t *cubes = view + VIEW_KNOBS + 0x2a80u + k * 0xdcu;
    uint16_t slots[3] = { 0, 0, 0 };
    for (unsigned sl = 0; sl < 3u; sl++) {
        rec.src = 0;
        if (((mod_read_fn)FN(0x0809a518u))((uint8_t *)0x24020088u, cref, (uint16_t)pid, (int)sl, &rec))
            slots[sl] = rec.src;
    }
    ((cubes_set_fn)FN(0x080b7d78u))(cubes, slots);
    fw_set_hidden(cubes, 0);
}

int lotar_sel(uint8_t *mem, const uint8_t *view, unsigned pid, unsigned *target)
{
    const struct env2_state *s = (const struct env2_state *)(mem + ENV2_OFFSET);
    int page = *(const int32_t *)(view + VIEW_PAGE), i = goat_idx(pid);
    if (s->magic == ENV2_MAGIC && s->ui_lxr_on == 3u && page != 0 && s->ui_eligible == 4u && (pid == goat_filter[0] || pid == goat_filter[1])) {
        *target = pid;
        return 1;
    }
    if (s->magic != ENV2_MAGIC || s->ui_lxr_on != 3u || i < 0 || (page && s->ui_eligible != 4u))
        return 0;
    const struct in_state *in = in_get(mem);
    unsigned lp = page ? in->lotar_page : LOTAR_MAIN;
    *target = lotar_target(lp, (unsigned)i);
    return 1;
}

static void lotar_knobs(uint8_t *mem, unsigned q, uint8_t *view, unsigned page)
{
    const struct lotar_patch *p = lotar_patch_of(mem, q);
    char t[16];
    for (unsigned k = 0; k < 8u; k++) {
        uint8_t *knob = view + VIEW_KNOBS + KNOB_BASE + k * KNOB_STRIDE;
        unsigned pid0 = *(const uint16_t *)(knob + 0x94u);
        int i = goat_idx(pid0);
        if (page == LOTAR_COL && !knob[0x30u] && (pid0 == goat_filter[0] || pid0 == goat_filter[1])) {
            knob_cubes(view, k, *(const uint16_t *)(view + VIEW_CELL), pid0);
            continue;
        }
        if (knob[0x30u] || i < 0 || !lotar_knob_name_p(p, page, (unsigned)i))
            continue;
        text_if_new(knob + KNOB_NAME, lotar_knob_name_p(p, page, (unsigned)i));
        lotar_knob_text(p, page, (unsigned)i, t, sizeof t);
        text_if_new(knob + KNOB_TEXT, t);
        unsigned pid = lotar_target(page, (unsigned)i);
        if (pid)
            knob_cubes(view, k, *(const uint16_t *)(view + VIEW_CELL), pid);
    }
}

/* padmod2.c, INFO: is the selected knob one of a GOAT pad's drum? Then *target = its number in the slots (goat.h), 0 = none */
int goat_sel(uint8_t *mem, const uint8_t *view, unsigned pid, unsigned *target)
{
    const struct env2_state *s = (const struct env2_state *)(mem + ENV2_OFFSET);
    int page = *(const int32_t *)(view + VIEW_PAGE), i = goat_idx(pid);
    if (s->magic == ENV2_MAGIC && s->ui_lxr_on == 2u && page != 0 && s->ui_eligible == 4u && (pid == goat_filter[0] || pid == goat_filter[1])) {
        *target = pid;
        return 1;
    }
    if (s->magic != ENV2_MAGIC || s->ui_lxr_on != 2u || i < 0 || (page != 0 && s->ui_eligible != 4u))
        return 0;
    *target = goat_target(page ? in_get(mem)->goat_page : GOAT_MAIN, (unsigned)i);
    return 1;
}

static void goat_knobs(uint8_t *mem, unsigned q, uint8_t *view, unsigned page)
{
    const struct goat_patch *p = in_drum(mem, q);
    for (unsigned k = 0; k < 8u; k++) {
        uint8_t *knob = view + VIEW_KNOBS + KNOB_BASE + k * KNOB_STRIDE;
        int i = goat_idx(*(const uint16_t *)(knob + 0x94u));
        char t[12];
        uint16_t pid0 = *(const uint16_t *)(knob + 0x94u);
        if (page == GOAT_TONE && !knob[0x30u] && (pid0 == goat_filter[0] || pid0 == goat_filter[1]))
            knob_cubes(view, k, *(const uint16_t *)(view + VIEW_CELL), pid0);
        if (knob[0x30u] || i < 0 || !goat_knob_name(page, (unsigned)i))
            continue;
        text_if_new(knob + KNOB_NAME, goat_knob_name(page, (unsigned)i));
        goat_knob_text(p, page, (unsigned)i, in_get(mem)->goat_stroke, t, sizeof t);
        text_if_new(knob + KNOB_TEXT, t);
        unsigned pid = goat_target(page, (unsigned)i);
        if (pid)
            knob_cubes(view, k, *(const uint16_t *)(view + VIEW_CELL), pid);
    }
}

/* The Exc page: the pad's name makes room for the stroke's pulse file. 15 letters fit: a longer name keeps its start and its end
 * ("Darbuka dry slap" and "... dum" differ there). */
static void pulse_button(uint8_t *mem, unsigned q, uint8_t *view, int on)
{
    static const char *const says[] = {"Name too long", "Busy", "No drum yet", "WAV files only"};
    struct in_state *in = in_get(mem);
    if (!on) {
        if (in->load_on == 2u) {
            in->load_on = 1;
            fw_set_hidden(in->load, 1);
            fw_set_hidden(view + VIEW_NAME, 0);
        }
        return;
    }
    if (!in->load_on) {
        static const int32_t r[4] = {87, 182, 185, 38};
        fw_btn_ctor(in->load);
        *(int32_t *)(in->load + BTN_ID) = (int32_t)ID_PULSE;
        fw_add_child(view, in->load);
        fw_to_front(view, in->load);
        fw_set_rect(in->load, r);
    }
    if (in->load_on != 2u) {
        in->load_on = 2;
        fw_set_hidden(view + VIEW_NAME, 1);
        fw_set_hidden(in->load, 0);
    }
    const char *name = 0, *t = "Load pulse";
    int st = GF_FREE, is_smp = 0;
    if (DYN_LXR_VOICE(mem)[q] == LOTAR_MODEL) {
        const struct lotar_patch *lp = lotar_patch_of(mem, q);
        name = lp->sample;
        is_smp = lp->d.exc >= 4.5f;
        st = lotar_pulse_state(mem, q);
    } else {
        const struct goat_patch *p = in_drum(mem, q);
        unsigned k = in->goat_stroke & 3u;
        name = p->pulse[k];
        is_smp = p->s[k].xc >= 2.5f;
        st = goat_pulse_state(mem, q, k);
    }
    unsigned a = 0, n = 0;
    char b[16];
    if (in->load_until && (int32_t)(fw_ticks() - in->load_until) >= 0)
        in->load_until = 0;
    if (in->load_until) {
        unsigned si = in->load_say & 3u;
        t = (si == 2u && DYN_LXR_VOICE(mem)[q] == LOTAR_MODEL) ? "No Lotar yet" : says[si];
    } else if (is_smp && name && name[0]) {
        for (unsigned i = 0; name[i]; i++)
            if (name[i] == '\\' || name[i] == '/' || name[i] == ':')
                a = i + 1u;
        for (n = a; name[n]; n++)
            ;
        if (n >= a + 4u && name[n - 4u] == '.')
            n -= 4u;
        n -= a;
        for (unsigned i = 0; i < 15u; i++)
            b[i] = i >= n ? 0 : n <= 15u || i < 7u ? name[a + i] : i < 9u ? '.' : name[a + n - 15u + i];
        b[15] = 0;
        t = st == GF_BAD ? "Not found" : st == GF_FULL ? "No room" : b;
    }
    fw_set_text(in->load, t);
}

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
    uint8_t *six = in_get((uint8_t *)s - ENV2_OFFSET)->pitch;
    static const int32_t six_r[4] = {152, 156, 64, 26};
    fw_btn_ctor(six);
    *(int32_t *)(six + BTN_ID) = (int32_t)ID_PITCH;
    fw_set_text(six, "Pitch");
    fw_add_child(view, six);
    fw_to_front(view, six);
    fw_set_rect(six, six_r);
    fw_set_hidden(six, 1);
    uint8_t *t = view + VIEW_TAB(TAB_LXR);
    *(int32_t *)(t + BTN_ID) = (int32_t)ID_TAB_LXR;
    fw_set_text(t, "LXR");
    fw_add_child(view + VIEW_BAR1, t);
    fw_set_hidden(t, 1);
    s->ui_built = 1;
}

/* LXR pads: Main LFO FX Conf LXR (Pos does nothing for a synth voice: hidden). Stock treats pages 0, 2 and 3 as knob pages and 1 and 4 as lists (0x080b886c,
 * 0x080b8898, 0x080b91cc, 0x080b929a), so the tabs keep stock's pages and LXR shares page 3 with FX (ui_lxr_tab). */
static void tabs_layout(uint8_t *view, int is_lxr)
{
    int32_t x = 0;
    for (uint32_t i = 0; i < TABS; i++) {
        int off = i == (is_lxr ? TAB_POS : TAB_LXR);
        fw_set_hidden(view + VIEW_TAB(i), off);
        if (off)
            continue;
        int32_t r[4] = {x, 0, 63, 38};           /* five tabs either way, on stock's own places */
        fw_set_rect(view + VIEW_TAB(i), r);
        x += 64;
    }
}

static struct lxr_state *lxr_of(uint8_t *mem)
{
    uint32_t p = *dyn_slot_ptr(mem, DYN_LXR);
    return (p >= 0xc0000000u && p < 0xc4000000u) ? (struct lxr_state *)p : 0;
}

static void apply_layout(struct env2_state *s, uint8_t *view, int eligible)
{
    int goat = eligible == 4 && s->ui_lxr_on == 2u;    /* GOAT's six pages: always open, no "..." */
    int lotar = eligible == 4 && s->ui_lxr_on == 3u;   /* Lotar's six pages (exact GOAT layout): always open, no "..." */
    int six = goat || lotar;
    int has_more = (eligible == 1 || eligible == 2 || (eligible == 4 && !six)), open = six || (has_more && s->ui_open);
    static const int32_t more_r[4] = {226, 182, 46, 38};
    int32_t name_r[4]  = {87, 182, has_more ? 138 : 185, 38};
    int32_t knobs_r[4] = {0, 40, 320, open ? 116 : 140};
    fw_set_rect(view + VIEW_NAME, name_r);
    fw_set_hidden(s->btns[0], !has_more && !six);
    fw_set_rect(s->btns[0], more_r);
    fw_set_text(s->btns[0], six ? "Exc" : "...");
    fw_set_lit(s->btns[0], has_more && s->ui_open);
    uint8_t *mem = (uint8_t *)s - ENV2_OFFSET;
    int rack = eligible == 1 && kit_of(mem, s->ui_pad);   /* the drum rack: Choke in place of Sync and Loop */
    int32_t first_r[4] = {0, 156, rack ? 160 : 80, 26};
    fw_set_rect(s->btns[1], first_r);
    static const int16_t gx[5] = {0, 0, 52, 98, 216}, gw[5] = {0, 52, 46, 54, 50};      /* GOAT: Skin Str Tone, Pitch's own, Hit */
    for (unsigned i = 1; i < 5; i++) {
        int32_t four[4] = {80 * (int32_t)(i - 1u), 156, 80, 26};
        int32_t gfive[4] = {gx[i], 156, gw[i], 26};
        int32_t lfive[4] = {64 * (int32_t)(i - 1u), 156, 64, 26};
        if (goat)
            fw_set_rect(s->btns[i], gfive);
        else if (lotar)
            fw_set_rect(s->btns[i], lfive);
        else if (i > 1u)
            fw_set_rect(s->btns[i], four);
    }
    if (goat) {
        static const int32_t last_r[4] = {266, 156, 54, 26};
        static const int32_t six_r[4] = {152, 156, 64, 26};
        fw_set_rect(s->btns[0], last_r);
        fw_set_rect(in_get(mem)->pitch, six_r);
        fw_set_text(in_get(mem)->pitch, "Pitch");
    } else if (lotar) {
        static const int32_t llast_r[4] = {256, 156, 64, 26};
        fw_set_rect(s->btns[0], llast_r);
    }
    if (rack) {
        fw_set_text(s->btns[1], rack_choke_name(mem, s->ui_pad));
        fw_set_text(s->btns[3], "Env 2");
        fw_set_text(s->btns[4], "Env 1");
    } else if (eligible == 1) {
        static const char *const l[4] = {"Sync", "Loop", "Env 2", "Env 1"};
        for (unsigned i = 0; i < 4; i++)
            fw_set_text(s->btns[1 + i], l[i]);
    } else if (eligible == 2) {
        static const char *const l[4] = {"Beat", "Trig", "LFO 2", "LFO 3"};
        for (unsigned i = 0; i < 4; i++)
            fw_set_text(s->btns[1 + i], l[i]);
    } else if (goat) {
        static const char *const l[4] = {"Skin", "Str", "Tone", "Hit"};
        for (unsigned i = 0; i < 4; i++)
            fw_set_text(s->btns[1 + i], l[i]);
    } else if (lotar) {
        static const char *const l[4] = {"Body", "Col", "Strum", "Hnd"};
        for (unsigned i = 0; i < 4; i++)
            fw_set_text(s->btns[1 + i], l[i]);
    } else if (eligible == 4) {
        static const char *const l[4] = {"Model", "Reset", "Page 1", "Page 2"};
        for (unsigned i = 0; i < 4; i++)
            fw_set_text(s->btns[1 + i], l[i]);
    }
    for (unsigned i = 1; i < 5; i++)
        fw_set_hidden(s->btns[i], !open || (rack && i == 2u));
    fw_set_hidden(in_get(mem)->pitch, !goat);
    fw_knobs_rect(view + VIEW_KNOBS, knobs_r);
}

static void bind_adsr_knobs(struct env2_state *s, uint8_t *view, const void *store)
{
    const uint16_t *ids = s->ui_env2 ? env2_ids : env1_ids;
    uint8_t *mem = (uint8_t *)s - ENV2_OFFSET;
    int rack = kit_of(mem, s->ui_pad);
    int sync_on = !rack && s->ui_env2 && fw_setting(store, P_ENV2_SYNC);
    for (unsigned k = 0; k < 4; k++) {
        uint8_t *knob = view + VIEW_KNOBS + KNOB_BASE + (4u + k) * KNOB_STRIDE;
        int val = fw_setting(store, ids[k]);
        if (rack)
            rack_value(mem, s->ui_pad, ids[k], &val);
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
    int is_lxr = !is_pad || !DYN_LXR_VOICE(mem)[p] ? 0
               : DYN_LXR_VOICE(mem)[p] == GOAT_MODEL ? 2
               : DYN_LXR_VOICE(mem)[p] == LOTAR_MODEL ? 3 : 1;

    if (is_pad && (uint8_t)is_lxr != s->ui_lxr_on) {
        s->ui_lxr_on = (uint8_t)is_lxr;
        s->ui_eligible = 0;                      /* force apply_layout on same-pad model switch (LXR <-> GOAT <-> Lotar) */
        tabs_layout(view, is_lxr);
        fw_set_text(view + VIEW_TAB(TAB_LXR), is_lxr == 3 ? "LOTAR" : is_lxr == 2 ? "GOAT" : "LXR");
        fw_set_lit(view + VIEW_TAB(TAB_FX), page == 3);
        fw_pad_refresh(view);
    }
    if (is_lxr && page == (int)TAB_POS) {        /* any open (0x080b87b4) can ask for Pos, e.g. the page of the last pad: Main */
        page = (int)TAB_MAIN;
        *(int32_t *)(view + VIEW_PAGE) = page;
        fw_set_lit(view + VIEW_TAB(TAB_POS), 0);
        fw_set_lit(view + VIEW_TAB(TAB_MAIN), 1);
        fw_pad_refresh(view);
    }
    if (is_lxr) {                                /* stock lights the page's own tab: move it off FX (no redraw if unchanged) */
        fw_set_lit(view + VIEW_TAB(TAB_FX), page == 3 && !s->ui_lxr_tab);
        fw_set_lit(view + VIEW_TAB(TAB_LXR), page == 3 && s->ui_lxr_tab);
    }

    /* 1 = Env2 (p0), 2 = LFO (p2), 3 = FX (p3), 4 = the LXR tab (p3) */
    int eligible = 0;
    if (is_pad) {
        if (page == 0 && is_lxr != 2 && is_lxr != 3 && (mode == 0 || mode == 3 || mode == 4))
            eligible = 1;
        else if (page == 3 && is_lxr && s->ui_lxr_tab)
            eligible = 4;
        else if (page == 2 && mode != 3)
            eligible = 2;
        else if (page == 3 && mode != 3)
            eligible = 3;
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

    int rack = is_pad ? kit_of(mem, p) : KIT_NONE;
    if ((uint8_t)rack != s->ui_rack) {
        s->ui_rack = (uint8_t)rack;
        if (eligible >= 0)
            apply_layout(s, view, eligible);
        fw_pad_refresh(view);
    }
    rack_pad_tick(mem, p, view, rack && (page == 0 || eligible == 4));
    if (is_lxr == 2 && page == 0)
        goat_knobs(mem, p, view, GOAT_MAIN);
    if (is_lxr == 3 && page == 0)
        lotar_knobs(mem, p, view, LOTAR_MAIN);
    pulse_button(mem, p, view, eligible == 4 && ((is_lxr == 2 && in_get(mem)->goat_page == GOAT_EXC) || (is_lxr == 3 && in_get(mem)->lotar_page == LOTAR_EXC)));

    if (eligible == 1 && s->ui_open && rack) {
        fw_set_text(s->btns[1], rack_choke_name(mem, s->ui_pad));
        fw_set_lit(s->btns[1], 0);
        fw_set_lit(s->btns[3], s->ui_env2);
        fw_set_lit(s->btns[4], !s->ui_env2);
        if (s->ui_env2 && *(const uint16_t *)(view + VIEW_KNOBS + KNOB_BASE + 4u * KNOB_STRIDE + 0x94u) != P_ENV2_ATK)
            bind_adsr_knobs(s, view, store);
    } else if (eligible == 1 && s->ui_open) {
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
    } else if (eligible == 4 && is_lxr == 2) {
        for (unsigned i = 0; i < 5u; i++)
            fw_set_lit(s->btns[(1u + i) % 5u], in_get(mem)->goat_page == i);
        fw_set_lit(in_get(mem)->pitch, in_get(mem)->goat_page == GOAT_PITCH);
        goat_knobs(mem, p, view, in_get(mem)->goat_page);
    } else if (eligible == 4 && is_lxr == 3) {
        struct in_state *in = in_get(mem);
        if (in->lotar_page > LOTAR_EXC)
            in->lotar_page = LOTAR_BODY;
        for (unsigned i = 0; i < 5u; i++)
            fw_set_lit(s->btns[(1u + i) % 5u], in->lotar_page == i);
        lotar_knobs(mem, p, view, in->lotar_page);
    } else if (eligible == 4) {
        static const char *const mnames[8] = {"Drum 1", "Drum 2", "Drum 3", "Snare", "Cymbal", "HiHat", "GOAT", "Lotar"};
        uint8_t *knobs = view + VIEW_KNOBS;
        for (unsigned k = 0; k < 8u; k++) {
            uint8_t *knob = knobs + KNOB_BASE + k * KNOB_STRIDE;
            if (knob[0x30u])
                continue;
            uint16_t pid = *(const uint16_t *)(knob + 0x94u);
            if (pid != P_LXR_PWM && pid != P_LXR_FM_AMT && pid != P_LXR_FM_FRQ && pid != P_LXR_DRIVE)
                continue;
            knob_cubes(view, k, ref, pid);
        }
        if (s->ui_open) {
            unsigned mv = DYN_LXR_VOICE(mem)[p];
            fw_set_text(s->btns[1], (mv >= 1u && mv <= 8u) ? mnames[mv - 1u] : "Model");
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
 * - Page 3 (FX, non-Granular): Insert FX knobs for the pad's active Insert type.
 * - Page 3 on an LXR pad with the LXR tab open: the LXR knobs. */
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
    if (q >= 0 && (rack_is(mem, (unsigned)q) ? page <= 1 : page == 0 && kit_of(mem, (unsigned)q))) {
        rack_pages(mem, (unsigned)q, list, page, s->magic == ENV2_MAGIC && s->ui_env2 && s->ui_eligible == 1, cell);
        return;
    }
    if (is_lxr) {
        if (page == 3 && s->magic == ENV2_MAGIC && s->ui_lxr_tab)
            eff_page = 4;                  /* LXR tab */
        else if (page == 4)                /* Conf tab: Poly Mode 0xa0 is hidden for LXR, shown for GOAT & Lotar */
            eff_page = (DYN_LXR_VOICE(mem)[q] == GOAT_MODEL || DYN_LXR_VOICE(mem)[q] == LOTAR_MODEL) ? 6 : 5;
    }
    if (eff_page == 0 && is_lxr && DYN_LXR_VOICE(mem)[q] == LOTAR_MODEL) {
        const struct lotar_patch *lp = lotar_patch_of(mem, (unsigned)q);
        fw_list_clear(list);
        fw_list_add(list, 0x4u, fw_setting(cell, 0x4u));
        for (unsigned k = 0; k < 7u && lotar_knob_name(LOTAR_MAIN, k); k++)
            fw_list_add(list, goat_ids[k], lotar_knob_get(lp, LOTAR_MAIN, k));
    } else if (eff_page == 0 && is_lxr && DYN_LXR_VOICE(mem)[q] == GOAT_MODEL) {
        const struct goat_patch *gp = in_drum(mem, (unsigned)q);
        fw_list_clear(list);
        for (unsigned k = 0; k < sizeof goat_main; k++) {           /* GOAT has no envelope: LEVEL and seven of the drum's */
            unsigned i = goat_main[k];
            if (i == 8u)
                fw_list_add(list, 0x4u, fw_setting(cell, 0x4u));
            else
                fw_list_add(list, goat_ids[i], goat_knob_get(gp, GOAT_MAIN, i, 0));
        }
    } else if (eff_page == 0) {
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
            fw_list_add(list, P_INS_LD_MODEL, fw_setting(cell, P_INS_LD_MODEL));
            for (unsigned k = 0; k < 4u; k++)
                fw_list_add(list, P_INS_LD_DRIVE + k, fw_setting(cell, P_INS_LD_DRIVE + k));
            fw_list_add(list, P_INS_RATE + 5u, fw_setting(cell, P_INS_RATE + 5u));
        } else if (type == 6) {
            fw_list_add(list, P_INS_RM_WAVE, fw_setting(cell, P_INS_RM_WAVE));
            fw_list_add(list, P_INS_RM_FREQ, fw_setting(cell, P_INS_RM_FREQ));
            fw_list_add(list, P_INS_RATE + 5u, fw_setting(cell, P_INS_RATE + 5u));
        }
    } else if (eff_page == 4 && is_lxr) {
        static const uint16_t drum_p1[8] = {
            P_LXR_WAVE, P_LXR_COARSE, P_LXR_PWM, P_LXR_FM_AMT,
            P_LXR_FM_FRQ, P_LXR_FM_WAV, P_LXR_MOD, P_LXR_FLT
        };
        static const uint16_t drum_p2[8] = {
            P_LXR_P_AMT, P_LXR_P_DEC, P_LXR_P_SLP, P_LXR_CLICK,
            P_LXR_CLK_NUM, P_LXR_SNAP, P_LXR_DRIVE, P_LXR_FLT_DRV
        };
        static const uint16_t snare_p1[7] = {
            P_LXR_WAVE, P_LXR_COARSE, P_LXR_PWM, P_LXR_NOI_FRQ,
            P_LXR_OSC_NOI, P_LXR_RPT, P_LXR_FLT
        };
        static const uint16_t snare_p2[8] = {
            P_LXR_P_AMT, P_LXR_P_DEC, P_LXR_P_SLP, P_LXR_CLICK,
            P_LXR_CLK_NUM, P_LXR_SNAP, P_LXR_DRIVE, P_LXR_FLT_DRV
        };
        static const uint16_t cym_p1[8] = {
            P_LXR_WAVE, P_LXR_COARSE, P_LXR_PWM, P_LXR_FM_AMT,
            P_LXR_FM_FRQ, P_LXR_FM_WAV, P_LXR_MOD, P_LXR_FM2_FRQ
        };
        static const uint16_t cym_p2[8] = {
            P_LXR_FM2_WAV, P_LXR_RPT, P_LXR_CLICK, P_LXR_CLK_NUM,
            P_LXR_SNAP, P_LXR_DRIVE, P_LXR_FLT, P_LXR_FLT_DRV
        };
        static const uint16_t hh_p2[7] = {
            P_LXR_FM2_WAV, P_LXR_CLICK, P_LXR_CLK_NUM, P_LXR_SNAP,
            P_LXR_DRIVE, P_LXR_FLT, P_LXR_FLT_DRV
        };
        unsigned v = DYN_LXR_VOICE(mem)[q];
        int p2 = (s->magic == ENV2_MAGIC && s->ui_lxr_p2);
        const uint16_t *ids;
        unsigned cnt;
        if (v == GOAT_MODEL) {
            const struct in_state *in = in_get(mem);
            fw_list_clear(list);
            for (unsigned k = 0; k < 8u && goat_knob_name(in->goat_page, k); k++)
                fw_list_add(list, goat_ids[k], goat_knob_get(in_drum(mem, (unsigned)q), in->goat_page, k, in->goat_stroke));
            for (unsigned k = 0; k < 2u && in->goat_page == GOAT_TONE; k++)
                fw_list_add(list, goat_filter[k], fw_setting(cell, goat_filter[k]));
            return;
        } else if (v == LOTAR_MODEL) {
            const struct in_state *in = in_get(mem);
            const struct lotar_patch *lp = lotar_patch_of(mem, (unsigned)q);
            fw_list_clear(list);
            for (unsigned k = 0; k < 8u && lotar_knob_name_p(lp, in->lotar_page, k); k++)
                fw_list_add(list, goat_ids[k], lotar_knob_get(lp, in->lotar_page, k));
            for (unsigned k = 0; k < 2u && in->lotar_page == LOTAR_COL; k++)
                fw_list_add(list, goat_filter[k], fw_setting(cell, goat_filter[k]));
            return;
        } else if (v == 4u) {
            ids = p2 ? snare_p2 : snare_p1;
            cnt = p2 ? 8u : 7u;
        } else if (v == 5u) {
            ids = p2 ? cym_p2 : cym_p1;
            cnt = 8u;
        } else if (v == 6u) {
            ids = p2 ? hh_p2 : cym_p1;
            cnt = p2 ? 7u : 8u;
        } else {
            ids = p2 ? drum_p2 : drum_p1;
            cnt = 8u;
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
    if (msg[0] == 1u || msg[0] == 2u) {
        unsigned tab = msg[6];
        int page = *(const int32_t *)(view + VIEW_PAGE);
        if (tab == ID_TAB_LXR) {                 /* press swallowed too: stock would post the id to the app as a message */
            if (msg[0] == 2u && s->ui_lxr_on) {
                s->ui_lxr_tab = 1;
                if (page == 3) {
                    fw_pad_refresh(view);
                } else {
                    uint32_t m[6] = { MSG_PAGE, 0x080cfba4u, *(const uint16_t *)(view + VIEW_CELL), 3u, 0u, 0u };
                    fw_post(view, m);
                }
            }
            return 1;
        }
        if (msg[0] == 2u && tab >= ID_TAB0 && tab < ID_TAB_LXR && s->ui_lxr_tab) {
            s->ui_lxr_tab = 0;
            if (tab == ID_TAB_FX && page == 3 && s->ui_lxr_on) {
                fw_pad_refresh(view);            /* already on stock's page 3: only the knobs change */
                return 1;
            }
        }
    }
    uint8_t *mem0 = (uint8_t *)s - ENV2_OFFSET;
    if (s->ui_rack) {
        if (rack_pad_msg(mem0, s->ui_pad, view, msg)) {
            if (msg[0] == 2u)
                fw_pad_refresh(view);
            return 1;
        }
        if (s->ui_eligible == 1 && (msg[0] == MSG_EDIT || msg[0] == 0x3cu || msg[0] == 0x3du)) {
            const uint32_t *m32 = (const uint32_t *)msg;
            unsigned pid = msg[0] == MSG_EDIT ? m32[3] : m32[4];
            for (unsigned k = 0; k < 4u && s->ui_env2; k++)
                if (pid == env1_ids[k])
                    pid = env2_ids[k];
            if (rack_edit(mem0, s->ui_pad, pid, (int)(msg[0] == MSG_EDIT ? m32[4] : m32[3])))
                return 1;
        }
    }
    if (s->ui_lxr_on == 2u) {                                    /* a GOAT pad: its own knobs, and the tab's five pages */
        struct in_state *in = in_get(mem0);
        const uint32_t *m32 = (const uint32_t *)msg;
        unsigned id = msg[6], tab = s->ui_eligible == 4u;
        if (tab && in->goat_page == GOAT_EXC && (unsigned)(msg[0] - 1u) <= 1u && id == ID_PULSE) {
            if (msg[0] == 2u)
                rack_pulse_browse(mem0, s->ui_pad, view);
            return 1;
        }
        if (msg[0] == MSG_EDIT || msg[0] == 0x3cu || msg[0] == 0x3du) {
            int k = goat_idx(msg[0] == MSG_EDIT ? m32[3] : m32[4]), v = (int)(msg[0] == MSG_EDIT ? m32[4] : m32[3]);
            if (k >= 0 && (tab || *(const int32_t *)(view + VIEW_PAGE) == 0)) {
                if (tab && (in->goat_page == GOAT_HIT || in->goat_page == GOAT_EXC) && k == 0) {
                    unsigned st = (unsigned)(v < 0 ? 0 : v > 999 ? 999 : v) / 250u;
                    if (st != in->goat_stroke) {
                        in->goat_stroke = (uint8_t)st;
                        fw_pad_refresh(view);
                    }
                } else {
                    goat_knob_set(mem0, s->ui_pad, tab ? in->goat_page : GOAT_MAIN, (unsigned)k, in->goat_stroke, v);
                }
                return 1;
            }
        }
        if (tab && (unsigned)(msg[0] - 1u) <= 1u && ((id >= ID_MORE && id <= ID_ENV1) || id == ID_PITCH)) {
            if (msg[0] == 2u) {
                in->goat_page = (uint8_t)(id == ID_PITCH ? GOAT_PITCH : id == ID_MORE ? GOAT_EXC : id - ID_SYNC);
                fw_pad_refresh(view);
            }
            return 1;
        }
    }
    if (s->ui_lxr_on == 3u) {                                    /* a Lotar pad: exact GOAT layout (Main + 6 LOTAR sub-pages) */
        struct in_state *in = in_get(mem0);
        const uint32_t *m32 = (const uint32_t *)msg;
        unsigned id = msg[6], tab = s->ui_eligible == 4u;
        if (msg[0] == MSG_EDIT || msg[0] == 0x3cu || msg[0] == 0x3du) {
            int k = goat_idx(msg[0] == MSG_EDIT ? m32[3] : m32[4]), v = (int)(msg[0] == MSG_EDIT ? m32[4] : m32[3]);
            if (k >= 0 && (tab || *(const int32_t *)(view + VIEW_PAGE) == 0)) {
                int was_smp = tab && in->lotar_page == LOTAR_EXC && k == 0 && lotar_patch_of(mem0, s->ui_pad)->d.exc >= 4.5f;
                lotar_knob_set(mem0, s->ui_pad, tab ? in->lotar_page : LOTAR_MAIN, (unsigned)k, v);
                if (tab && in->lotar_page == LOTAR_EXC && k == 0 && (lotar_patch_of(mem0, s->ui_pad)->d.exc >= 4.5f) != was_smp)
                    fw_pad_refresh(view);
                return 1;
            }
        }
        if (tab && in->lotar_page == LOTAR_EXC && (unsigned)(msg[0] - 1u) <= 1u && id == ID_PULSE) {
            if (msg[0] == 2u)
                rack_pulse_browse(mem0, s->ui_pad, view);
            return 1;
        }
        if (tab && (unsigned)(msg[0] - 1u) <= 1u && (id >= ID_MORE && id <= ID_ENV1)) {
            if (msg[0] == 2u) {
                in->lotar_page = (uint8_t)(id == ID_MORE ? LOTAR_EXC : id - ID_SYNC);
                fw_pad_refresh(view);
            }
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
            if (s->ui_rack && (id == ID_SYNC || id == ID_LOOP)) {
                rack_choke_step(mem0, p);
                fw_set_text(s->btns[1], rack_choke_name(mem0, p));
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
        } else if (s->ui_eligible == 2) {
            if (id == ID_SYNC) {          /* Beat */
                int cur = fw_setting(store, P_LFO_BEAT) != 0;
                post_pad_param(view, (void *)store, ref_id, P_LFO_BEAT, !cur);
                fw_pad_refresh(view);
                apply_layout(s, view, 2);
            } else if (id == ID_LOOP) {   /* Trig */
                int cur = fw_setting(store, P_LFO_TRIG) != 0;
                post_pad_param(view, (void *)store, ref_id, P_LFO_TRIG, !cur);
            } else if (id == ID_ENV2) {   /* LFO 2 */
                s->ui_lfo3 = 0;
                fw_pad_refresh(view);
                apply_layout(s, view, 2);
            } else if (id == ID_ENV1) {   /* LFO 3 */
                s->ui_lfo3 = 1;
                fw_pad_refresh(view);
                apply_layout(s, view, 2);
            }
        } else if (s->ui_eligible == 4) {
            uint8_t *mem = (uint8_t *)s - ENV2_OFFSET;
            struct lxr_state *lst = lxr_of(mem);
            if (id == ID_SYNC) {          /* Model cycle 1..6 */
                int v = lxr_get_param_b2(mem, lst, p, P_LXR_VOICE);
                v = v >= (sk_is(mem, p) ? LXR_NUM_VOICES : (int)LOTAR_MODEL) ? 1 : v + 1;
                lxr_set_param_b2(mem, lst, p, P_LXR_VOICE, v);
                fw_pad_refresh(view);
                apply_layout(s, view, 4);
            } else if (id == ID_LOOP) {   /* Reset pad LXR params */
                if (sk_is(mem, p))
                    sk_reset(mem);
                else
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
