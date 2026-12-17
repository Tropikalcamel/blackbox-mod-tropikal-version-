/*
 * Glide (portamento) for sample and multisample pads: Off / Always / Legato and Glide Time on the pad's Conf tab.
 * Bank 1 half (glide.c, glide_thunk.S): registration, defaults, the thin hook stand-ins and the per-block fast path.
 * Bank 2 half (glide2.c): note bookkeeping and the slide's start. Design: research notes TRACE-glide-legato.md /
 * PLAN-pitch-offset-B.md; the mechanism is from synb0x src/glide.c (MIT, (c) 2026 Justin Joe, Tony Trujillo), see
 * THIRD_PARTY.md.
 *
 * A slide is two floats in the voice's filter object (voice + 0xa8 + 0x58 / + 0x5c = voice + 0x100 / + 0x104):
 *   offset  semitones from the voice's own note, moving to 0
 *   step    semitones per output frame
 * The reader adds offset / 12 octaves to the pitch it hands to stock's 2^x (FUN_0805f728, hooked at 0x080570b2 and
 * 0x0805743a); filter_process moves the offset toward 0 once per voice per block. Every note-on writes both floats
 * (0 when there is no slide), so a voice that is not told to glide plays at pitch.
 */
#ifndef GLIDE_H
#define GLIDE_H
#include <stdint.h>
#include "mix.h"

/* Free in stock 3.1.9, in Joe's beta 6 and in every id this tree uses (research 2026-12-16). The XML keys stay the
   ones synb0x and Joe's beta 6 use, so their projects keep their Glide settings. */
#define P_GLIDE      0x16c
#define P_GLIDETIME  0x16e
#define GLIDE_OFF    0
#define GLIDE_ALWAYS 1
#define GLIDE_LEGATO 2
#define GLIDE_MODES  3
#define GLIDE_TIME_DEFAULT 200

#define GLIDE_PADS   16               /* row * 4 + col, as the Mixer's cue bits (mix.h) */

/* Per-pad table: the spare tail of mix.h's block (MIX_BYTES 0xc00, mix_state 0xb5c). No room anywhere else:
   dyn.h's DYN_END must not grow. */
#define GLIDE_AT       0xb60u
#define GLIDE_MAGIC    0x474c4433u    /* "GLD3" */

struct glide_pad {
    float note;                       /* the last note's own pitch, semitones */
    uint8_t *voice;                   /* the voice that played it (its offset is where the pad's pitch is now) */
};
struct glide_tab {
    uint32_t magic;
    struct glide_pad pad[GLIDE_PADS];
    float from;                       /* the pad's pitch just before this note-on (glide2_pre) */
    uint8_t held;                     /* a note of this pad was held at that moment */
    uint8_t fresh;                    /* `from` is valid for the next glide2_start */
    uint8_t _r[2];
};                                    /* a pad has played a note once its `voice` is not 0 */
#define GLIDE_OFFSET(mem) ((mem) + MIX_OFFSET + GLIDE_AT)
_Static_assert(sizeof(struct mix_state) <= GLIDE_AT, "glide's table starts behind the Mixer's state");
_Static_assert(GLIDE_AT + sizeof(struct glide_tab) <= MIX_BYTES, "glide's table ends inside the Mixer's block");

/* The slide: in the voice's filter object, at +0x58 (voice +0x100) */
struct glide_voice {
    float offset;
    float step;
};
#define GLIDE_FILTER_AT 0x58u
#define GLIDE_VOICE_AT  (0xa8u + GLIDE_FILTER_AT)
#define GV(voice) ((volatile struct glide_voice *)((uint8_t *)(voice) + GLIDE_VOICE_AT))

/* bank 1 (glide.c) */
void glide_register(void *table);
void glide_defaults(void *store);
void glide_pre(const uint8_t *pad);                           /* before every sample-pad note-on (duck_thunk.S) */
void glide_start(uint8_t *voice, const uint8_t *pad, int note);    /* new voice or retune (glide_thunk.S), then tune_ratio */
float glide_rate(float octaves, const uint8_t *voice);       /* the reader's 2^x */
void glide_advance(uint8_t *filter_obj, int frames);          /* once per voice per block (filter_process) */

/* bank 2 (glide2.c): call only when b2_live(); mem = master_block() (bank 2 must not call the cave), 0 = clear the slide */
void glide2_pre(uint8_t *mem, const uint8_t *pad);
void glide2_start(uint8_t *mem, uint8_t *voice, const uint8_t *pad, int note);

#endif
