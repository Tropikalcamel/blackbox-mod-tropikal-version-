/*
 * The Synth Kit (Roi, LXR 1g): one pad that holds eight LXR sounds, next to the sample rack (rack.h); one per project.
 *
 * Underneath it is an LXR pad: DYN_LXR_VOICE of its pad is the selected slot's model (1 for an empty slot), so every screen
 * that knows LXR pads shows the selected slot, and lxr_get_param_b2 / lxr_set_param_b2 read and write that slot's knobs.
 *   - the white keys C2..C3 pick a slot, as on the sample rack; the pad itself plays slot 1; other notes are silent;
 *   - per slot: model, the LXR knobs, level, pitch, filter, resonance, Env 1, Env 2, Choke. LFO, FX and Conf are the pad's;
 *   - the slots' page, its menu, the < > selector and Keys are the sample rack's (rack.c).
 * Voices: a second struct lxr_state and struct sk_run behind the pads' one, in the DYN_LXR heap block.
 * Saved: <synkit> in preset.xml, which stock and older builds ignore (the pad is then empty).
 */
#ifndef SYNKIT_H
#define SYNKIT_H
#include <stdint.h>
#include "dyn.h"
#include "rack.h"
#include "lxr_engine.h"

#define SK_MAGIC     0x54494b53u     /* "SKIT" */

struct sk_slot {
    uint8_t model, _r;               /* 0 = empty, 1..6 as P_LXR_VOICE */
    int16_t k[P_LXR_COUNT];
    struct rack_slot s;
};

struct sk_state {
    uint32_t magic;
    volatile uint8_t pad;            /* 0..15, RACK_NONE: no Synth Kit in this project */
    volatile uint8_t sel;            /* the slot the screens show */
    volatile uint8_t cur;            /* audio task: the slot being rendered, else the last one played (the pad's mod sources) */
    uint8_t types;                   /* the list of drum types is up on the slots' page */
    struct sk_slot slot[RACK_SLOTS];
    char name[RACK_SLOTS][12];
    char load_name[16];              /* the load page's fourth choice, "Synth Kit" or "Synth pad 12" */
};
_Static_assert(sizeof(struct sk_state) <= SK_BYTES, "sk_state exceeds its part of the permanent block");
#define SK(mem)      ((struct sk_state *)((mem) + SK_OFFSET))

struct lxr_state;
struct env2_cfg;

struct sk_state *sk_get(uint8_t *mem);
static inline int sk_is(uint8_t *mem, unsigned q) { return mem && SK(mem)->magic == SK_MAGIC && SK(mem)->pad == q; }

/* GUI task */
void sk_make(uint8_t *mem, unsigned q);                 /* pad q becomes the Synth Kit, with the six types in slots 1 to 6 */
void sk_drop(uint8_t *mem);                             /* the pad is no longer one */
void sk_poll(uint8_t *mem);
void sk_select(uint8_t *mem, unsigned i);
void sk_model(uint8_t *mem, unsigned i, unsigned model); /* a slot's type: its sound starts from the defaults; 0 empties it */
void sk_copy(uint8_t *mem, unsigned to, unsigned from);
void sk_reset(uint8_t *mem);                            /* the selected slot's knobs back to the defaults, its type stays */
void sk_clear(uint8_t *mem);                            /* all slots empty (a kit file is being read) */
const char *sk_name(uint8_t *mem, unsigned i);          /* "1 DRM1", "7" */
void sk_save_xml(void *prn, uint8_t *mem);
void sk_load_xml(void *session, uint8_t *mem);

/* audio task */
void sk_note(uint8_t *mem, struct lxr_state *lst, unsigned q, unsigned note, unsigned vel, int off);
void sk_render(uint8_t *mem, struct lxr_state *lst, unsigned q, const void *store, float *l, float *r, int n);
struct lxr_state *sk_voices(struct lxr_state *lst);
int sk_env2(uint8_t *mem, unsigned p, unsigned vi, struct env2_cfg *out);

/* lxr_engine.c: one voice's settings, from a pad's store or from a slot */
struct lxr_main { int level, pitch, cut, res, atk, dec, sus, rel; };
void lxr_sync_core(uint8_t *mem, struct lxr_state *st, unsigned i, unsigned q, unsigned voice, const int16_t *pp, const void *store,
                   const struct lxr_main *m);
extern const int16_t lxr_def[P_LXR_COUNT], lxr_min[P_LXR_COUNT], lxr_max[P_LXR_COUNT];
#endif
