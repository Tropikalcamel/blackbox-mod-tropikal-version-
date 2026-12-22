/*
 * lxr_ctx.h - Full struct lxr_state definition shared by lxr_engine.c and the 4 LXR voice files
 * Lives in SDRAM (DYN_LXR dynamic heap slot). Zero .bss / zero .data in Bank 2.
 */
#ifndef LXR_CTX_H
#define LXR_CTX_H

#include <stdint.h>
#include "Soundengine/config.h"
#include "Soundengine/DSPAudio/DrumVoice.h"
#include "Soundengine/DSPAudio/Snare.h"
#include "Soundengine/DSPAudio/CymbalVoice.h"
#include "Soundengine/DSPAudio/HiHat.h"

#define LXR_SUBBLOCK 32

struct lxr_state {
    uint32_t magic;
    uint16_t active_mask;      /* bit q: pad q has LXR voice active and not muted */
    uint16_t _pad0;
    int16_t pad_p[16][19];     /* per-pad 19 LXR knobs (0 pad-store entries!) */
    DrumVoice drum[NUM_DRUM_VOICES];
    SnareVoice snare;
    CymbalVoice cymbal;
    HiHatVoice hihat;
    int16_t tmp[LXR_SUBBLOCK];
    /* Lock-free cross-task trigger mailbox (GUI/seq posts, audio task consumes) */
    volatile uint32_t trig_seq[6];
    volatile uint8_t  trig_note[6];
    volatile uint8_t  trig_vel[6];
    uint32_t          trig_seen[6];
    float             voice_gain[6];
    uint8_t           filt_obj[16][0x80]; /* per-pad BB 24 dB SVF + Fidelity state (filter_dsp.c) */
};

/* Bank 2 SDRAM context pointer: passed via lxr_set_ctx() or stored in DYN_LXR.
 * To keep 0 .bss in Bank 2, we store the 4-byte active pointer at a fixed SDRAM
 * address? No: we pass struct lxr_state *lxr_s directly into the 4 voice entry points. */
void lxr_drum_init(struct lxr_state *lxr_s);
void lxr_drum_trigger(struct lxr_state *lxr_s, const uint8_t voiceNr, const uint8_t vol, const uint8_t note);
void lxr_drum_async(struct lxr_state *lxr_s, const uint8_t voiceNr);
void lxr_drum_sync(struct lxr_state *lxr_s, const uint8_t voiceNr, int16_t *buf, const uint8_t size);

void lxr_snare_init(struct lxr_state *lxr_s);
void lxr_snare_trigger(struct lxr_state *lxr_s, const uint8_t vel, const uint8_t note);
void lxr_snare_async(struct lxr_state *lxr_s);
void lxr_snare_sync(struct lxr_state *lxr_s, int16_t *buf, const uint8_t size);

void lxr_cymbal_init(struct lxr_state *lxr_s);
void lxr_cymbal_trigger(struct lxr_state *lxr_s, const uint8_t vel, const uint8_t note);
void lxr_cymbal_async(struct lxr_state *lxr_s);
void lxr_cymbal_sync(struct lxr_state *lxr_s, int16_t *buf, const uint8_t size);

void lxr_hihat_init(struct lxr_state *lxr_s);
void lxr_hihat_trigger(struct lxr_state *lxr_s, uint8_t vel, uint8_t isOpen, const uint8_t note);
void lxr_hihat_async(struct lxr_state *lxr_s);
void lxr_hihat_sync(struct lxr_state *lxr_s, int16_t *buf, const uint8_t size);

#endif /* LXR_CTX_H */
