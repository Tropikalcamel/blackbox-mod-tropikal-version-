/*
 * random.c - Zero-BSS PRNG for LXR-02 DSP on Blackbox Bank 2
 * Original: Copyright (C) 2012-2026 Erica Synths (GPL-3.0-only)
 */
#include "Soundengine/DSPAudio/random.h"

uint32_t GetRngValue(void)
{
    uint32_t x = *(const volatile uint32_t *)0xE0001004u; /* Cortex-M7 DWT->CYCCNT */
    x ^= x >> 16;
    x *= 0x7feb352du;
    x ^= x >> 15;
    x *= 0x846ca68bu;
    x ^= x >> 16;
    return x;
}

int16_t getRandom16(void)
{
    return (int16_t)(GetRngValue() & 0xffffu);
}

int32_t getRandom32(void)
{
    return (int32_t)GetRngValue();
}
