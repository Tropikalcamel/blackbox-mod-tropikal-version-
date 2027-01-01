/*
 * ChopShop's set handler and page builder, bank 2 (SEQ 0o, moved from chopmode.c to make room in bank 1 for Out 4;
 * Roi, 2026-12-04). Unchanged in behaviour; see chopmode.c for what ChopShop is. The two hooks stay in bank 1
 * (chop_set, chop_pages) and come here while b2_live(); without bank 2 they keep only the Mode list's positions.
 * They also carry Out 4's pad Output (mix2.c).
 *
 * GUI task. Every firmware call goes through an absolute address; nothing in the cave is called: chop.c's entry
 * points are called directly with the stretch area bank 1 hands in (0 = no area: no chop runs).
 */
#include <stdint.h>
#include "goat.h"
#include "lotar.h"
#include "chop.h"
#include "mix.h"
#include "dyn.h"
#include "lxr_engine.h"
#include "rack.h"

#define FN(addr) ((addr) | 1u)
typedef int (*setting_fn)(const void *store, int param);
typedef void (*set_fn)(void *store, int param, int value);
typedef uint8_t *(*cell_fn)(uint8_t *app, void *ref);
typedef int (*set_param_fn)(uint8_t *app, void *ref, int id, int value, int extra);
typedef int (*pages_fn)(uint8_t *app, void *ref, void *list, int page);
typedef void (*row_add_fn)(void *list, int id, int value);
#define fw_setting       ((setting_fn)FN(0x08093e9c))
#define fw_set           ((set_fn)FN(0x08093ecc))
#define fw_cell          ((cell_fn)FN(0x08098d0c))
#define fw_set_param     ((set_param_fn)FN(0x0809fa50))
#define fw_pages         ((pages_fn)FN(0x08098d40))
#define fw_row_add       ((row_add_fn)FN(0x080a5038))

#define P_MODE       0x8b
#define P_LAUNCH     0x93
#define P_SLICESYNC  0xf4
#define P_STRETCH    0x14c
#define STRETCH_CYCLIC 3
#define P_CHOP       0x14d
#define P_CHOP_ROLL  0x161
#define P_CHOP_TEMPO 0x162
#define P_SEL_BEATS  0x15e
#define MODE_SLICER  2
#define POS_CHOP     3
#define POS_LXR      7

struct str_bank;
void chop_request_b2(struct str_bank *b, int q, int op, int unit, int want);   /* chop.c, bank 2 */
int chop_retempo_b2(struct str_bank *b, int q, int old, int new_code);

static int tempo_pos(int code) { return code == 1 ? 0 : code == 2 ? 2 : 1; }
static int tempo_code(int pos) { return pos == 0 ? 1 : pos == 2 ? 2 : 0; }

static int is_chop(const void *store)
{
    return store && fw_setting(store, P_MODE) == MODE_SLICER && fw_setting(store, P_CHOP);
}

static int pad_q(const void *ref)
{
    uint16_t id = *(const uint16_t *)((const uint8_t *)ref + 4);
    int row = (id >> 4) & 0xf, col = id & 0xf;
    return row < 4 && col < 4 ? row * 4 + col : -1;
}

static void run_type(struct str_bank *b, int q, int chop)
{
    int type = chop - 1;
    if (!b || q < 0 || type <= 0)
        return;
    if (type <= 5)
        chop_request_b2(b, q, CHOP_OP_BEATS, type - 1, 0);
    else
        chop_request_b2(b, q, type == 6 ? CHOP_OP_FIND : CHOP_OP_RANDOM, 0, 64);
}

/* chopmode.c's chop_set (the app's set handler for message 0x6e, BL @0x080a1be6) while bank 2 is live */
int chop_set_b2(struct str_bank *b, uint8_t *mem, struct lxr_state *lst, uint8_t *app, void *ref, int id, int value, int extra)
{
    if (id == (int)P_OUTBUS)
        value = mix2_out_set(ref, value);            /* Out 4 (mix2.c): stored as Out1 + the project's mask */
    int q = pad_q(ref);
    if (q >= 0 && (id == (int)P_LXR_VOICE || lxr_param_idx((unsigned)id) >= 0)) {
        lxr_set_param_b2(mem, lst, (unsigned)q, (unsigned)id, value);
        return 1;
    }
    if (id == 0xa0 && q >= 0 && mem) {
        if (DYN_LXR_VOICE(mem)[q] == LOTAR_MODEL)
            value = 0;                           /* Lotar locked to Mono */
        else if (value > 1 && DYN_LXR_VOICE(mem)[q] == GOAT_MODEL)
            value = 1;                           /* Poly Mode of a GOAT pad: Mono or Poly 2 */
    }
    if (q >= 0 && kit_of(mem, (unsigned)q) && rack_edit(mem, (unsigned)q, (unsigned)id, value))
        return 1;                                /* a rack slot's own setting, never the pad's */
    if (id == P_MODE) {
        if (value == POS_RACK && q >= 0)
            lxr_set_param_b2(mem, lst, (unsigned)q, P_LXR_VOICE, 0);
        if (rack_mode_b2(mem, app, ref, value))
            return 1;
        if (value == POS_RACK)                   /* no memory for it: leave the pad as it is */
            return 0;
        uint8_t *cell = fw_cell(app, ref);
        int want_lxr = value == POS_LXR;
        int was = is_chop(cell), want = value == POS_CHOP;
        if (cell)
            fw_set(cell, P_CHOP, want ? (was ? fw_setting(cell, P_CHOP) : 1) : 0);
        if (q >= 0 && mem) {
            if (want_lxr) {
                if (DYN_LXR_VOICE(mem)[q] == 0)
                    lxr_set_param_b2(mem, lst, (unsigned)q, P_LXR_VOICE, 1);
            } else {
                lxr_set_param_b2(mem, lst, (unsigned)q, P_LXR_VOICE, 0);
            }
        }
        int v = want_lxr ? 0 : want ? MODE_SLICER : value > POS_CHOP ? value - 1 : value;
        if (cell && want != was)
            fw_set(cell, P_SEL_BEATS, 0);
        int r = fw_set_param(app, ref, id, v, extra);
        if (want && !was) {
            fw_set_param(app, ref, P_LAUNCH, 1, extra);
            fw_set_param(app, ref, P_SLICESYNC, 1, extra);
            fw_set_param(app, ref, P_STRETCH, STRETCH_CYCLIC, extra);
            if (mem)
                DYN_WANT(mem, DYN_STRETCH);
        }
        return r;
    }
    if (id == P_STRETCH && value != 0 && mem)
        DYN_WANT(mem, DYN_STRETCH);
    if (id == P_CHOP_TEMPO) {
        uint8_t *cell = fw_cell(app, ref);
        int r = fw_set_param(app, ref, id, value, extra);
        if (is_chop(cell)) {
            if (mem)
                DYN_WANT(mem, DYN_STRETCH);
            int old = fw_setting(cell, P_SEL_BEATS), now = tempo_code(value), chop = fw_setting(cell, P_CHOP);
            fw_set(cell, P_SEL_BEATS, now);
            if (now != old && chop >= 2 && !(b && chop_retempo_b2(b, pad_q(ref), old, now)))
                run_type(b, pad_q(ref), chop);
        }
        return r;
    }
    if (id == P_CHOP && value < 1)
        value = 1;
    int r = fw_set_param(app, ref, id, value, extra);
    if (id == P_CHOP || id == P_CHOP_ROLL) {
        uint8_t *cell = fw_cell(app, ref);
        if (is_chop(cell)) {
            if (mem)
                DYN_WANT(mem, DYN_STRETCH);
            run_type(b, pad_q(ref), fw_setting(cell, P_CHOP));
        }
    }
    return r;
}

/* A row list (FUN_080a5038): u32 count, then 12-byte entries. Move the last k entries to the front, in order. */
static void rows_to_front(uint32_t *list, unsigned k)
{
    unsigned n = list[0];
    if (k == 0 || k >= n)
        return;
    uint32_t *e = list + 1;
    for (unsigned t = 0; t < k; t++) {
        uint32_t a = e[(n - 1) * 3], c1 = e[(n - 1) * 3 + 1], c = e[(n - 1) * 3 + 2];
        for (unsigned i = n - 1; i > 0; i--) {
            e[i * 3] = e[(i - 1) * 3];
            e[i * 3 + 1] = e[(i - 1) * 3 + 1];
            e[i * 3 + 2] = e[(i - 1) * 3 + 2];
        }
        e[0] = a; e[1] = c1; e[2] = c;
    }
}

/* chopmode.c's chop_pages (the pad view's page builder, BL @0x080b8956) while bank 2 is live */
void env2_pages_b2(uint8_t *mem, const void *cell, uint32_t *list, int page);

int chop_pages_b2(uint8_t *mem, struct lxr_state *lst, uint8_t *app, void *ref, void *list, int page)
{
    (void)lst;
    int r = fw_pages(app, ref, list, page);
    if (r)
        mix2_pages(ref, (uint32_t *)list);           /* an Out 4 pad's Output row shows Out 4 */
    uint8_t *cell = fw_cell(app, ref);
    if (r && page >= 0 && page <= 4)
        env2_pages_b2(mem, cell, (uint32_t *)list, page);
    if (r && page == 1 && is_chop(cell)) {
        unsigned before = *(uint32_t *)list;
        fw_row_add(list, P_CHOP, fw_setting(cell, P_CHOP));
        fw_row_add(list, P_CHOP_ROLL, 50);
        fw_row_add(list, P_CHOP_TEMPO, tempo_pos(fw_setting(cell, P_SEL_BEATS)));
        rows_to_front((uint32_t *)list, *(uint32_t *)list - before);
    }
    return r;
}
