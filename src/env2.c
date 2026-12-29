/*
 * Env 2 (Bank 1): boot registration, pad defaults (including default 0% Env 2 -> Filter Cutoff),
 * smart cell store sizing (64 for seq/sub, 112 for pad/sample/clipboard), and b2_live() stand-ins.
 */
#include "env2.h"
#include "b2.h"
#include "rack.h"
#include <stdint.h>

_Static_assert(sizeof(struct env2_state) <= 0x3800u, "env2_state exceeds 0x3800");

#define FN(addr) ((addr) | 1u)

typedef void (*reg_list_fn)(void *tbl, unsigned id, const char *label, const char *const *names, unsigned count, const char *xml);
typedef void (*reg_num_fn)(void *tbl, unsigned id, unsigned type, const char *label, int min, int max, const char *xml);
typedef void (*store_add_fn)(void *store, unsigned id, int val);
typedef void (*store_alloc_fn)(void *store, int cap);
typedef int (*mod_find_fn)(const void *cell, unsigned dst, int slot, void *out);
typedef void (*mod_set_fn)(void *cell, const void *slot12);
typedef void (*env_on_fn)(uint8_t *env_obj);

#define fw_reg_list    ((reg_list_fn)FN(0x0808c0d8))
#define fw_reg_num     ((reg_num_fn)FN(0x0808c12c))
#define fw_store_add   ((store_add_fn)FN(0x08093ef6))
#define fw_store_alloc ((store_alloc_fn)FN(0x08093e6a))
#define fw_mod_find    ((mod_find_fn)FN(0x08094a56))
#define fw_mod_set     ((mod_set_fn)FN(0x08094a98))
#define fw_env_note_on ((env_on_fn)FN(0x0806a5f8))

#define TYPE_PCT       8u
#define APP_BASE       0x24020088u
#define APP_PADS_LO    (APP_BASE + 0x1840u)   /* 16 pad cells: row*0xf0 + col*0x30 */
#define APP_PADS_HI    (APP_BASE + 0x1c00u)
#define APP_END        (APP_BASE + 0x5000u)   /* seq/sub/song/fx cells live inside APP */

uint8_t *master_block(void);

static const char *const off_on[2] = {"Off", "On"};

void env2_register(void *table)
{
    fw_reg_num(table,  P_ENV2_ATK,  TYPE_PCT, "Attack:",  0, 1000, "env2attack");
    fw_reg_num(table,  P_ENV2_DEC,  TYPE_PCT, "Decay:",   0, 1000, "env2decay");
    fw_reg_num(table,  P_ENV2_SUS,  TYPE_PCT, "Sustain:", 0, 1000, "env2sus");
    fw_reg_num(table,  P_ENV2_REL,  TYPE_PCT, "Release:", 0, 1000, "env2rel");
    fw_reg_list(table, P_ENV2_LOOP, "Loop:",  off_on, 2, "env2loop");
    fw_reg_list(table, P_ENV2_SYNC, "Sync:",  off_on, 2, "env2sync");
}

/* Add Env 2 defaults + default 0% Env 2 -> Filter Cutoff routing in first free Cutoff slot, once: a project load runs a
 * pad's defaults twice without clearing its routes (0x08095986). */
void env2_defaults(void *store)
{
    fw_store_add(store, P_ENV2_ATK,  0);
    fw_store_add(store, P_ENV2_DEC,  500);
    fw_store_add(store, P_ENV2_SUS,  0);
    fw_store_add(store, P_ENV2_REL,  200);
    fw_store_add(store, P_ENV2_LOOP, 0);
    fw_store_add(store, P_ENV2_SYNC, 0);

    /* Only attach default Cutoff routing if this store is a full cell (mod array at +0x10 != 0) */
    if (*(const uint32_t *)((const uint8_t *)store + 0x10)) {
        struct { int32_t amt; uint16_t src, dst; int16_t slot, _r; } m;
        int to = -1;
        for (int sl = 2; sl >= 0; sl--) {
            if (!fw_mod_find(store, P_CUTOFF, sl, &m))
                to = sl;
            else if (m.src == (uint16_t)SRC_ENV2)
                return;
        }
        if (to >= 0) {
            m.amt = 0;
            m.src = (uint16_t)SRC_ENV2;
            m.dst = (uint16_t)P_CUTOFF;
            m.slot = (int16_t)to;
            fw_mod_set(store, &m);
        }
    }
}

/* A cell holds 12 routes and stock drops a new one when they are full. Our default route takes one of the 12, so a pad with
 * 12 of its own lost one on every load. Replaces "cmp r0, #11; bls append" @0x08094b4c in stock's route setter (0x08094a98):
 * when full, the new route takes the place of the default one while that is still at 0.
 * In: r0 count, r1 the new route, r2 the routes (12 B: s32 amount, u16 source, u16 destination, s16 slot).
 * r3, r5, r6, ip are free there. Returning lands on the setter's own pop. */
__attribute__((naked)) void mod_set_full(void)
{
    __asm__ volatile(
        "cmp   r0, #11\n"
        "bls   3f\n"
        "ldr   r5, =%c0\n"
        "1: ldrd r3, r6, [r2]\n"
        "cmp   r6, r5\n"
        "it    eq\n"
        "cmpeq r3, #0\n"
        "beq   2f\n"
        "adds  r2, #12\n"
        "subs  r0, #1\n"
        "bne   1b\n"
        "bx    lr\n"
        "2: ldrd r3, r6, [r1]\n"
        "strd  r3, r6, [r2]\n"
        "ldrh  r3, [r1, #8]\n"
        "strh  r3, [r2, #8]\n"
        "bx    lr\n"
        "3: ldr r3, =0x08094b53\n"
        "bx    r3\n"
        ".ltorg\n"
        :: "i"((uint32_t)P_CUTOFF << 16 | (uint32_t)SRC_ENV2));
}

/* Smart boot cell store sizing (replaces blind 64->96):
 * - 16 pad cells (APP_PADS_LO..APP_PADS_HI) and temp/clipboard cells outside APP: 112 slots
 * - 96 seq/sub/song/fx cells inside APP: 64 slots (stock size; they use ~17)
 * Reclaims ~22 KB in stock's 0x0804436c boot permanent pool. */
void env2_cell_alloc(void *store, int cap)
{
    (void)cap;
    uintptr_t a = (uintptr_t)store;
    int want = (a >= APP_PADS_LO && a < APP_PADS_HI) || a < APP_BASE || a >= APP_END ? 112 : 64;
    fw_store_alloc(store, want);
}

void env2_cell_defaults_alloc(void *store, int cap)
{
    (void)cap;
    /* Called from 0x08093f28 (cell_defaults): only allocates if store buffer is 0 (temp/XML cells) */
    fw_store_alloc(store, 112);
}

static struct env2_state *env2_state(void)
{
    uint8_t *mem = master_block();
    if (!mem)
        return 0;
    struct env2_state *s = (struct env2_state *)(mem + ENV2_OFFSET);
    if (s->magic != ENV2_MAGIC) {
        for (unsigned i = 0; i < sizeof *s / 4; i++)
            ((volatile uint32_t *)s)[i] = 0;
        s->bpm = 120.0f;
        for (unsigned p = 0; p < ENV2_PADS; p++) {
            s->cfg[p].dec = 500;
            s->cfg[p].rel = 200;
        }
        s->magic = ENV2_MAGIC;
    }
    return s;
}

static unsigned pad_idx(const uint8_t *pad)
{
    uint32_t id = *(const uint32_t *)(pad + 0x18);
    return (((id >> 8) & 3u) * 4u + (id & 3u)) & 15u;
}

static int voice_idx(const uint8_t *pad, const uint8_t *voice)
{
    uintptr_t pool = *(const uintptr_t *)(pad + 0x24);
    if (!pool || (uintptr_t)voice < pool)
        return -1;
    uintptr_t off = (uintptr_t)voice - pool;
    unsigned vi = (unsigned)(off / 0x540u);
    return vi < ENV2_VOICES ? (int)vi : -1;
}

void env2_tempo(float bpm)
{
    struct env2_state *s = env2_state();
    if (s && bpm > 20.0f)
        s->bpm = bpm;
}

void env2_set_pool(const uint8_t *pad)
{
    struct env2_state *s = env2_state();
    if (s && pad) {
        uint32_t pool = *(const uint32_t *)(pad + 0x24);
        if (pool)
            s->pool = pool;
    }
}

void *env2_source(const uint8_t *pad, const uint8_t *voice)
{
    struct env2_state *s = env2_state();
    if (!s)
        return 0;
    uint32_t pool = *(const uint32_t *)(pad + 0x24);
    if (pool)
        s->pool = pool;
    int vi = voice_idx(pad, voice);
    if (vi < 0)
        return 0;
    return &s->v[pad_idx(pad)][vi];
}

/* Unconditional Class A note-on hook (BL 0x0806a5f8 @ 0x0805895e in voice_start_a).
 * Fires on EVERY Sample / Granular / Multi-sample note-on (Pads, Keys, Sequencer, MIDI). */
void env2_note_on_a(uint8_t *env_obj)
{
    struct env2_state *s = env2_state();
    int live = s && b2_live();
    if (live)
        rack_note_b2((uint8_t *)s - ENV2_OFFSET, env_obj - 0x28u);   /* a rack slot's own Env 1: read by the call below */
    fw_env_note_on(env_obj);
    if (!live || !s->pool)
        return;
    const uint8_t *voice = env_obj - 0x28u;
    uintptr_t va = (uintptr_t)voice;
    if (va < (uintptr_t)s->pool)
        return;
    unsigned vi = (unsigned)((va - (uintptr_t)s->pool) / 0x540u);
    if (vi >= ENV2_VOICES)
        return;
    uint32_t id = *(const uint32_t *)(voice + 4u);
    unsigned p = (((id >> 8) & 3u) * 4u + (id & 3u)) & 15u;
    s->v[p][vi]._hdr = (uint32_t)va;
    env2_voice_start_b2(s, p, vi);
}

void env2_voice_start(const uint8_t *pad, const uint8_t *voice)
{
    struct env2_state *s = env2_state();
    int vi = s ? voice_idx(pad, voice) : -1;
    if (vi >= 0 && b2_live()) {
        s->v[pad_idx(pad)][vi]._hdr = (uint32_t)(uintptr_t)voice;
        env2_voice_start_b2(s, pad_idx(pad), (unsigned)vi);
    }
}

void env2_voice_release(const uint8_t *pad, const uint8_t *voice)
{
    struct env2_state *s = env2_state();
    int vi = s ? voice_idx(pad, voice) : -1;
    if (vi >= 0 && b2_live())
        env2_voice_release_b2(s, pad_idx(pad), (unsigned)vi);
}

void env2_voice_tick(const uint8_t *pad, const uint8_t *voice, uint32_t frames)
{
    struct env2_state *s = env2_state();
    int vi = s ? voice_idx(pad, voice) : -1;
    if (vi >= 0 && b2_live())
        env2_voice_tick_b2(s, pad_idx(pad), (unsigned)vi, frames);
}

void env2_block_tick(uint8_t *engine, uint32_t now)
{
    struct env2_state *s = env2_state();
    if (s && b2_live())
        env2_block_tick_b2(s, engine, now);
}

void env2_ui_tick(uint8_t *view)
{
    struct env2_state *s = env2_state();
    if (s && b2_live())
        env2_ui_tick_b2(s, view);
}

typedef int (*pad_msg_fn)(uint8_t *view, const uint16_t *msg);
#define fw_pad_msg ((pad_msg_fn)FN(0x080b9404))

int env2_ui_msg(uint8_t *view, const uint16_t *msg)
{
    struct env2_state *s = env2_state();
    if (s && b2_live() && env2_ui_msg_b2(s, view, msg))
        return 0;
    return fw_pad_msg(view, msg);
}
