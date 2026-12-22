/*
 * SONG 0n7 (2026-12-22): comment only, to give bank 2 a new id (the loader had spent its two tries on 0n6).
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
#include "seqmod.h"

#define FN(addr) ((addr) | 1u)
typedef int (*setting_fn)(const void *store, unsigned param);
typedef void (*set_fn)(void *store, unsigned param, int value);
typedef void (*midi_post_fn)(void *queue, const void *msg);
#define fw_setting   ((setting_fn)FN(0x08093e9c))
#define fw_set       ((set_fn)FN(0x08093ecc))        /* a no-op for an id the store does not have */
#define fw_midi_post ((midi_post_fn)FN(0x0804f504))  /* engine MIDI queue (engine + 0x15238) */

#define SEQ_STORES   ((const uint8_t *)0x24021c88u)  /* app + 0x1c00: sequence pattern A stores */
#define APP_PADS     (0x24020088u + 0x1840u)         /* app + 0x1840: pad stores */
#define MIDI_QUEUE   (0x128e0u + 0x15238u)           /* engine + ctx(0x128e0) + queue(0x15238) */
#define MSG_CC       0x53u
#define P_SEQ_MIDICH 0x7au                           /* midiseqcellchan: sequence MIDI Out channel (0=Off, 1..16) */
#define P_FX1_SEND   0xd9u
#define P_FX2_SEND   0xdau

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

struct macro_matrix *macro_matrix_of(uint8_t *mem)
{
    if (!mem)
        return 0;
    struct macro_matrix *mm = (struct macro_matrix *)(mem + MACRO_MAT_OFFSET);
    if (mm->magic != MACRO_MAT_MAGIC) {
        for (unsigned i = 0; i < sizeof *mm / 4; i++)
            ((volatile uint32_t *)mm)[i] = 0;
        for (int i = 0; i < MACROS; i++)
            for (int j = 0; j < MACRO_SLOTS; j++)
                mm->cc_last[i][j] = -1;
        mm->magic = MACRO_MAT_MAGIC;
    }
    return mm;
}

void macro_fx_apply_b2(uint8_t *mem, uint8_t *pad, unsigned q, int cls)
{
    if (!mem || !pad || q >= 16u)
        return;
    struct macro_matrix *mm = (struct macro_matrix *)(mem + MACRO_MAT_OFFSET);
    if (mm->magic != MACRO_MAT_MAGIC)
        return;
    uint16_t bit = (uint16_t)(1u << q);
    if (!((mm->fx_active_mask | mm->fx_dirty_mask) & bit))
        return;
    const void *store = (const void *)(APP_PADS + (q >> 2) * 0xf0u + (q & 3u) * 0x30u);
    float b1 = (float)fw_setting(store, P_FX1_SEND) * 0.001f;
    float b2 = (float)fw_setting(store, P_FX2_SEND) * 0.001f;
    float v1 = b1 + mm->fx_mod[0][q];
    float v2 = b2 + mm->fx_mod[1][q];
    if (v1 < 0.0f) v1 = 0.0f; else if (v1 > 1.0f) v1 = 1.0f;
    if (v2 < 0.0f) v2 = 0.0f; else if (v2 > 1.0f) v2 = 1.0f;
    *(float *)(pad + (cls ? 0xb84u : 0x558u)) = v1;
    *(float *)(pad + (cls ? 0xb88u : 0x55cu)) = v2;
    if (!(mm->fx_active_mask & bit))
        mm->fx_dirty_mask &= (uint16_t)~bit;
}

typedef void (*xml_open_fn)(void *prn, const char *name, int compact);
typedef void (*xml_close_fn)(void *prn, int compact);
typedef void (*xml_print_fn)(void *prn, const char *fmt, ...);
typedef const void *(*xml_child_fn)(const void *node, const char *name);
typedef const void *(*xml_find_attr_fn)(const void *el, const char *name);
typedef int (*xml_query_int_fn)(const void *attr, int32_t *out);
#define fw_xml_open      ((xml_open_fn)FN(0x0804b810))
#define fw_xml_close     ((xml_close_fn)FN(0x0804b30c))
#define fw_xml_print     ((xml_print_fn)FN(0x0804b1c4))
#define fw_xml_first     ((xml_child_fn)FN(0x08049ea4))
#define fw_xml_next      ((xml_child_fn)FN(0x08049f10))
#define fw_xml_find_attr ((xml_find_attr_fn)FN(0x0804a4c4))
#define fw_xml_query_int ((xml_query_int_fn)FN(0x0804a03c))

static int xml_attr_int(const void *el, const char *name, int32_t *out)
{
    const void *a = fw_xml_find_attr(el, name);
    return a && fw_xml_query_int(a, out) == 0;
}

void macro_load_xml_b2(const void *session, uint8_t *mem)
{
    if (!session || !mem)
        return;
    struct macro_matrix *mm = macro_matrix_of(mem);
    if (!mm)
        return;
    mm->fx_dirty_mask |= mm->fx_active_mask;
    mm->fx_active_mask = 0;
    for (int i = 0; i < MACROS; i++) {
        for (int j = 0; j < MACRO_SLOTS; j++) {
            mm->slots[i][j].dst = MACRO_DST_OFF;
            mm->slots[i][j].num = 0;
            mm->slots[i][j].amt = 0;
            mm->cc_last[i][j] = -1;
        }
    }
    const void *mat = fw_xml_first(session, "macromatrix");
    if (!mat) {
        __asm__ volatile("dmb" ::: "memory");
        return;
    }
    for (const void *el = fw_xml_first(mat, "mslot"); el; el = fw_xml_next(el, "mslot")) {
        int32_t m = 0, s = 0, d = 0, n = 0, a = 0;
        if (!xml_attr_int(el, "m", &m) || !xml_attr_int(el, "s", &s) ||
            !xml_attr_int(el, "d", &d) || !xml_attr_int(el, "n", &n) ||
            !xml_attr_int(el, "a", &a))
            continue;
        if (m < 0 || m >= MACROS || s < 0 || s >= MACRO_SLOTS)
            continue;
        if (d < MACRO_DST_SEQ1 || d >= MACRO_DST_COUNT)
            continue;
        if (d <= MACRO_DST_SEQ16) {
            if (n < 0) n = 0; else if (n > 127) n = 127;
            if (a < 0) a = 0; else if (a > MACRO_MAX) a = MACRO_MAX;
        } else {
            if (n < 0) n = 0; else if (n > 15) n = 15;
            if (a < -MACRO_MAX) a = -MACRO_MAX; else if (a > MACRO_MAX) a = MACRO_MAX;
        }
        mm->slots[m][s].num = (uint8_t)n;
        mm->slots[m][s].amt = (int16_t)a;
        __asm__ volatile("dmb" ::: "memory");
        mm->slots[m][s].dst = (uint8_t)d;
    }
    __asm__ volatile("dmb" ::: "memory");
}

void macro_save_xml_b2(void *prn, uint8_t *mem)
{
    if (!prn || !mem)
        return;
    const struct macro_matrix *mm = (const struct macro_matrix *)(mem + MACRO_MAT_OFFSET);
    if (mm->magic != MACRO_MAT_MAGIC)
        return;
    int any = 0;
    for (int i = 0; i < MACROS && !any; i++)
        for (int j = 0; j < MACRO_SLOTS; j++)
            if (mm->slots[i][j].dst != MACRO_DST_OFF) { any = 1; break; }
    if (!any)
        return;
    fw_xml_open(prn, "macromatrix", 0);
    for (int i = 0; i < MACROS; i++) {
        for (int j = 0; j < MACRO_SLOTS; j++) {
            const struct macro_slot *sl = &mm->slots[i][j];
            if (sl->dst == MACRO_DST_OFF)
                continue;
            fw_xml_open(prn, "mslot", 0);
            fw_xml_print(prn, " m=\"%d\" s=\"%d\" d=\"%d\" n=\"%d\" a=\"%d\"",
                         i, j, (int)sl->dst, (int)sl->num, (int)sl->amt);
            fw_xml_close(prn, 0);
        }
    }
    fw_xml_close(prn, 0);
}

void macro_cc_flush_b2(uint8_t *mem, void *midi_q)
{
    if (!mem || !midi_q)
        return;
    struct macro_matrix *mm = macro_matrix_of(mem);
    if (!mm)
        return;
    for (int i = 0; i < MACROS; i++) {
        float norm = (float)value(i) * (1.0f / MACRO_MAX);
        for (int j = 0; j < MACRO_SLOTS; j++) {
            uint8_t dst = mm->slots[i][j].dst;
            if (dst < MACRO_DST_SEQ1 || dst > MACRO_DST_SEQ16)
                continue;
            uint8_t num = mm->slots[i][j].num;
            int16_t amt = mm->slots[i][j].amt;
            int a = amt < 0 ? 0 : amt > MACRO_MAX ? MACRO_MAX : amt;
            int cc = (int)(norm * (float)a * (127.0f / MACRO_MAX) + 0.5f);
            if (cc < 0) cc = 0; else if (cc > 127) cc = 127;
            if (cc != mm->cc_last[i][j]) {
                mm->cc_last[i][j] = (int8_t)cc;
                unsigned sq = (unsigned)(dst - MACRO_DST_SEQ1);
                uint32_t port = 0u;
                int ch = -1;
                /* First: read port & channel from the live engine seq object (same source as Bank/PGM in seqcore.c) */
                const seqmod_state_t *sm = (const seqmod_state_t *)(mem + (0x56800u + 0x3e110u));
                if (sm->magic) {
                    for (int k = 0; k < LANES; k++) {
                        const uint8_t *sqp = sm->last[k].seq;
                        if (!sqp)
                            continue;
                        uint32_t cid = *(const uint32_t *)(sqp + 0x18u);
                        unsigned idx = ((cid >> 8) & 3u) * 4u + (cid & 3u);
                        if (idx == sq && sqp[0x44u]) {
                            port = sqp[0x68u];
                            ch = (int)sqp[0x69u];        /* 0..15 */
                            break;
                        }
                    }
                }
                /* Fallback: read sequence store (0x7a = midiseqcellchan, 0x6b = midioutchan, 1..16 -> 0..15) */
                if (ch < 0) {
                    const void *st = SEQ_STORES + (sq >> 2) * 0x370u + (sq & 3u) * 0xb0u;
                    int s_ch = fw_setting(st, P_SEQ_MIDICH);
                    if (s_ch < 1 || s_ch > 16)
                        s_ch = fw_setting(st, 0x6bu);
                    if (s_ch >= 1 && s_ch <= 16)
                        ch = s_ch - 1;
                }
                if (ch >= 0 && ch <= 15) {
                    uint32_t msg[6] = {MSG_CC, 0u, port, (uint32_t)ch,
                                       (uint32_t)(num & 0x7fu), (uint32_t)cc << 7};
                    fw_midi_post(midi_q, msg);
                }
            }
        }
    }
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
    float mval[MACROS];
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
        float norm = x * (1.0f / MACRO_MAX);
        mval[i] = norm;
        *(volatile float *)(engine + feed_obj[i] + 4) = norm;
    }
    if (s && s->run && s->pos >= 1.0f)
        s->run = 0;

    /* Macro Matrix: FX1/FX2 pad send modulation + SEQ 1..16 MIDI CC out */
    struct macro_matrix *mm = macro_matrix_of(mem);
    if (mm) {
        for (int p = 0; p < 16; p++) {
            mm->fx_mod[0][p] = 0.0f;
            mm->fx_mod[1][p] = 0.0f;
        }
        uint16_t new_mask = 0;
        for (int i = 0; i < MACROS; i++) {
            for (int j = 0; j < MACRO_SLOTS; j++) {
                uint8_t dst = mm->slots[i][j].dst;
                uint8_t num = mm->slots[i][j].num;
                int16_t amt = mm->slots[i][j].amt;
                if (dst == MACRO_DST_FX1 || dst == MACRO_DST_FX2) {
                    unsigned p = num & 15u;
                    int fx = (dst == MACRO_DST_FX2) ? 1 : 0;
                    mm->fx_mod[fx][p] += mval[i] * (float)amt * (1.0f / MACRO_MAX);
                    if (amt != 0)
                        new_mask |= (uint16_t)(1u << p);
                }
            }
        }
        mm->fx_dirty_mask |= (uint16_t)(mm->fx_active_mask & ~new_mask);
        mm->fx_active_mask = new_mask;
    }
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
