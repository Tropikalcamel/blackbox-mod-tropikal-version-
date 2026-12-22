/* Freestanding STM32 HAL + Cortex-M7 DSP intrinsic shim for LXR-02 on Blackbox Bank 2 */
#ifndef LXR_SHIM_STM32F7XX_HAL_H
#define LXR_SHIM_STM32F7XX_HAL_H

#include <stdint.h>
#include <stddef.h>

typedef int RNG_HandleTypeDef;

typedef union {
    struct {
        uint32_t _reserved0 : 27;
        uint32_t Q : 1;
        uint32_t V : 1;
        uint32_t C : 1;
        uint32_t Z : 1;
        uint32_t N : 1;
    } b;
    uint32_t w;
} APSR_Type;

static inline uint32_t __CLZ(uint32_t x) { return x ? (uint32_t)__builtin_clz(x) : 32u; }
static inline uint32_t __get_APSR(void) {
#if defined(__arm__)
    uint32_t res;
    __asm__("mrs %0, apsr" : "=r"(res));
    return res;
#else
    return 0;
#endif
}

#if defined(__arm__)
static inline uint32_t __QADD16(uint32_t op1, uint32_t op2) {
    uint32_t res;
    __asm__("qadd16 %0, %1, %2" : "=r"(res) : "r"(op1), "r"(op2));
    return res;
}
static inline uint32_t __QSUB16(uint32_t op1, uint32_t op2) {
    uint32_t res;
    __asm__("qsub16 %0, %1, %2" : "=r"(res) : "r"(op1), "r"(op2));
    return res;
}
#define __SSAT(VAL, BIT) __extension__({ \
    int32_t __res, __val = (VAL); \
    __asm__("ssat %0, %1, %2" : "=r"(__res) : "I"(BIT), "r"(__val)); \
    __res; })
#else
static inline int16_t lxr_sat16(int32_t v) {
    return v > 32767 ? 32767 : (v < -32768 ? -32768 : (int16_t)v);
}
static inline uint32_t __QADD16(uint32_t op1, uint32_t op2) {
    int16_t a0 = (int16_t)(op1 & 0xffff), a1 = (int16_t)(op1 >> 16);
    int16_t b0 = (int16_t)(op2 & 0xffff), b1 = (int16_t)(op2 >> 16);
    return (uint16_t)lxr_sat16(a0 + b0) | ((uint32_t)(uint16_t)lxr_sat16(a1 + b1) << 16);
}
static inline uint32_t __QSUB16(uint32_t op1, uint32_t op2) {
    int16_t a0 = (int16_t)(op1 & 0xffff), a1 = (int16_t)(op1 >> 16);
    int16_t b0 = (int16_t)(op2 & 0xffff), b1 = (int16_t)(op2 >> 16);
    return (uint16_t)lxr_sat16(a0 - b0) | ((uint32_t)(uint16_t)lxr_sat16(a1 - b1) << 16);
}
static inline int32_t __SSAT(int32_t val, uint32_t sat) {
    int32_t max = (1 << (sat - 1)) - 1;
    int32_t min = -(1 << (sat - 1));
    return val > max ? max : (val < min ? min : val);
}
#endif

#endif
