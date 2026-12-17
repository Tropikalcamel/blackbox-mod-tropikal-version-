/*
 * Glide, bank 1 half (glide.h). Registration, defaults, the thin stand-ins for the hooks, and the per-block fast path
 * that needs nothing from bank 2: with no slide running (offset 0) the reader and filter_process pass straight through.
 * The note bookkeeping is in glide2.c (bank 2).
 *
 * Mechanism after synb0x src/glide.c, MIT, Copyright (c) 2026 Justin Joe, Copyright (c) 2026 Tony Trujillo
 * (https://github.com/rfidmusic/synb0x). Permission notice: THIRD_PARTY.md.
 *
 * Hooks (patches/seqmod.py, patches/duck.py, thunks in glide_thunk.S / duck_thunk.S):
 *   0x0805892a  new voice, was `bl tune_ratio`          -> glide_start_thunk  (glide_start, then tune_ratio)
 *   0x0805864c  legato retune of a voice, same          -> glide_retune_thunk
 *   0x080570b2, 0x0805743a  the reader's 2^x (0x0805f728) -> glide_rate_thunk
 *   the eight `bl 0x08058548` note-on sites (duck.py)   -> duck_voice_start_a, which now calls glide_pre first
 *   filter_process (filter.c)                            -> glide_advance
 */
#include "b2.h"
#include "glide.h"

uint8_t *master_block(void);                      /* master.c */

typedef float (*exp2_fn)(float octaves);
typedef void (*register_num_fn)(void *table, int param, int type, const char *label, int min, int max, const char *xml);
typedef void (*register_list_fn)(void *table, int param, const char *label, const char *const *names, int count,
                                 const char *xml);
typedef void (*store_add_fn)(void *store, int param, int value);
#define fw_exp2          ((exp2_fn)(0x0805f728u | 1u))
#define fw_register_num  ((register_num_fn)(0x0808c12cu | 1u))
#define fw_register_list ((register_list_fn)(0x0808c0d8u | 1u))
#define fw_store_add     ((store_add_fn)(0x08093ef6u | 1u))
#define TYPE_PCT 8

static const char *const glide_names[GLIDE_MODES] = {"Off", "Always", "Legato"};

void glide_register(void *table)
{
    fw_register_list(table, P_GLIDE, "Glide:", glide_names, GLIDE_MODES, "glidemode");
    fw_register_num(table, P_GLIDETIME, TYPE_PCT, "Glide Time:", 0, 1000, "glidetime");
}

void glide_defaults(void *store)
{
    fw_store_add(store, P_GLIDE, GLIDE_OFF);
    fw_store_add(store, P_GLIDETIME, GLIDE_TIME_DEFAULT);
}

/* Before every sample-pad note-on: was a note of this pad held? (the mono path chokes held voices first) */
void glide_pre(const uint8_t *pad)
{
    if (b2_live())
        glide2_pre(master_block(), pad);
}

/* New voice / retune: set its slide. Without bank 2 the slide is cleared, as every note-on must write both floats. */
void glide_start(uint8_t *voice, const uint8_t *pad, int note)
{
    if (b2_live()) {
        glide2_start(master_block(), voice, pad, note);
        return;
    }
    GV(voice)->offset = 0.0f;
    GV(voice)->step = 0.0f;
}

/* The reader's 2^x (the voice is in r4 at both sites): + the slide's offset (every note-on writes it, 0 = none) */
float glide_rate(float octaves, const uint8_t *voice)
{
    return fw_exp2(octaves + GV(voice)->offset * (1.0f / 12.0f));
}

/* Once per voice per block (filter_process): the slide moves toward 0 by step x frames */
void glide_advance(uint8_t *filter_obj, int frames)
{
    volatile struct glide_voice *gv = (volatile struct glide_voice *)(filter_obj + GLIDE_FILTER_AT);
    float off = gv->offset;
    float d = gv->step * (float)frames;
    gv->offset = off > d ? off - d : off < -d ? off + d : 0.0f;
}
