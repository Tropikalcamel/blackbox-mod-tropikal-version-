/* Freestanding math.h shim for LXR-02 DSP in Bank 2 (Cortex-M7 FPU) */
#ifndef LXR_SHIM_MATH_H
#define LXR_SHIM_MATH_H

static inline float fabsf(float x) { return x < 0.0f ? -x : x; }
static inline double fabs(double x) { return x < 0.0 ? -x : x; }

static inline float sqrtf(float x) {
    if (x <= 0.0f) return 0.0f;
#if defined(__arm__) && defined(__VFP_FP__)
    float res;
    __asm__("vsqrt.f32 %0, %1" : "=t"(res) : "t"(x));
    return res;
#else
    float g = x * 0.5f;
    for (int i = 0; i < 6; i++) g = 0.5f * (g + x / g);
    return g;
#endif
}

static inline double sqrt(double x) {
    return (double)sqrtf((float)x);
}

static inline double floor(double x) {
    long long i = (long long)x;
    return (double)(x < (double)i ? i - 1 : i);
}

static inline float fmaf(float a, float b, float c) {
    return a * b + c;
}

static inline float expf(float x) {
    /* Range-reduced Schraudolph/polynomial expf for freestanding Bank 2 */
    if (x < -80.0f) return 0.0f;
    if (x > 80.0f) return 5.54e34f;
    /* exp(x) = 2^(x / ln2) = 2^k * exp(r), |r| <= ln2/2 */
    const float inv_ln2 = 1.4426950408889634f;
    const float ln2 = 0.6931471805599453f;
    int k = (int)(x * inv_ln2 + (x >= 0.0f ? 0.5f : -0.5f));
    float r = x - (float)k * ln2;
    /* 4th-order Taylor on |r| <= 0.347 (max error < 1e-4) */
    float p = 1.0f + r * (1.0f + r * (0.5f + r * (0.16666667f + r * 0.04166667f)));
    union { uint32_t u; float f; } s;
    s.u = (uint32_t)(k + 127) << 23;
    return p * s.f;
}

#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif

#endif
