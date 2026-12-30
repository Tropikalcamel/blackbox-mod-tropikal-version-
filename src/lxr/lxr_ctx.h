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

struct lxr_lfo1 {
    uint32_t phase;
    float    rnd_val;
    float    value;
    uint8_t  seeded;
    uint8_t  _pad[3];
};

union lxr_voice_u {
    DrumVoice   drum;
    SnareVoice  snare;
    CymbalVoice cymbal;
    HiHatVoice  hihat;
};

struct lxr_state {
    uint32_t magic;
    uint16_t active_mask;      /* bit q: pad q has LXR voice active and not muted */
    uint16_t _pad0;
    int16_t pad_p[16][21];     /* per-pad P_LXR_COUNT LXR knobs (0 pad-store entries!) */
    union lxr_voice_u voice[16];
    uint8_t           voice_type[16]; /* 0=uninit, 1=Drum, 4=Snare, 5=Cymbal, 6=HiHat */
    int16_t tmp[LXR_SUBBLOCK];
    /* Lock-free cross-task trigger mailbox (GUI/seq posts, audio task consumes) */
    volatile uint32_t trig_seq[16];
    volatile uint8_t  trig_note[16];
    volatile uint8_t  trig_vel[16];
    uint32_t          trig_seen[16];
    float             voice_gain[16];
    uint8_t           filt_obj[16][0x80]; /* per-pad BB 24 dB SVF + Fidelity state (filter_dsp.c) */
    struct lxr_lfo1   lfo1[16];
    uint32_t          lfo1_rng;
    float             last_vel[16];     /* 0.0f .. 1.0f */
    float             last_key[16];     /* (note - 60) / 60.0f */
    float             pad_ptch[16];     /* pad + 0x140 */
    float             pad_modw[16];     /* pad + 0x128 */
    float             pad_mvol[16];     /* pad + 0x130 */
    float             pad_mpan[16];     /* pad + 0x138 */
};

/* Pure per-voice DSP entry points: each pad owns its own union lxr_voice_u slot in SDRAM. */
void lxr_drum_init_one(DrumVoice *dv);
void lxr_drum_trigger(DrumVoice *dv, const uint8_t vol, const uint8_t note);
void lxr_drum_async(DrumVoice *dv);
void lxr_drum_sync(DrumVoice *dv, int16_t *buf, const uint8_t size);

void lxr_snare_init_one(SnareVoice *sv);
void lxr_snare_trigger(SnareVoice *sv, const uint8_t vel, const uint8_t note);
void lxr_snare_async(SnareVoice *sv);
void lxr_snare_sync(SnareVoice *sv, int16_t *buf, const uint8_t size);

void lxr_cymbal_init_one(CymbalVoice *cv);
void lxr_cymbal_trigger(CymbalVoice *cv, const uint8_t vel, const uint8_t note);
void lxr_cymbal_async(CymbalVoice *cv);
void lxr_cymbal_sync(CymbalVoice *cv, int16_t *buf, const uint8_t size);

void lxr_hihat_init_one(HiHatVoice *hv);
void lxr_hihat_trigger(HiHatVoice *hv, uint8_t vel, uint8_t isOpen, const uint8_t note);
void lxr_hihat_async(HiHatVoice *hv);
void lxr_hihat_sync(HiHatVoice *hv, int16_t *buf, const uint8_t size);

#endif /* LXR_CTX_H */
