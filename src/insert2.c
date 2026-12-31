/*
 * The pad inserts' control tick. Bank 2 (AUT 1a; the LXR line moved the same code up in LXR 0h). One pad's settings
 * a block, read from the app's stores into the insert bank dynmem.c holds. It calls only the firmware and bank 2:
 * bank 1 hands it the bank and the permanent block (insert.c's stand-in), so test_bank2.py still holds.
 *
 * It is not in insert_dsp.c because that file is built for the Mac too and may make no firmware call.
 */
#include <stdint.h>
#include "insert.h"
#include "transient.h"

#define FN(a) ((a) | 1u)
typedef int (*setting_fn)(const void *store, unsigned param);
#define fw_setting ((setting_fn)FN(0x08093e9c))

#define APP_PADS  (0x24020088u + 0x1840u)                /* app pad stores: + row * 0xf0 + col * 0x30 */
#define APP_MUTED(q) (*(const volatile uint8_t *)(0x24020088u + 0x8a88u + ((q) >> 2) * 0x78u + ((q) & 3u) * 0x18u + 0xdu))

float env2_mod_sum_b2(uint8_t *mem, const void *store, unsigned q, unsigned pid);

static float knob(const void *store, unsigned param)
{
    int v = fw_setting(store, param);
    return (float)(v < 0 ? 0 : v > 1000 ? 1000 : v) * 0.001f;
}

static inline float clamp01(float v) { return v < 0.0f ? 0.0f : v > 1.0f ? 1.0f : v; }

void insert_tick_b2(struct ins_bank *b, uint8_t *mem)
{
    unsigned q = b->scan++ & 15;
    const void *store = (const void *)(APP_PADS + (q >> 2) * 0xf0u + (q & 3) * 0x30u);
    struct ins_set *p = &b->set[q];
    unsigned type = (unsigned)fw_setting(store, P_INS);
    if (type >= INS_TYPES)
        type = INS_OFF;
    unsigned in = (unsigned)fw_setting(store, P_INS_IN);
    /* A muted pad carries no input. Stock's mute acts on the pad's voices and the input joins the mix after them,
       so on 3.2.x muting the pad left the line sounding (reported 2026-10-11). The app's own pad record is what
       solo.c reads and writes, so MUTE, the Mixer's mute view and a solo on another pad all land here. */
    if (in >= IN_SOURCES || APP_MUTED(q))
        in = IN_OFF;
    p->input = (uint8_t)in;
    if (type == INS_OFF) {
        p->type = INS_OFF;
        b->st[q].type = INS_OFF;                             /* so it starts clean when it is switched on again */
        return;
    }
    unsigned model = 0, models = 1;
    if (type == INS_PHASER) {
        model = (unsigned)fw_setting(store, P_INS_PH);
        models = PH_MODELS;
    } else if (type == INS_FLANGER) {
        model = (unsigned)fw_setting(store, P_INS_FL);
        models = FL_MODELS;
    }
    p->model = (uint8_t)(model < models ? model : 0);        /* the Gate has only one */
    if (type == INS_TRANS) {
        int m = fw_setting(store, P_INS_TR);
        p->ts.model = (uint32_t)(m >= 0 && m < TS_MODELS ? m : TS_DIFFER);
        int a = fw_setting(store, P_INS_TR + 1), su = fw_setting(store, P_INS_TR + 2);
        p->ts.attack = (float)(a < -1000 ? -1000 : a > 1000 ? 1000 : a) * 0.001f;
        p->ts.sustain = (float)(su < -1000 ? -1000 : su > 1000 ? 1000 : su) * 0.001f;
        p->ts.speed = knob(store, P_INS_TR + 3);
        p->ts.length = knob(store, P_INS_TR + 4);
        int o = fw_setting(store, P_INS_TR + 5);
        o = o < -12000 ? -12000 : o > 12000 ? 12000 : o;
        p->ts.output = 0.5f + (float)o * (1.0f / 24082.4f);    /* transient.c: 2^((output - 0.5) x 4) */
        p->ts.mix = knob(store, P_INS_TR + 6);
        p->type = (uint8_t)type;
        return;
    }
    p->mix = knob(store, P_INS_MIX);                     /* Phaser and Flanger share this one */
    if (type != INS_GATE) {
        p->mix = clamp01(p->mix + env2_mod_sum_b2(mem, store, q, P_INS_MIX));
    }
    if (type == INS_GATE) {
        p->mix = 1.0f;                                   /* the Gate does not: the shared Mix comes up at 50 %, which
                                                            left a closed gate only 6 dB down (the first try, "not
                                                            hearing the gate"). Floor is its how-far-down knob. */
        p->thresh = knob(store, P_INS_GATE);
        p->attack = knob(store, P_INS_GATE + 1);
        p->hold = knob(store, P_INS_GATE + 2);
        p->release = knob(store, P_INS_GATE + 3);
        p->floor = knob(store, P_INS_GATE + 4);
    } else {
        p->rate = knob(store, P_INS_RATE);
        p->depth = knob(store, P_INS_RATE + 1);
                    p->depth = clamp01(p->depth + env2_mod_sum_b2(mem, store, q, P_INS_RATE + 1));
        p->manual = knob(store, P_INS_RATE + 2);
        p->fb = knob(store, P_INS_RATE + 3);
        p->spread = knob(store, P_INS_RATE + 4);
    }
    p->type = (uint8_t)type;
}
