/*
 * Env 2 (Bank 1): boot registration, pad defaults (including default 0% Env 2 -> Filter Cutoff),
 * smart cell store sizing (64 for seq/sub, 112 for pad/sample/clipboard), and b2_live() stand-ins.
 */
#include "env2.h"
#include "b2.h"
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

/* Add Env 2 defaults + default 0% Env 2 -> Filter Cutoff routing in first free Cutoff slot. */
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
        uint8_t tmp[16];
        for (int sl = 0; sl < 3; sl++) {
            if (!fw_mod_find(store, P_CUTOFF, sl, tmp)) {
                struct { int32_t amt; uint16_t src, dst; int16_t slot, _r; } m = {
                    0, (uint16_t)SRC_ENV2, (uint16_t)P_CUTOFF, (int16_t)sl, 0
                };
                fw_mod_set(store, &m);
                break;
            }
        }
    }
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
    fw_env_note_on(env_obj);
    struct env2_state *s = env2_state();
    if (!s || !s->pool || !b2_live())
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
