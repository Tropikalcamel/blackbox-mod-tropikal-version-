/*
 * Piano roll Fold (Bank 2 body). Original 1010music Blackbox, firmware 3.1.9.
 *
 * Moved from pianofold.c to Bank 2 behind b2_live() stand-ins in pianofold.c.
 * scale_entry is passed in as a function pointer so Bank 2 never branches into Bank 1.
 *
 * The drum rack (LXR 1e, Roi 2026-12-29: "as a scale"): when the sequence plays the rack, Scale is its eight slots, numbered
 * 1 to 8 by pianoslice2.c, and the roll opens that way. Fold turned Off by hand stays off until another pad's sequence is shown.
 * Nothing of this is saved.
 */
#include "rack.h"
#include "scales.h"
#include <stdint.h>

#define FN(addr) ((addr) | 1u)

struct knob { int64_t acc; int32_t units, value, count; uint8_t wrap; };

typedef void (*roll_fn)(uint8_t *roll);
typedef void (*roll_int_fn)(uint8_t *roll, int a);
typedef void (*tick_fn)(uint8_t *roll, uint8_t *dirty);
typedef void (*follow_fn)(uint8_t *roll, int step, int pitch);
typedef void (*view_fn)(uint8_t *view);
typedef void (*knob_fn)(struct knob *k, int v);
typedef int (*param_get_fn)(uint8_t *app, const void *ref, unsigned param, uint32_t *out);
typedef void (*menu_add_fn)(uint8_t *menu, const char *label, int id, int style);
typedef void (*set_fn)(uint8_t *w, int on);
typedef int (*msg_fn)(uint8_t *view, const uint16_t *msg);
typedef void (*memset_fn)(void *dst, int c, uint32_t n);
typedef const uint8_t *(*scale_entry_fn)(unsigned id);

#define fw_layout     ((roll_fn)FN(0x080bb190))
#define fw_fold_off   ((roll_int_fn)FN(0x080bba40))
#define fw_tick       ((tick_fn)FN(0x080bd048))
#define fw_follow     ((follow_fn)FN(0x080bbb50))
#define fw_refresh    ((view_fn)FN(0x080bfeec))
#define fw_pitch      ((roll_int_fn)FN(0x080bbbc4))
#define fw_knob_turn  ((knob_fn)FN(0x080b0b74))
#define fw_knob_set   ((knob_fn)FN(0x080b074c))
#define fw_param_get  ((param_get_fn)FN(0x08099504))
#define fw_menu_add   ((menu_add_fn)FN(0x080bd5b8))
#define fw_menu_hide  ((set_fn)FN(0x080bd24c))
#define fw_button     ((set_fn)FN(0x080a3e00))
#define fw_view_msg   ((msg_fn)FN(0x080c0a40))
#define fw_memset     ((memset_fn)FN(0x080c8d5e))

#define APP        ((uint8_t *)0x24020088u)
#define SONG_TAG   0x080eaf38u
#define SONG_ID    0x233
#define P_KEYMODE  0x89
#define P_KEYROOT  0x8a

#define I32(o)     (*(int32_t *)(roll + (o)))
#define ROWS       I32(0xa040)
#define NOTES      I32(0xa894)
#define LAST_PITCH I32(0xa934)
#define BASE       I32(0xa93c)
#define MIN_BASE   I32(0xae78)
#define MAX_ROWS   I32(0xae7c)
#define COUNT      I32(0xb43c)
#define SCROLL     I32(0xb440)
#define SAVED_ROWS I32(0xb444)
#define SAVED_BASE I32(0xb448)
#define LIST       ((int32_t *)(roll + 0xb2b8))
#define KNOB       ((struct knob *)(roll + 0xa900))
#define DIRTY      0xa938
#define TOUCH      0xae24
#define PADS       0xae74
#define FOLD       0xb2b4
#define FOLD_SCALE 0xb2b5
#define REBUILD    0xb44c
/* roll[FOLD_SCALE]: 0 notes, 1 the Keys scale, SLOTS the rack's slots; SLOTS_OFF (with FOLD 0) the user's Off on a rack */
#define SLOTS      2
#define SLOTS_OFF  4
#define LIST_MAX   97
#define TOP        128

#define VIEW_ROLL  0x38
#define VIEW_MENU  0xbc10
#define VIEW_EDIT  0xb8bc
#define MENU_PER_COL 0x1308
#define ID_NOTES   0x7e0
#define ID_SCALE   0x7e1

static unsigned scale_mask(unsigned mode, scale_entry_fn get_entry)
{
    const uint8_t *e = get_entry(mode + 1);
    unsigned m = 0;
    for (int i = 0; i < e[SCALE_COUNT] && i < 12; i++)
        m |= 1u << (e[1 + i] % 12);
    return m;
}

static unsigned song(unsigned param)
{
    struct { uint32_t tag; uint16_t id, r; } ref = { SONG_TAG, SONG_ID, 0 };
    uint32_t v = 0;
    fw_param_get(APP, &ref, param, &v);
    return v;
}

void pf_build_b2(uint8_t *roll, scale_entry_fn get_entry)
{
    if (roll[REBUILD]) {
        roll[REBUILD] = 0;
        uint8_t bm[TOP];
        fw_memset(bm, 0, sizeof bm);
        int lo = TOP, hi = -1, n = 0;
        for (const uint8_t *s = roll; s < roll + 0xa000; s += 0x50) {
            unsigned p = *(const uint32_t *)(s + 0x78);
            if (s[0x65] && p < TOP) {
                n += !bm[p];
                bm[p] = 1;
                if ((int)p < lo)
                    lo = p;
                if ((int)p > hi)
                    hi = p;
            }
        }
        if (roll[FOLD_SCALE] == SLOTS) {
            for (unsigned i = 0; i < RACK_SLOTS; i++) {
                int p = rack_note(i);
                n += !bm[p];
                bm[p] |= 2;
            }
        } else if (roll[FOLD_SCALE]) {
            unsigned mode = song(P_KEYMODE), root = (song(P_KEYROOT) + 9) % 12;
            unsigned mask = scale_mask(mode, get_entry);
            for (int p = MIN_BASE; p < TOP; p++)
                if (mask >> ((p + 12 - root) % 12) & 1 && !bm[p]) {
                    bm[p] = 2;
                    n++;
                }
            int c = hi < 0 ? 60 : (lo + hi) >> 1, l = 0, h = TOP - 1;
            while (n > LIST_MAX && l <= h) {
                int at = c - l >= h - c ? l++ : h--;
                if (bm[at] == 2) {
                    bm[at] = 0;
                    n--;
                }
            }
        }
        n = 0;
        for (int p = 0; p < TOP && n < LIST_MAX; p++)
            if (bm[p])
                LIST[n++] = p;
        COUNT = n;
        if (roll[FOLD_SCALE] != 1 && n)
            ROWS = n < MAX_ROWS ? n : MAX_ROWS;
    }
    int over = COUNT - ROWS;
    if (SCROLL > over)
        SCROLL = over;
    if (SCROLL < 0)
        SCROLL = 0;
}

static int index_of(uint8_t *roll, int pitch)
{
    int i = 0;
    while (i < COUNT - 1 && LIST[i] < pitch)
        i++;
    return i;
}

void pf_set_b2(uint8_t *mem, uint8_t *roll, int mode)
{
    int rack = rack_roll(mem, roll - VIEW_ROLL) >= 0;
    if (mode == 2 && roll[PADS])
        mode = 0;
    if (!mode) {
        fw_fold_off(roll, 0);
        roll[FOLD_SCALE] = rack ? SLOTS_OFF : 0;
        return;
    }
    if (!roll[FOLD]) {
        SAVED_ROWS = ROWS;
        SAVED_BASE = BASE;
    }
    roll[FOLD] = 1;
    roll[FOLD_SCALE] = mode != 2 ? 0 : rack ? SLOTS : 1;
    roll[REBUILD] = 1;
    fw_layout(roll);
    if (!roll[FOLD])
        return;
    if (mode == 2 && !rack)
        ROWS = SAVED_ROWS < COUNT ? SAVED_ROWS : COUNT;
    SCROLL = index_of(roll, SAVED_BASE);
    fw_layout(roll);
    roll[DIRTY] = roll[DIRTY + 1] = 1;
}

void pf_tap_b2(uint8_t *mem, uint8_t *roll)
{
    int mode = !roll[FOLD] ? 1 : roll[FOLD_SCALE] ? 0 : 2;
    pf_set_b2(mem, roll, mode);
    if (mode == 1 && !roll[FOLD])
        pf_set_b2(mem, roll, 2);
}

void pf_tick_b2(uint8_t *roll, uint8_t *dirty)
{
    int base = BASE, moved;
    if (roll[FOLD] && (uint8_t)(roll[TOUCH] - 2) < 3) {
        int min = MIN_BASE;
        BASE = SCROLL;
        MIN_BASE = 0;
        fw_tick(roll, dirty);
        int at = BASE, over = COUNT - ROWS;
        BASE = base;
        MIN_BASE = min;
        if (at > over)
            at = over;
        if (at < 0)
            at = 0;
        moved = at != SCROLL;
        SCROLL = at;
    } else {
        fw_tick(roll, dirty);
        if (roll[FOLD] || roll[PADS])
            return;
        int top = TOP - ROWS;
        base = BASE;
        if (base > top)
            base = top;
        if (base < MIN_BASE)
            base = MIN_BASE;
        moved = base != BASE;
        BASE = base;
    }
    if (moved)
        fw_layout(roll);
}

void pf_follow_b2(uint8_t *roll, int step, int pitch, scale_entry_fn get_entry)
{
    if (roll[FOLD] && !roll[TOUCH]) {
        int i = index_of(roll, pitch);
        if (LIST[i] != pitch) {
            roll[REBUILD] = 1;
            pf_build_b2(roll, get_entry);
            i = index_of(roll, pitch);
        }
        if (i < SCROLL)
            SCROLL = i;
        else if (i >= SCROLL + ROWS)
            SCROLL = i - ROWS + 1;
        pitch = BASE;
    }
    fw_follow(roll, step, pitch);
}

void pf_refresh_b2(uint8_t *mem, uint8_t *view)
{
    uint8_t *roll = view + VIEW_ROLL;
    int rack = rack_roll(mem, view) >= 0;
    if (!rack && roll[FOLD] && roll[FOLD_SCALE] == SLOTS)      /* another pad's sequence: the slots go */
        fw_fold_off(roll, 0);
    if (!rack && roll[FOLD_SCALE] > 1)
        roll[FOLD_SCALE] = 0;
    fw_refresh(view);
    if (rack && roll[FOLD_SCALE] != SLOTS_OFF && (!roll[FOLD] || roll[FOLD_SCALE] == 1))
        pf_set_b2(mem, roll, 2);
    else if (roll[FOLD])
        fw_layout(roll);
}

void pf_pitch_b2(uint8_t *roll, int counts)
{
    struct knob *k = KNOB;
    if (NOTES <= 0) {
        fw_pitch(roll, counts);
        return;
    }
    int64_t want = k->acc + counts;
    int v = k->value;
    fw_knob_turn(k, counts);
    int d = k->value - v, p = LAST_PITCH, t = p + d;
    if (!d && k->acc == want)
        return;
    if (d && roll[FOLD] && roll[FOLD_SCALE]) {
        int i = index_of(roll, p);
        i += d - (d > 0 && LIST[i] > p);
        if (i < 0)
            i = 0;
        if (i >= COUNT)
            i = COUNT - 1;
        t = LIST[i];
    }
    int lo = MIN_BASE, hi = lo + k->count - 1;
    if (t < lo || t > hi)
        t = p;
    fw_knob_set(k, t - lo);
    if (t != p)
        fw_pitch(roll, 0);
}

static const char fold_notes[] = "Fold Notes";
static const char fold_scale[] = "Fold Scale";

void pf_menu_add_b2(uint8_t *menu, const char *label, int id, int style)
{
    *(int32_t *)(menu + MENU_PER_COL) = 5;
    fw_menu_add(menu, label, id, style);
    fw_menu_add(menu, fold_notes, ID_NOTES, style);
    fw_menu_add(menu, fold_scale, ID_SCALE, style);
}

int pf_view_msg_b2(uint8_t *mem, uint8_t *view, const uint16_t *msg)
{
    unsigned id = msg[6];
    if ((unsigned)(msg[0] - 1) > 1 || (id != ID_NOTES && id != ID_SCALE))
        return fw_view_msg(view, msg);
    if (msg[0] == 2) {
        uint8_t *roll = view + VIEW_ROLL;
        int want = id == ID_NOTES ? 1 : 2, now = !roll[FOLD] ? 0 : roll[FOLD_SCALE] ? 2 : 1;
        pf_set_b2(mem, roll, now == want ? 0 : want);
        fw_menu_hide(view + VIEW_MENU, 1);
        fw_button(view + VIEW_EDIT, 0);
    }
    return 0;
}
