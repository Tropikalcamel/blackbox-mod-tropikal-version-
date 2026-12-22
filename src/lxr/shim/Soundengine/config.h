/* Blackbox Bank 2 config shim for LXR-02 DSP (retuned to 48 kHz, 32-sample sub-blocks) */
#ifndef CONFIG_SOUNDENGINE_H_
#define CONFIG_SOUNDENGINE_H_

#include <stdint.h>
#include <stddef.h>

#ifndef true
#define true 1
#endif
#ifndef false
#define false 0
#endif

#define CALC_SAMPLES_IN_INTERRUPT 0
#define USE_INTERRUPT_ONLY_DURING_SAVE_PROJ 0
#define USE_BIG_SAMPLE_BUFFER 0
#define SMOOTH_MIXER_VOL_PAN_DRIVE 1
#define UART_DEBUG_ECHO_MODE 0

#define OUTPUT_DMA_SIZE 32
#define DMA_MASK ((OUTPUT_DMA_SIZE * 2) - 1)
#define UNIT_GAIN_DRIVE 0
#define SET_PARAM_ARRAY_IN_PARSER 0
#define USE_FILTER_DRIVE 0
#define CALC_TONE_CONTROL 0
#define AMP_EG_SYNC 0
#define ENABLE_MIX_OSC 1
#define ENABLE_DRUM_SVF 1
#define EG_SPEED 1
#define PITCH_AMOUNT_FACTOR 32
#define USE_DAC2 0
#define USE_SD_CARD 0
#define INTERPOLATE_OSC 1
#define INTERPOLATE_FM_OSC 1
#define USE_BOOTLOADER 0

/* Retuned to Blackbox native 48 kHz sample rate */
#define REAL_FS  48000.0f
#define REAL_FS2 (REAL_FS / 2.0f)

#define NUM_DRUM_VOICES 3

/* Bank 2: no DTCM/ITCM linker sections */
#define INDTCM
#define INDTCMZ
#define IN_ITCM_RAM

#endif /* CONFIG_SOUNDENGINE_H_ */
