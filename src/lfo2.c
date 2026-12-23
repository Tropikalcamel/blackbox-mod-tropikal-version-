/*
 * LFO 2 / 3, the per-block tick (3.5.q, for room in bank 1: lfo_tick was ~900 bytes of the cave). See lfo.c for what it
 * does. BANK 2: runs only from lfo_tick's stand-in in lfo.c, behind b2_live(), handed the state block. Without bank 2
 * the LFOs stand still (the pads still sound; the routed parameters keep their last value).
 */
#include <stdint.h>
#include "dyn.h"
#include "lfo.h"

#pragma GCC optimize("Os", "no-tree-loop-distribute-patterns")

#define FN(addr) ((addr) | 1u)
typedef int (*setting_fn)(const void *store, unsigned param);
#define fw_setting       ((setting_fn)FN(0x08093e9c))
#define P_LFO     0x1a9
#define APP_PADS  (0x24020088u + 0x1840u)                /* app pad stores: + row * 0xf0 + col * 0x30 */

float env2_mod_sum_b2(uint8_t *mem, const void *store, unsigned q, unsigned pid);

static const float rate_beats[RATES] = {128.0f, 64.0f, 32.0f, 16.0f, 8.0f, 4.0f,
                                        3.0f, 2.0f, 4.0f / 3.0f, 1.5f, 1.0f, 2.0f / 3.0f,
                                        0.75f, 0.5f, 1.0f / 3.0f, 0.375f, 0.25f, 1.0f / 6.0f,
                                        0.1875f, 0.125f, 1.0f / 12.0f, 0.09375f, 0.0625f, 1.0f / 24.0f};
static const float audio_hz[RATES_TOTAL - RATES] = {20.0f, 40.0f, 60.0f, 80.0f};

static inline float l_rnd(uint32_t *s)
{
    *s = *s * 1664525u + 1013904223u;
    return (float)(int32_t)*s * (1.0f / 2147483648.0f);     /* -1 .. 1 */
}

static inline float l_exp2(float x)
{
    if (x < -30.0f)
        return 0.0f;
    int i = (int)x - (x < 0.0f);
    float f = x - (float)i, p = 1.0f + f * (0.6565f + f * 0.3435f);
    union { float f; uint32_t u; } v;
    v.u = (uint32_t)(i + 127) << 23;
    return v.f * p;
}

static float shape(const struct lfo *l, uint32_t phase)
{
    float x = (float)phase * (1.0f / 4294967296.0f), y;     /* 0 .. 1 through the cycle */
    switch (l->wave) {
    case W_SAW:    return 2.0f * x - 1.0f;
    case W_REVSAW: return 1.0f - 2.0f * x;
    case W_TRI:    return x < 0.5f ? 4.0f * x - 1.0f : 3.0f - 4.0f * x;
    case W_TRIP:   return x < 0.5f ? 2.0f * x : 2.0f - 2.0f * x;
    case W_SINE:
    case W_SINEP:
        y = (float)(int32_t)phase * (1.0f / 2147483648.0f);
        y = 4.0f * y * (1.0f - (y < 0.0f ? -y : y));         /* parabola sine, starts at 0 going up */
        return l->wave == W_SINE ? y : 0.5f + 0.5f * y;
    case W_SQUARE: return x < 0.5f ? 1.0f : -1.0f;
    case W_SQRP:   return x < 0.5f ? 1.0f : 0.0f;
    case W_RANDOM: return l->from;
    case W_EXPDN:  return l_exp2(-7.2f * x);                 /* 1 -> 0, most of it early */
    case W_EXPUP:  return l_exp2(-7.2f * (1.0f - x));        /* 0 -> 1, most of it late */
    case W_DRIFT:  return l->from + (l->to - l->from) * x * x * (3.0f - 2.0f * x);
    default:       return 0.0f;
    }
}

/* lfo_tick's stand-in (lfo.c) calls this once per engine block. now: the engine's sample clock; trigs: DUCK_TRIGS, already
   taken and cleared; s: lfo_state()'s block. */
void lfo2_tick(struct lfo_state *s, uint16_t trigs, uint32_t now)
{
    uint32_t step = now - s->last;
    s->last = now;
    if (step > 4800u)
        step = 0;
    uint32_t act = s->active;
    const volatile uint8_t *lv = DYN_LXR_VOICE((uint8_t *)s - LFO_OFFSET);
    for (unsigned p = 0; p < 16; p++) {
        if (lv[p] != 0u)
            act |= 3u << (p * 2u);
    }
    if (!act)
        return;
    /* settings: one pad's worth per tick (all 16 within 85 ms), so the lookups stay cheap */
    unsigned q = s->scan++ & 15;
    const void *store = (const void *)(APP_PADS + (q >> 2) * 0xf0u + (q & 3) * 0x30u);
    for (int k = 0; k < 2; k++) {
        struct lfo *l = &s->l[q][k];
        unsigned wave = (unsigned)fw_setting(store, P_LFO + 4 * k), rate = (unsigned)fw_setting(store, P_LFO + 4 * k + 1);
        unsigned trig = (unsigned)fw_setting(store, P_LFO + 4 * k + 2), off = (unsigned)fw_setting(store, P_LFO + 4 * k + 3);
        l->wave = (uint8_t)(wave < WAVES ? wave : W_SINE);
        l->rate = (uint8_t)(rate < RATES_TOTAL ? rate : 5);
        l->trig = (uint8_t)(trig < 3 ? trig : T_FREE);
        l->offset = (off > 1000 ? 1000u : off) * 4294967u;   /* 1000 -> just under a full turn */
    }
    float per_frame = s->bpm * (4294967296.0f / (60.0f * 48000.0f));   /* phase per frame for a one-beat cycle */
    for (unsigned p = 0; p < 16; p++) {
        if (!(act >> (p * 2) & 3))
            continue;
        for (int k = 0; k < 2; k++) {
            struct lfo *l = &s->l[p][k];
            if ((trigs >> p & 1) && l->trig != T_FREE) {
                l->phase = 0;
                l->done = 0;
                l->from = l->to;
                l->to = l_rnd(&s->rng);
            } else if (!l->done) {
                const void *pstore = (const void *)(APP_PADS + (p >> 2) * 0xf0u + (p & 3) * 0x30u);
                float rmod = env2_mod_sum_b2((uint8_t *)s - LFO_OFFSET, pstore, p, P_LFO + 4u * (unsigned)k + 1u);
                float mult = rmod != 0.0f ? l_exp2(rmod * 4.0f) : 1.0f;
                float phase_per_frame = (l->rate >= RATES)
                    ? audio_hz[l->rate - RATES] * (4294967296.0f / 48000.0f)
                    : per_frame / rate_beats[l->rate];
                uint32_t inc = (uint32_t)(phase_per_frame * mult * (float)step), before = l->phase;
                l->phase += inc;
                if (l->phase < before) {                     /* a new cycle */
                    if (l->trig == T_ONCE) {
                        l->done = 1;
                        l->phase = 0xffffffffu;
                    } else {
                        l->from = l->to;
                        l->to = l_rnd(&s->rng);
                    }
                }
            }
            l->value = shape(l, l->phase + l->offset);       /* Once, finished: the phase stays at the cycle's last point */
        }
    }
}
