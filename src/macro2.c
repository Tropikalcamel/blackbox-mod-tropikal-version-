/*
 * Macros, bank 2 half (Roi 2026-12-09). Calls stock firmware only, never the cave (bank 1).
 *
 * macro_feed: Macro 1 .. 8 as modulation sources (M1, macro.h). Every audio block, each macro's value in the song
 * cell (0 .. 1000) goes into its engine source object as 0 .. 1.0, as duck.c feeds mod1 .. mod4. Reading the song
 * cell from the audio task is what mix2.c's phones already do (fw_setting on MIX_CELL); a project load or a knob
 * turn shows on the next block. While a morph is on (macro.h) it also moves the values, and the source gets the
 * exact value, not the 0.1 % step the song cell holds.
 *
 * The audio task preempts the GUI and the load, so its find-and-write in the song cell (fw_set) is never cut in two
 * by them; the other way round, a value they change under it is seen as "not what I wrote" and left alone.
 */
#include <stdint.h>

#include "macro.h"
#include "mix.h"

#define FN(addr) ((addr) | 1u)
typedef int (*setting_fn)(const void *store, unsigned param);
typedef void (*set_fn)(void *store, unsigned param, int value);
#define fw_setting ((setting_fn)FN(0x08093e9c))
#define fw_set     ((set_fn)FN(0x08093ecc))          /* a no-op for an id the store does not have */

#define LFO_BPM_AT (0x56800u + 0x37800u + 4u)        /* lfo.c's struct lfo_state .bpm: the song's tempo (comp.c) */
#define RATE       48000.0f

static const uint16_t feed_id[MACROS] = {P_MACRO1, P_MACRO2, P_MACRO3, P_MACRO4,
                                         P_MACRO5, P_MACRO6, P_MACRO7, P_MACRO8};
static const uint16_t feed_obj[MACROS] = {MACRO_SRC_OBJS};

static int value(int i)
{
    int v = fw_setting(MIX_CELL, feed_id[i]);
    return v < MACRO_MIN ? MACRO_MIN : v > MACRO_MAX ? MACRO_MAX : v;
}

struct macro_state *macro_state_of(uint8_t *mem)
{
    if (!mem)
        return 0;
    struct macro_state *s = (struct macro_state *)(mem + MACRO_OFFSET);
    if (s->magic != MACRO_MAGIC) {
        for (unsigned i = 0; i < sizeof *s / 4; i++)
            ((volatile uint32_t *)s)[i] = 0;
        s->magic = MACRO_MAGIC;
    }
    return s;
}

void macro_feed(uint8_t *engine, uint8_t *mem, uint32_t frames)
{
    struct macro_state *s = macro_state_of(mem);
    if (s) {
        if (s->seen != s->req) {                     /* a new morph, from wherever the values are now */
            s->seen = s->req;
            for (int i = 0; i < MACROS; i++)
                s->from[i] = s->last[i] = (int16_t)value(i);
            s->pos = 0.0f;
            s->hand = 0;
            s->run = 1;
        }
        if (s->run) {
            float bpm = *(const float *)(mem + LFO_BPM_AT);
            if (!(bpm > 20.0f && bpm < 400.0f))
                bpm = 120.0f;
            s->pos += (float)frames * bpm / (60.0f * RATE * s->beats);
            if (!(s->pos < 1.0f))
                s->pos = 1.0f;
        }
    }
    for (int i = 0; i < MACROS; i++) {
        int v = value(i);
        float x = (float)v;
        if (s && s->run && !(s->hand >> i & 1)) {
            if (v != s->last[i]) {
                s->hand |= (uint8_t)(1u << i);
            } else {
                x = (float)s->from[i] + (float)(s->to[i] - s->from[i]) * s->pos;
                int n = (int)(x + 0.5f);
                if (n != v) {
                    fw_set(MIX_CELL, feed_id[i], n);
                    s->last[i] = (int16_t)n;
                }
            }
        }
        *(volatile float *)(engine + feed_obj[i] + 4) = x * (1.0f / MACRO_MAX);
    }
    if (s && s->run && s->pos >= 1.0f)
        s->run = 0;
}

static const uint16_t ab_id[MACROS] = {MACRO_AB_IDS};

int macro_snap(int i, unsigned which)                /* macro i's value in A (0) / B (1), or -1: never grabbed */
{
    unsigned p = (unsigned)fw_setting(MIX_CELL, ab_id[i]);
    unsigned v = which & 1 ? p / MACRO_AB_B : p % MACRO_AB_B;
    return v > MACRO_MAX + 1 ? MACRO_MAX : (int)v - 1;
}

static uint32_t irq_off(void)
{
    uint32_t pm;
    __asm volatile("mrs %0, primask\n cpsid i" : "=r"(pm));
    return pm;
}

static void irq_restore(uint32_t pm)
{
    __asm volatile("msr primask, %0" :: "r"(pm));
}

void macro_grab(uint8_t *mem, unsigned which)
{
    (void)mem;
    for (int i = 0; i < MACROS; i++) {
        int a = macro_snap(i, 0) + 1, b = macro_snap(i, 1) + 1, v = value(i) + 1;
        fw_set(MIX_CELL, ab_id[i], which & 1 ? v * MACRO_AB_B + a : b * MACRO_AB_B + v);
    }
}

void macro_recall(uint8_t *mem, unsigned which)
{
    struct macro_state *s = macro_state_of(mem);
    uint32_t pm = irq_off();                         /* the audio task sees all eight or none */
    if (s) {
        s->seen = s->req;
        s->run = 0;
    }
    for (int i = 0; i < MACROS; i++) {
        int v = macro_snap(i, which);
        if (v >= 0)
            fw_set(MIX_CELL, feed_id[i], v);
    }
    irq_restore(pm);
}

void macro_morph(uint8_t *mem, unsigned which, float beats)
{
    struct macro_state *s = macro_state_of(mem);
    if (!s)
        return;
    uint32_t pm = irq_off();                         /* the audio task sees all of it or none */
    for (int i = 0; i < MACROS; i++) {
        int v = macro_snap(i, which);
        s->to[i] = (int16_t)(v >= 0 ? v : value(i));
    }
    s->beats = beats > MACRO_MIN_BEATS ? beats : MACRO_MIN_BEATS;
    s->run = 0;
    s->req = s->seen + 1;
    irq_restore(pm);
}
