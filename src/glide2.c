/*
 * Glide, bank 2 half (glide.h): which pad played what, whether a note is held, and the slide a new voice starts with.
 * All of it runs in the audio task, called from the bank 1 stand-ins in glide.c only while b2_live().
 *
 *   Always  every new note slides from the pitch the pad last played (still sliding, if it was).
 *   Legato  only while another note of the pad is held (amp envelope in attack / decay / sustain at the note-on).
 * A slide takes Glide Time whatever the interval: 10 x^3 seconds for x = time / 1000 (80 ms at 200, 10 s at 1000).
 *
 * After synb0x src/glide.c, MIT, Copyright (c) 2026 Justin Joe, Copyright (c) 2026 Tony Trujillo
 * (https://github.com/rfidmusic/synb0x). Changes: the per-pad table is in the Mixer block's tail (glide.h) instead of
 * backup SRAM, 16 pads of 8 bytes instead of 20 of 16 (held / from are per note-on, in the table's header), the
 * work is in bank 2.
 */
#include "glide.h"

typedef int (*setting_fn)(const void *store, unsigned param);
#define fw_setting ((setting_fn)(0x08093e9cu | 1u))
#define APP_PADS   (0x24020088u + 0x1840u)

static struct glide_tab *tab(uint8_t *mem)
{
    struct glide_tab *g = (struct glide_tab *)GLIDE_OFFSET(mem);
    if (g->magic != GLIDE_MAGIC) {
        for (unsigned i = 0; i < GLIDE_PADS; i++) {
            g->pad[i].note = 0.0f;
            g->pad[i].voice = 0;
        }
        g->from = 0.0f;
        g->held = g->fresh = 0;
        g->magic = GLIDE_MAGIC;
    }
    return g;
}

/* The pad's id is at +0x18: bank << 16 | row << 8 | col. Row 0..3, col 0..3. */
static int pad_index(const uint8_t *pad)
{
    uint32_t id = *(const uint32_t *)(pad + 0x18);
    unsigned row = (id >> 8) & 0xff, col = id & 0xff;
    return (row < 4 && col < 4) ? (int)(row * 4 + col) : -1;
}

static const void *pad_store(const uint8_t *pad)
{
    uint32_t id = *(const uint32_t *)(pad + 0x18);
    return (const void *)(APP_PADS + ((id >> 8) & 0xff) * 0xf0u + (id & 0xff) * 0x30u);
}

/* Voices of an engine pad: pointers at pad + 0x2c, count at pad + 0x6c (at most 16) */
static int pad_has_voice(const uint8_t *pad, const uint8_t *voice)
{
    unsigned n = *(const uint32_t *)(pad + 0x6c);
    for (unsigned i = 0; i < n && i < 16; i++)
        if (((uint8_t *const *)(pad + 0x2c))[i] == voice)
            return 1;
    return 0;
}

/* Where the pad's pitch is now, in semitones: the last note plus whatever is left of its slide */
static float pad_pitch(const uint8_t *pad, const struct glide_pad *p)
{
    float v = p->note;
    const uint8_t *voice = p->voice;
    if (voice && pad_has_voice(pad, voice) && voice[0]) {
        float off = GV(voice)->offset;
        if (off > -120.0f && off < 120.0f)
            v += off;
    }
    return v;
}

/* Before the note-on: is a note of this pad held right now? Taken before the note-on, because the mono path chokes
   the held voices before starting the new one. And where the pad's pitch is now, before the note-on can recycle (and
   zero) the voice that is sliding. */
void glide2_pre(uint8_t *mem, const uint8_t *pad)
{
    int i = pad_index(pad);
    if (!mem || i < 0)
        return;
    struct glide_tab *g = tab(mem);
    unsigned n = *(const uint32_t *)(pad + 0x6c);
    unsigned held = 0;
    for (unsigned k = 0; k < n && k < 16; k++) {
        const uint8_t *v = ((uint8_t *const *)(pad + 0x2c))[k];
        if (v && v[0] && !v[0x40] && (uint8_t)(v[0x2c] - 1) < 3)    /* active, not choked, amp gate on */
            held = 1;
    }
    g->held = (uint8_t)held;
    g->from = g->pad[i].voice ? pad_pitch(pad, &g->pad[i]) : 0.0f;
    g->fresh = 1;
}

/* New voice (stock 0x0805892a) or legato retune (0x0805864c): the voice's base rate is about to become the new
   note's, so its offset starts at (where the pad's pitch was) - (the new note). Always writes both floats. */
void glide2_start(uint8_t *mem, uint8_t *voice, const uint8_t *pad, int note)
{
    int i = pad_index(pad);
    volatile struct glide_voice *gv = GV(voice);
    if (!mem || i < 0) {
        gv->offset = 0.0f;
        gv->step = 0.0f;
        return;
    }
    struct glide_tab *g = tab(mem);
    struct glide_pad *p = &g->pad[i];
    const void *store = pad_store(pad);
    int mode = fw_setting(store, P_GLIDE);
    int t = fw_setting(store, P_GLIDETIME);
    float x = (float)(t < 0 ? 0 : t > 1000 ? 1000 : t) * 0.001f;
    float seconds = 10.0f * x * x * x;
    float offset = 0.0f;
    if (p->voice && (mode == GLIDE_ALWAYS || (mode == GLIDE_LEGATO && g->held)))
        offset = (g->fresh ? g->from : pad_pitch(pad, p)) - (float)note;
    if (!(offset > -120.0f && offset < 120.0f))
        offset = 0.0f;                                   /* NaN or nonsense */
    g->fresh = 0;
    if (offset != 0.0f && seconds > 0.0f) {
        gv->offset = offset;
        gv->step = (offset < 0.0f ? -offset : offset) / (seconds * 48000.0f);
    } else {
        gv->offset = 0.0f;
        gv->step = 0.0f;
    }
    p->note = (float)note;
    p->voice = voice;
}
