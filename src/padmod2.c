/*
 * Pad parameter modulation popup — Bank 2.
 * Centered 3-row 8x12 popup over PadView using strip_popup_8x12 (strip2.c).
 * Calls only stock firmware and strip2.c (STRIP_B2); never calls into Bank 1 (test_bank2.py).
 */
#define STRIP_B2
#include "padmod.h"
#include "keystrip.h"
#include "dyn.h"

#define FN(a) ((a) | 1u)

struct mod_rec {
    int32_t amount;
    uint16_t src;
    uint16_t dest;
    int16_t slot;
    uint16_t pad;
};

typedef uint16_t (*sel_param_fn)(uint8_t *padview);
typedef int      (*mod_read_fn)(uint8_t *app, const void *cell_ref, uint16_t param, int slot, struct mod_rec *out);
typedef int      (*post_fn)(uint8_t *view, const uint16_t *msg);
typedef void     (*child_fn)(uint8_t *parent, uint8_t *child);
typedef void     (*w_int_fn)(uint8_t *w, int v);

#define fw_sel_param ((sel_param_fn)FN(0x080b886cu))
#define fw_mod_read  ((mod_read_fn)FN(0x0809a518u))
#define fw_post      ((post_fn)FN(0x080aed14u))
#define fw_remove    ((child_fn)FN(0x080aec62u))
#define fw_menu_hide ((w_int_fn)FN(0x080bd24cu))

#define APP          ((uint8_t *)0x24020088u)
#define APP_PAD_CELL 0x14u
#define KEYS_OFFSET  (0x56800u + 0x44110u)

#define MENU_ITEMS   0x34u
#define MENU_ITEM_B  0xa0u
#define MENU_NO_HIDE 0x1304u                     /* Menu::msg @0x080bd2a4: nonzero -> pass type=2 to parent without hiding */
#define W_ID         0x14u
#define W_PARENT     0x2cu
#define POP_COL_W    172
#define POP_ROW_H    24
#define MSG_KNOB     0x32u
#define MSG_MOD_SET  0x71u
#define MSG_TAG      0x080cfba4u
#define NOTE_CELL    0x66u
#define NOTE_LEAVE_A 0xd3u
#define NOTE_LEAVE_B 0xd4u                       /* PadView::note @0x080b9204 uses 0xd4 on screen leave */
#define SEEN_MS      200u

/* Stock + mod source list (mirrors duck.c: 24 entries including ENV2 + MAC1..MAC8) */
#define PM_NSRC 24
static const char *const src_names[PM_NSRC] = {
    "None", "VEL", "KEY", "LFO", "LFO2", "LFO3", "PTCH", "MODW",
    "MVOL", "MPAN", "CC", "ENV", "EXP1", "ENV2", "PUMP", "LINR",
    "MAC1", "MAC2", "MAC3", "MAC4", "MAC5", "MAC6", "MAC7", "MAC8",
};
static const uint16_t src_codes[PM_NSRC] = {
    0, 0xd, 0xe, 4, 5, 6, 0x19, 0x1a, 0x1c, 0x1d, 0x8000, 1, 0x12, 2, 0x10, 0xf,
    0x13, 0x14, 0x15, 0x16, 0x17, 0x18, 0x1e, 0x1f,
};

static struct padmod *state(uint8_t *mem)
{
    return (struct padmod *)(mem + PADMOD_OFFSET);
}

static struct keystrip *ks_state(uint8_t *mem)
{
    return (struct keystrip *)(mem + KEYS_OFFSET);
}

static void ensure_init(struct padmod *p)
{
    if (p->magic == PADMOD_MAGIC)
        return;
    p->view = 0;
    p->open = 0;
    p->sel = 0;
    p->want_info = 0;
    p->want_back = 0;
    p->seen = 0;
    p->cell = 0;
    p->param = 0;
    for (int i = 0; i < 4; i++)
        p->acc[i] = 0;
    for (int i = 0; i < PM_SLOTS; i++) {
        p->src_idx[i] = 0;
        p->amt[i] = 0;
        p->raw_src[i] = 0;
    }
    p->magic = PADMOD_MAGIC;
}

static uint8_t code_to_idx(uint16_t code)
{
    if (code >= 0x8000u)
        code = 0x8000u;
    for (uint8_t i = 0; i < PM_NSRC; i++)
        if (src_codes[i] == code)
            return i;
    return 0;
}

static void fmt_row(char *buf, int slot, uint8_t sidx, int16_t amt)
{
    /* 16 chars: "1: LFO      +45%" (fits 172 px at 8 px/char) */
    for (int i = 0; i < 16; i++)
        buf[i] = ' ';
    buf[16] = '\0';
    buf[0] = (char)('1' + slot);
    buf[1] = ':';
    const char *nm = src_names[sidx < PM_NSRC ? sidx : 0];
    for (int i = 0; nm[i] && i < 6; i++)
        buf[3 + i] = nm[i];

    int pct = amt / 10;
    char tmp[8];
    int n = 0;
    if (pct > 0)
        tmp[n++] = '+';
    else if (pct < 0) {
        tmp[n++] = '-';
        pct = -pct;
    }
    if (pct >= 100) {
        tmp[n++] = (char)('0' + (pct / 100) % 10);
        tmp[n++] = (char)('0' + (pct / 10) % 10);
        tmp[n++] = (char)('0' + pct % 10);
    } else if (pct >= 10) {
        tmp[n++] = (char)('0' + pct / 10);
        tmp[n++] = (char)('0' + pct % 10);
    } else {
        tmp[n++] = (char)('0' + pct);
    }
    tmp[n++] = '%';
    int start = 16 - n;
    for (int i = 0; i < n; i++)
        buf[start + i] = tmp[i];
}

static void refresh_row(uint8_t *box, const struct padmod *p, int i)
{
    char buf[20];
    fmt_row(buf, i, p->src_idx[i], p->amt[i]);
    strip_label(box + MENU_ITEMS + (uint32_t)i * MENU_ITEM_B, buf);
}

static void read_slots(struct padmod *p)
{
    uint32_t cref[2] = { 0, p->cell };
    for (int i = 0; i < PM_SLOTS; i++) {
        struct mod_rec rec = {0, 0, 0, 0, 0};
        if (fw_mod_read(APP, cref, p->param, i, &rec)) {
            p->raw_src[i] = rec.src;
            p->src_idx[i] = code_to_idx(rec.src);
            p->amt[i] = (int16_t)rec.amount;
        } else {
            p->raw_src[i] = 0;
            p->src_idx[i] = 0;
            p->amt[i] = 0;
        }
    }
}

static void post_mod(uint8_t *view, const struct padmod *p, int slot, uint16_t field_id, int16_t val)
{
    uint16_t m[12];
    for (int i = 0; i < 12; i++)
        m[i] = 0;
    m[0] = MSG_MOD_SET;
    *(uint32_t *)(m + 2) = MSG_TAG;
    m[4] = p->cell;
    *(uint32_t *)(m + 6) = ((uint32_t)p->param << 16) | (uint32_t)slot;
    /* APP 0x71 handler @0x0809a5f0 reads low 16 bits as signed val and high 16 bits as field_id ('R'=0x52, 'S'=0x53) */
    *(uint32_t *)(m + 8) = ((uint32_t)field_id << 16) | (uint32_t)(uint16_t)val;
    fw_post(view, m);
}

static void popup_close(uint8_t *mem, struct padmod *p, uint8_t *view)
{
    if (!p->open)
        return;
    struct keystrip *ks = ks_state(mem);
    uint8_t *box = ks->box;
    fw_menu_hide(box, 1);
    fw_remove(view, box);
    view[W_DIRTY] = 1;
    p->open = 0;                                 /* keep ks->magic intact so Keys only re-attaches ks->box */
}

static int padview_is_lxr_lfo(uint8_t *mem, uint8_t *view)
{
    if (!mem || !view || *(const int32_t *)(view + 0xf6ccu) != 1)
        return 0;
    uint16_t ref = *(const uint16_t *)(view + 0xd814u);
    unsigned row = (ref >> 4) & 0xfu, col = ref & 0xfu;
    if ((ref >> 8) != 0u || row >= 4u || col >= 4u)
        return 0;
    return DYN_LXR_VOICE(mem)[row * 4u + col] != 0u;
}

static void popup_open(uint8_t *mem, struct padmod *p, uint8_t *view)
{
    static const char *const blank3[PM_SLOTS] = { "", "", "" };
    struct keystrip *ks = ks_state(mem);
    uint8_t *box = ks->box;

    p->cell = *(const uint16_t *)(APP + APP_PAD_CELL);
    if (padview_is_lxr_lfo(mem, view))
        p->param = ((uint16_t (*)(uint8_t *))FN(0x080a82acu))(view + 0xa5e8u);
    else
        p->param = fw_sel_param(view);
    read_slots(p);

    if (ks->magic == KS_MAGIC) {
        if (ks->view)
            fw_remove(ks->view, box);
        ks->kind = KS_CLOSED;
    }
    fw_remove(view, box);
    strip_popup_8x12(view, box, blank3, PM_SLOTS, PM_ID_FIRST,
                     POP_COL_W, POP_ROW_H, (struct rect){0, 38, 320, 144});
    *(int32_t *)(box + W_ID) = PM_BOX_ID;
    box[MENU_NO_HIDE] = 1;                       /* keep popup open on row tap and bubble type=2 to PadView::msg */
    for (int i = 0; i < PM_SLOTS; i++)
        refresh_row(box, p, i);
    strip_box_current(box, PM_SLOTS, p->sel);
    fw_menu_hide(box, 0);
    for (int i = 0; i < 4; i++)
        p->acc[i] = 0;
    p->open = 1;
}

int padmod2_key(uint8_t *mem, unsigned key)
{
    struct padmod *p = state(mem);
    ensure_init(p);
    if (strip_now() - p->seen > SEEN_MS)
        return 0;
    if (key == 0x0cu || (key == 0x8cu && p->open)) {
        p->want_info = 1;
        return 1;
    }
    return 0;
}

void padmod2_tick(uint8_t *mem, uint8_t *view)
{
    struct padmod *p = state(mem);
    ensure_init(p);
    p->view = view;
    p->seen = strip_now();
    if (p->open && *(int32_t *)(ks_state(mem)->box + W_ID) != PM_BOX_ID)
        p->open = 0;
    if (p->want_back) {
        p->want_back = 0;
        popup_close(mem, p, view);
    }
    if (p->want_info) {
        p->want_info = 0;
        if (p->open)
            popup_close(mem, p, view);
        else
            popup_open(mem, p, view);
    }
    if (p->open)
        ks_state(mem)->box[W_DIRTY] = 1;
}

int padmod2_msg(uint8_t *mem, uint8_t *view, const uint16_t *msg)
{
    (void)view;
    struct padmod *p = state(mem);
    ensure_init(p);
    if (!p->open) {
        if (padview_is_lxr_lfo(mem, view)) {
            uint16_t t = msg[0];
            if (t == MSG_KNOB) {
                view[0xd80u] = 1;
                view[0xa618u] = 0;
                ((void (*)(uint8_t *, int, int))FN(0x080a86a0u))(view + 0xa5e8u, (int16_t)msg[6], (int16_t)msg[8]);
                view[0xd80u] = 1;
                view[0xa618u] = 0;
                return 0;
            }
            if (t == 0x66u || t == 0x67u) {
                ((void (*)(uint8_t *))FN(0x080b892cu))(view);
                view[0xd80u] = 1;
                view[0xa618u] = 0;
                return 0;
            }
            if (t == NOTE_LEAVE_B) {
                ((int (*)(uint8_t *, const uint16_t *))FN(0x080b91ccu))(view, msg);
                view[0xd80u] = 1;
                view[0xa618u] = 0;
                return 0;
            }
        }
        return PM_STOCK;
    }

    uint16_t type = msg[0];
    uint16_t id = msg[6];
    uint8_t *box = ks_state(mem)->box;

    /* Row tap selects slot 0..2 (Menu::msg passes type=2 through because box[MENU_NO_HIDE]=1) */
    if (type == 2 && id >= PM_ID_FIRST && id <= PM_ID_LAST) {
        p->sel = (uint8_t)(id - PM_ID_FIRST);
        strip_box_current(box, PM_SLOTS, p->sel);
        return 0;
    }
    return PM_STOCK;
}

int padmod2_note(uint8_t *mem, uint8_t *view, const uint16_t *msg)
{
    struct padmod *p = state(mem);
    ensure_init(p);
    if (!p->open) {
        if (padview_is_lxr_lfo(mem, view)) {
            uint16_t t = msg[0];
            if (t == MSG_KNOB) {
                view[0xd80u] = 1;
                view[0xa618u] = 0;
                ((void (*)(uint8_t *, int, int))FN(0x080a86a0u))(view + 0xa5e8u, (int16_t)msg[6], (int16_t)msg[8]);
                view[0xd80u] = 1;
                view[0xa618u] = 0;
                return 0;
            }
            if (t == 0x66u || t == 0x67u) {
                ((void (*)(uint8_t *))FN(0x080b892cu))(view);
                view[0xd80u] = 1;
                view[0xa618u] = 0;
                return 0;
            }
            if (t == NOTE_LEAVE_B) {
                ((int (*)(uint8_t *, const uint16_t *))FN(0x080b91ccu))(view, msg);
                view[0xd80u] = 1;
                view[0xa618u] = 0;
                return 0;
            }
        }
        return PM_STOCK;
    }
    uint16_t type = msg[0];
    if (type == NOTE_LEAVE_A || type == NOTE_LEAVE_B) {
        popup_close(mem, p, view);
        return PM_STOCK;
    }
    if (type == NOTE_CELL && msg[4] == p->cell) {
        read_slots(p);
        uint8_t *box = ks_state(mem)->box;
        for (int i = 0; i < PM_SLOTS; i++)
            refresh_row(box, p, i);
        return PM_STOCK;
    }
    if (type != MSG_KNOB)
        return PM_STOCK;

    /* Knobs in PadView::note (@0x080b91de): msg[6] = knob (0=TL, 1=BL, 2=TR, 3=BR), msg[8] = counts */
    uint8_t *box = ks_state(mem)->box;
    int k = (int16_t)msg[6] & 3;
    int d = (int16_t)msg[8];
    int per = (k == 3) ? 100 : 400;
    int acc = p->acc[k] + d;
    int steps = acc / per;
    p->acc[k] = (int16_t)(acc - steps * per);
    if (!steps)
        return 0;

    if (k == 0 || k == 2) {                      /* TL / TR: scroll slot 0..2 */
        int s = (int)p->sel + steps;
        if (s < 0) { s = 0; p->acc[k] = 0; }
        if (s >= PM_SLOTS) { s = PM_SLOTS - 1; p->acc[k] = 0; }
        p->sel = (uint8_t)s;
        strip_box_current(box, PM_SLOTS, p->sel);
    } else if (k == 1) {                         /* BL: scroll Source 0..23 */
        int idx = (int)p->src_idx[p->sel] + steps;
        if (idx < 0) { idx = 0; p->acc[k] = 0; }
        if (idx >= PM_NSRC) { idx = PM_NSRC - 1; p->acc[k] = 0; }
        if (idx != p->src_idx[p->sel]) {
            p->src_idx[p->sel] = (uint8_t)idx;
            post_mod(view, p, p->sel, 0x53u, (int16_t)idx);
            refresh_row(box, p, p->sel);
        }
    } else {                                     /* BR: edit Amount -1000..+1000 (1% per step) */
        int a = (int)p->amt[p->sel] + steps * 10;
        if (a < -1000) { a = -1000; p->acc[k] = 0; }
        if (a > 1000) { a = 1000; p->acc[k] = 0; }
        if (a != p->amt[p->sel]) {
            p->amt[p->sel] = (int16_t)a;
            post_mod(view, p, p->sel, 0x52u, (int16_t)a);
            refresh_row(box, p, p->sel);
        }
    }
    return 0;
}
