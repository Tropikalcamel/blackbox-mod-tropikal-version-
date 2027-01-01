/*
 * Env 2 DSP engine (Bank 2): polyphonic 16x32 ADSR + Loop + BPM Sync.
 * Self-contained in Bank 2 (calls only stock fw_setting 0x08093e9c).
 */
#include "env2.h"
#include "synkit.h"
#include "rack.h"
#include <stdint.h>

#pragma GCC optimize("O2", "no-tree-loop-distribute-patterns")

#define FN(addr) ((addr) | 1u)
typedef int (*setting_fn)(const void *store, unsigned param);
typedef int (*mod_find_fn)(const void *cell, unsigned dst, int slot, void *out);
#define fw_setting  ((setting_fn)FN(0x08093e9c))
#define fw_mod_find ((mod_find_fn)FN(0x08094a56))
#define APP_PADS   (0x24020088u + 0x1840u)

static const char *const sync_names[ENV2_SYNC_COUNT] = {
    "0",
    "1/64",  "1/64.",
    "1/32T", "1/32",  "1/32.",
    "1/16T", "1/16",  "1/16.",
    "1/8T",  "1/8",   "1/8.",
    "1/4T",  "1/4",   "1/4.",
    "1/2T",  "1/2",   "1/2.",
    "1 bar", "2 bars", "4 bars", "8 bars"
};

static const float sync_beats[ENV2_SYNC_COUNT] = {
    0.0f,
    0.0625f, 0.09375f,
    1.0f / 12.0f, 0.125f, 0.1875f,
    1.0f / 6.0f,  0.25f,  0.375f,
    1.0f / 3.0f,  0.5f,   0.75f,
    2.0f / 3.0f,  1.0f,   1.5f,
    4.0f / 3.0f,  2.0f,   3.0f,
    4.0f, 8.0f, 16.0f, 32.0f
};

static unsigned raw_to_sync_idx(unsigned raw)
{
    if (raw > 1000u)
        raw = 1000u;
    unsigned idx = (raw * (ENV2_SYNC_COUNT - 1u) + 500u) / 1000u;
    return idx < ENV2_SYNC_COUNT ? idx : ENV2_SYNC_COUNT - 1u;
}

const char *env2_sync_name_b2(unsigned raw)
{
    return sync_names[raw_to_sync_idx(raw)];
}

static float stage_samples(unsigned raw, int sync, float bpm)
{
    if (sync) {
        float b = sync_beats[raw_to_sync_idx(raw)];
        if (b <= 0.0f)
            return 1.0f;
        float hz = bpm > 20.0f ? bpm : 120.0f;
        float n = b * (60.0f / hz) * 48000.0f;
        return n > 1.0f ? n : 1.0f;
    }
    if (raw == 0u)
        return 1.0f;
    float x = (float)(raw > 1000u ? 1000u : raw) * 0.001f;
    float n = x * x * x * 480000.0f;   /* 0..10 s cubic taper, matching stock ADSR feel */
    return n > 1.0f ? n : 1.0f;
}

float lxr_mod_src_b2(uint8_t *mem, unsigned q, uint16_t src);

static float read_mod_src(struct env2_state *s, unsigned q, uint16_t src)
{
    if (src == 2u)                               /* ENV2 */
        return s->v[q][sk_is((uint8_t *)s - ENV2_OFFSET, q) ? SK((uint8_t *)s - ENV2_OFFSET)->cur & 7u : 0u].level;
    uint8_t *mem = (uint8_t *)s - ENV2_OFFSET;
    if (src == 5u || src == 6u) {                /* LFO2 / LFO3 */
        return *(const float *)(mem + LFO_OFFSET + 24u + (q * 2u + (src - 5u)) * 28u + 4u);
    }
    if (src == 1u || src == 4u || src == 0x0du || src == 0x0eu
        || src == 0x19u || src == 0x1au || src == 0x1cu || src == 0x1du) {
        if (DYN_LXR_VOICE(mem)[q] != 0u)
            return lxr_mod_src_b2(mem, q, src);
        if (s->pool != 0u && s->v[q][0].stage != ENV2_IDLE && s->v[q][0]._hdr >= 0x20000000u) {
            const uint8_t *vh = (const uint8_t *)(uintptr_t)s->v[q][0]._hdr;
            uint8_t vst = *(const uint8_t *)(vh + 0x2cu);
            if (vst >= 1u && vst <= 3u) {
                if (src == 1u)    return *(const float *)(vh + 0x50u);
                if (src == 4u)    return *(const float *)(vh + 0x524u);
                if (src == 0x0du) return *(const float *)(vh + 0x88u);
                if (src == 0x0eu) return *(const float *)(vh + 0x90u);
            }
        }
        return 0.0f;
    }
    const uint8_t *eng = (const uint8_t *)(uintptr_t)s->engine;
    if (!eng)
        return 0.0f;
    static const uint16_t src_off[] = {
        /* 0x0f..0x18: LINR, PUMP, (gap), EXP1, MAC1..MAC6 */
        0xd730u, 0xd6ccu, 0u, 0xd604u,
        0xd71cu, 0xd6b8u, 0xd654u, 0xd5f0u, 0xd618u, 0xd5b4u,
    };
    if (src >= 0x0fu && src <= 0x18u) {
        uint16_t off = src_off[src - 0x0fu];
        return off ? *(const float *)(eng + off) : 0.0f;
    }
    if (src == 0x1eu)                            /* MAC7 (macrox) */
        return *(const float *)(eng + 0xd67cu);
    if (src == 0x1fu)                            /* MAC8 (macroy) */
        return *(const float *)(eng + 0xd6e0u);
    return 0.0f;
}

static int mod_param(struct env2_state *s, const void *store, unsigned q, unsigned pid, int base)
{
    if (!*(const uint32_t *)((const uint8_t *)store + 0x10u))
        return base < 0 ? 0 : (base > 1000 ? 1000 : base);
    struct { int32_t amt; uint16_t src, dst; int16_t slot, _r; } rec;
    int sum = base;
    for (int sl = 0; sl < 3; sl++) {
        if (fw_mod_find(store, pid, sl, &rec) && rec.amt)
            sum += (int)((float)rec.amt * read_mod_src(s, q, rec.src));
    }
    return sum < 0 ? 0 : (sum > 1000 ? 1000 : sum);
}

/* Shared Bank 2 mod-matrix sum (-1..+1 per slot) for LFO 2/3 Rate and Insert Depth/Mix. */
float env2_mod_sum_b2(uint8_t *mem, const void *store, unsigned q, unsigned pid)
{
    if (!mem || !store || !*(const uint32_t *)((const uint8_t *)store + 0x10u))
        return 0.0f;
    struct env2_state *s = (struct env2_state *)(mem + ENV2_OFFSET);
    if (s->magic != ENV2_MAGIC)
        return 0.0f;
    struct { int32_t amt; uint16_t src, dst; int16_t slot, _r; } rec;
    float sum = 0.0f;
    for (int sl = 0; sl < 3; sl++) {
        if (fw_mod_find(store, pid, sl, &rec) && rec.amt)
            sum += (float)rec.amt * 0.001f * read_mod_src(s, q, rec.src);
    }
    return sum;
}

/* The same for a list of targets in one pass over the pad's slots (GOAT, each block). */
void env2_mod_list_b2(uint8_t *mem, const void *store, unsigned q, const uint16_t *pid, unsigned n, float *out)
{
    struct env2_state *s = (struct env2_state *)(mem + ENV2_OFFSET);
    const struct { int32_t amt; uint16_t src, dst; int16_t slot, _r; } *m = *(void *const *)((const uint8_t *)store + 0x10u);
    unsigned have = *(const uint16_t *)((const uint8_t *)store + 0x14u);
    for (unsigned i = 0; i < n; i++)
        out[i] = 0.0f;
    if (!m || s->magic != ENV2_MAGIC || have > 12u)
        return;
    for (; have; have--, m++)
        for (unsigned i = 0; m->amt && i < n; i++)
            if (m->dst == pid[i] && (unsigned)m->slot < 3u)
                out[i] += (float)m->amt * 0.001f * read_mod_src(s, q, m->src);
}

static void refresh_pad_cfg(struct env2_state *s, unsigned q)
{
    const void *store = (const void *)(APP_PADS + (q >> 2) * 0xf0u + (q & 3u) * 0x30u);
    struct env2_cfg *c = &s->cfg[q];
    int a = mod_param(s, store, q, P_ENV2_ATK, fw_setting(store, P_ENV2_ATK));
    int d = mod_param(s, store, q, P_ENV2_DEC, fw_setting(store, P_ENV2_DEC));
    int u = fw_setting(store, P_ENV2_SUS);
    int r = mod_param(s, store, q, P_ENV2_REL, fw_setting(store, P_ENV2_REL));
    int lp = fw_setting(store, P_ENV2_LOOP);
    int sy = fw_setting(store, P_ENV2_SYNC);
    c->atk  = (uint16_t)a;
    c->dec  = (uint16_t)d;
    c->sus  = (uint16_t)(u < 0 ? 0 : (u > 1000 ? 1000 : u));
    c->rel  = (uint16_t)r;
    c->loop = (uint8_t)(lp ? 1 : 0);
    c->sync = (uint8_t)(sy ? 1 : 0);
}

/* Refresh one pad's Env 2 settings per audio block and advance all active Env 2 voices. */
void env2_block_tick_b2(struct env2_state *s, uint8_t *engine, uint32_t now)
{
    s->engine = (uint32_t)(uintptr_t)engine;
    rack_audio_tick((uint8_t *)s - ENV2_OFFSET, engine);
    uint32_t step = now - s->last_clock;
    s->last_clock = now;
    if (step > 4800u)
        step = 0u;
    refresh_pad_cfg(s, s->scan++ & 15u);
    if (!step)
        return;
    for (unsigned p = 0; p < ENV2_PADS; p++) {
        for (unsigned vi = 0; vi < ENV2_VOICES; vi++) {
            struct env2_voice *v = &s->v[p][vi];
            if (v->stage == ENV2_IDLE)
                continue;
            if (v->gate && v->_hdr) {
                uint8_t st = *(const uint8_t *)((uintptr_t)v->_hdr + 0x2cu);
                if (st == 4u || st == 0u)
                    env2_voice_release_b2(s, p, vi);
            }
            env2_voice_tick_b2(s, p, vi, step);
        }
    }
}

/* the pad's settings, or on the drum rack those of the voice's slot (rack.h) */
static const struct env2_cfg *voice_cfg(struct env2_state *s, unsigned p, const struct env2_voice *v, struct env2_cfg *own)
{
    if (sk_env2((uint8_t *)s - ENV2_OFFSET, p, (unsigned)(v - s->v[p]), own))
        return own;
    return rack_env2((uint8_t *)s - ENV2_OFFSET, p, (const uint8_t *)(uintptr_t)v->_hdr, own) ? own : &s->cfg[p];
}

void env2_voice_start_b2(struct env2_state *s, unsigned p, unsigned vi)
{
    refresh_pad_cfg(s, p);
    struct env2_voice *v = &s->v[p][vi];
    struct env2_cfg own;
    const struct env2_cfg *c = voice_cfg(s, p, v, &own);
    v->gate = 1;
    v->phase = 0.0f;
    v->start_lvl = 0.0f;
    if (c->atk == 0u || (c->sync && raw_to_sync_idx(c->atk) == 0u)) {
        v->level = 1.0f;
        v->stage = ENV2_DEC;
    } else {
        v->level = 0.0f;
        v->stage = ENV2_ATK;
    }
}

void env2_voice_release_b2(struct env2_state *s, unsigned p, unsigned vi)
{
    struct env2_voice *v = &s->v[p][vi];
    if (v->stage == ENV2_IDLE || v->stage == ENV2_REL)
        return;
    v->gate = 0;
    v->start_lvl = v->level;
    v->phase = 0.0f;
    v->stage = ENV2_REL;
}

void env2_voice_tick_b2(struct env2_state *s, unsigned p, unsigned vi, uint32_t frames)
{
    struct env2_voice *v = &s->v[p][vi];
    if (v->stage == ENV2_IDLE)
        return;
    struct env2_cfg own;
    const struct env2_cfg *c = voice_cfg(s, p, v, &own);
    float sus = (float)c->sus * 0.001f;
    float df = (float)frames;

    if (v->stage == ENV2_ATK) {
        float dur = stage_samples(c->atk, c->sync, s->bpm);
        v->phase += df / dur;
        if (v->phase >= 1.0f) {
            v->phase = 0.0f;
            v->level = 1.0f;
            v->stage = ENV2_DEC;
        } else {
            float inv = 1.0f - v->phase;
            float curve = 1.0f - inv * inv * inv;   /* exponential attack */
            v->level = v->start_lvl + (1.0f - v->start_lvl) * curve;
        }
    } else if (v->stage == ENV2_DEC) {
        float dur = stage_samples(c->dec, c->sync, s->bpm);
        v->phase += df / dur;
        if (v->phase >= 1.0f) {
            v->phase = 0.0f;
            v->level = sus;
            if (c->loop && v->gate) {
                v->start_lvl = sus;
                v->stage = ENV2_ATK;
            } else {
                v->stage = ENV2_SUS;
            }
        } else {
            float inv = 1.0f - v->phase;
            float curve = inv * inv * inv;          /* exponential decay */
            v->level = sus + (1.0f - sus) * curve;
        }
    } else if (v->stage == ENV2_SUS) {
        v->level = sus;
        if (c->loop && v->gate) {
            v->start_lvl = sus;
            v->phase = 0.0f;
            v->stage = ENV2_ATK;
        }
    } else if (v->stage == ENV2_REL) {
        float dur = stage_samples(c->rel, c->sync, s->bpm);
        v->phase += df / dur;
        if (v->phase >= 1.0f) {
            v->phase = 0.0f;
            v->level = 0.0f;
            v->stage = ENV2_IDLE;
        } else {
            float inv = 1.0f - v->phase;
            v->level = v->start_lvl * (inv * inv * inv);
        }
    }
}
