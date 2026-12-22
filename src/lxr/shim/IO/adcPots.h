/* Stub for LXR hardware ADC faders */
#ifndef LXR_SHIM_ADCPOTS_H
#define LXR_SHIM_ADCPOTS_H
#include <stdint.h>
static inline float adcPots_getFaderVal(uint8_t idx) { (void)idx; return 1.0f; }
static inline float adc_getFaderVolume(uint8_t idx) { (void)idx; return 1.0f; }
#endif
