/*
 * Pad overdrive replacement. Original 1010music Blackbox, firmware 3.1.9.
 *
 * Stock (FUN_0807081c, once per pad per block, after the pad's voices are summed): pre-gain 2^(6 x Overdrive)
 * (1x..64x) into a lopsided table curve (positive half hard-clips at 0.63, negative half never limits), then -12 dB.
 * Harsh, DC-shifted, no gentle range.
 *
 * This keeps the knob and the stock make-up gain, and replaces the curve:
 *   drive d = Overdrive 0..1 (recovered from the stock pre-gain)
 *   input gain 1 + 24 d^2 (gentle at the start of the knob, up to +28 dB)
 *   soft clip with headroom 2 - d: nearly linear at low drive, a full soft clip at the top
 *   plus k c^2 on the clipped signal, k = 0.3 x min(1, 4 d): a second harmonic (warmth) that leads at low and mid drive
 *   DC blocker (~10 Hz) for the offset the squared term leaves behind
 *   tape-style tone: one-pole low-pass that closes from open to ~7 kHz as drive rises, so heavy settings get darker
 *   level compensation 1 / sqrt(input gain)
 * Per-pad filter states live in the backup SRAM (4 KB at 0x38800000, unused by the firmware; this bank is the first
 * 0x384 bytes, comp.c uses 0x38800400 on), keyed by the pad's overdrive object. Stock firmware is unaffected: the knob value is the same parameter.
 */
#include <stdint.h>

#define RCC_AHB4ENR (*(volatile uint32_t *)0x580244e0u)
#define BKPRAMEN    (1u << 28)
#define PWR_CR1     (*(volatile uint32_t *)0x58024800u)
#define DBP         (1u << 8)
#define BKPSRAM     0x38800000u

#define OD_ON    0x00            /* stock object: byte, overdrive enabled */
#define OD_PRE   0x04            /* float, 2^(6 x Overdrive) */
#define OD_MAKEUP 0x0c           /* float, stock make-up gain (applied by stock whether on or off) */

#define SLOTS 32
struct od_slot {
    const void *obj;
    float hp_x[2], hp_y[2], lp[2];
};
struct od_bank {
    uint32_t magic;
    struct od_slot slot[SLOTS];
};
#define BANK ((volatile struct od_bank *)BKPSRAM)
#define MAGIC 0x4f445631u        /* "ODV1" */
#define DC_R  0.99869f           /* one-pole DC blocker, ~10 Hz at 48 kHz */

/* Backup SRAM: clock on, backup-domain writes allowed. Also used by comp.c (which owns 0x38800400 onward). */
void bkp_enable(void)
{
    if (!(RCC_AHB4ENR & BKPRAMEN)) {
        RCC_AHB4ENR |= BKPRAMEN;
        (void)RCC_AHB4ENR;                                   /* let the clock settle before the first access */
    }
    if (!(PWR_CR1 & DBP))
        PWR_CR1 |= DBP;                                      /* backup domain writes */
}

int b2_live(void);                               /* cpu.c */
void od_drive(const uint8_t *obj, float *left, float *right, int n);   /* od_dsp.c, bank 2 */

/* Replaces both calls to the stock overdrive process (sample pads @0x08059ab6, clip / slicer pads @0x08068b12).
   The curve is in bank 2 (od_dsp.c, SEQ 0m.4); with the overdrive off, or bank 2 not paired: make-up gain only. */
void od_process(const uint8_t *obj, float *left, float *right, int n)
{
    if (obj[OD_ON] && b2_live()) {
        od_drive(obj, left, right, n);
        return;
    }
    float makeup = *(const float *)(obj + OD_MAKEUP);
    if (makeup != 1.0f)
        for (int i = 0; i < n; i++) {
            left[i] *= makeup;
            if (right)
                right[i] *= makeup;
        }
}

int pad_machine_mode(const uint8_t *pad);       /* filter.c */

/*
 * Sample pads (@0x08059ab6): the overdrive object is pad + 0x560 (FUN_080596b0 builds it as r4 + 0x560). When the pad's
 * Fidelity is a machine mode, filter.c uses the Saturation knob as the machine's input drive, so stand aside here:
 * make-up gain only, as with the overdrive off. (Clip / slicer pads keep od_process: their object's link to the pad is
 * not mapped yet.)
 */
static void od_aside(const uint8_t *obj, const uint8_t *pad, float *left, float *right, int n)
{
    if (obj && pad_machine_mode(pad)) {
        float makeup = *(const float *)(obj + OD_MAKEUP);
        if (makeup != 1.0f)
            for (int i = 0; i < n; i++) {
                left[i] *= makeup;
                if (right)
                    right[i] *= makeup;
            }
        return;
    }
    od_process(obj, left, right, n);
}

/* sample pads (@0x08059ab6): the overdrive object is the pad + 0x560 */
void od_process_a(const uint8_t *obj, float *left, float *right, int n)
{
    od_aside(obj, obj - 0x560, left, right, n);
}

/* clip / slicer pads (@0x08068b12, 3.1.U): the pad + 0xb8c (FUN_08067fa4: addw r3, r4, #0xb8c with r4 the pad) */
void od_process_b(const uint8_t *obj, float *left, float *right, int n)
{
    od_aside(obj, obj - 0xb8c, left, right, n);
}
