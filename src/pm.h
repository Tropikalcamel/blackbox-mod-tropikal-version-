/*
 * Shared physical-modelling heap pool (DYN_PM): GOAT, Lotar, and future PM engines
 * share one 4-voice pool, one 16-pad union, and one 64-file / 128 KB WAV pulse bank.
 * Bank 2 only; zero calls into Bank 1; zero permanent DYN_END growth.
 */
#ifndef PM_H
#define PM_H
#include <stdint.h>
#include "dyn.h"
#include "goat.h"
#include "lotar.h"

#define PM_MAGIC  0x4b4e4250u     /* "PBNK" */
#define PM_VOICES 4u

union pm_pad {
    struct goat_pad  g;           /* offset 0 = struct goat_patch p */
    struct lotar_pad l;           /* offset 0 = struct lotar_patch p */
};

union pm_voice {
    struct goat_voice  g;
    struct lotar_voice l;
};

struct pm_bank {
    uint32_t magic, rng, seed, age;
    union pm_pad pad[16];
    float fade[16][GOAT_FADE];
    uint32_t fading;              /* bit per pad: fade[] holds the tail of a cut hit */
    union pm_voice v[PM_VOICES];
    volatile uint8_t pick[16][GOAT_STROKES];   /* GOAT: strokes 0..3; Lotar: slot 0 */
    struct goat_file file[GOAT_FILES];         /* 64 WAV pulses shared across all PM engines */
    struct { volatile float xln, xst, xsp, e; } sum[16][GOAT_STROKES];
    int16_t pcm[GOAT_PCM];                     /* 128 KB PCM pool shared across all PM engines */
    uint8_t pad_kind[16];                      /* 0 = empty, GOAT_MODEL, LOTAR_MODEL */
    uint8_t v_kind[PM_VOICES];                 /* 0 = free, GOAT_MODEL, LOTAR_MODEL */
};
_Static_assert(sizeof(struct pm_bank) <= DYN_PM_BYTES, "pm_bank exceeds DYN_PM_BYTES");

/* Bank 2 (pm.c) */
extern const float pm_sin_tab[1025];
struct pm_bank *pm_of(uint8_t *mem);
void pm_start(struct pm_bank *b);
void pm_voice_cut(struct pm_bank *b, unsigned idx);
unsigned pm_voice_take(struct pm_bank *b, unsigned q, int voices, uint8_t kind);
void pm_quiet(struct pm_bank *b, unsigned q, uint8_t kind);
void pm_fade_add(struct pm_bank *b, unsigned q, float gain, float *l, float *r, int n);

#endif
