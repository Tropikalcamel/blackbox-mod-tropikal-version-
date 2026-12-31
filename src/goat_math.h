/* GOAT's own sin / cos / exp / log: the build has no libm. Relative error about 2e-7 to 1e-6 (test_goat.py measures it). */
#ifndef GOAT_MATH_H
#define GOAT_MATH_H
#include <stdint.h>
#define G_PI  3.14159265358979f
#define G_2PI 6.28318530717959f
union g_fu { float f; uint32_t u; int32_t i; };
static inline float g_abs(float x) { return __builtin_fabsf(x); }
static inline float g_min(float a, float b) { return a < b ? a : b; }
static inline float g_max(float a, float b) { return a > b ? a : b; }
static inline float g_lim(float x, float a, float b) { return x < a ? a : x > b ? b : x; }
#ifdef __arm__
static inline float g_sqrt(float x) { float y; __asm__("vsqrt.f32 %0, %1" : "=t"(y) : "t"(x)); return y; }
static inline float g_floor(float x) { float y; __asm__("vrintm.f32 %0, %1" : "=t"(y) : "t"(x)); return y; }
#else
static inline float g_sqrt(float x) { return __builtin_sqrtf(x); }
static inline float g_floor(float x) { return __builtin_floorf(x); }
#endif
static inline float g_ceil(float x) { return -g_floor(-x); }
static inline float g_round(float x) { return g_floor(x + 0.5f); }
/* |r| <= pi/4 */
static inline float g_sinp(float r) { float z = r * r; return r + r * z * (-1.6666654611e-1f + z * (8.3321608736e-3f - z * 1.9515295891e-4f)); }
static inline float g_cosp(float r) { float z = r * r; return 1.0f - 0.5f * z + z * z * (4.166664568298827e-2f + z * (-1.388731625493765e-3f + z * 2.443315711809948e-5f)); }
static inline void g_sincos(float x, float *s, float *c)
{
    float n = g_floor(x * 0.636619772367581f + 0.5f), r = ((x - n * 1.5703125f) - n * 4.837512969970703125e-4f) - n * 7.549789948768648e-8f;
    int k = (int)n;
    float a = g_sinp(r), b = g_cosp(r);
    if (k & 1) { float t = a; a = b; b = -t; }
    if (k & 2) { a = -a; b = -b; }
    *s = a;
    *c = b;
}
static inline float g_sin(float x) { float s, c; g_sincos(x, &s, &c); return s; }
static inline float g_cos(float x) { float s, c; g_sincos(x, &s, &c); return c; }
static inline float g_tan(float x) { float s, c; g_sincos(x, &s, &c); return s / c; }
static inline float g_exp2(float x)
{
    if (x < -120.0f)
        return 0.0f;
    if (x > 120.0f)
        x = 120.0f;
    float n = g_floor(x + 0.5f), f = x - n;
    union g_fu v = { .i = ((int)n + 127) << 23 };
    return v.f * (1.0f + f * (6.931471806e-1f + f * (2.402265070e-1f + f * (5.550410866e-2f + f * (9.618129108e-3f + f * (1.333355815e-3f + f * 1.540353039e-4f))))));
}
static inline float g_exp(float x) { return g_exp2(x * 1.44269504088896f); }
static inline float g_log2(float x)                     /* x > 0 */
{
    union g_fu v = { .f = x };
    int e = (int)((v.u - 0x3f3504f3u) & 0xff800000u) >> 23;
    v.i -= e << 23;
    float s = (v.f - 1.0f) / (v.f + 1.0f), z = s * s;
    return (float)e + s * (2.885390081777927f + z * (9.61796693925976e-1f + z * (5.7707801635558531e-1f + z * (4.1219858311113e-1f + z * 3.2e-1f))));
}
static inline float g_log(float x) { return g_log2(x) * 6.93147180559945e-1f; }
static inline float g_pow(float x, float y) { return x > 0.0f ? g_exp2(y * g_log2(x)) : y == 0.0f ? 1.0f : 0.0f; }
static inline float g_tanh(float x)
{
    if (g_abs(x) < 0.05f) { float z = x * x; return x * (1.0f - z * (0.333333333f - z * 0.133333333f)); }
    if (x > 9.0f) return 1.0f;
    if (x < -9.0f) return -1.0f;
    float e = g_exp(2.0f * x);
    return (e - 1.0f) / (e + 1.0f);
}
static inline float g_atan2(float y, float x)
{
    float ax = g_abs(x), ay = g_abs(y), hi = ax > ay ? ax : ay, lo = ax > ay ? ay : ax;
    if (hi == 0.0f)
        return 0.0f;
    float t = lo / hi, off = 0.0f;
    if (t > 0.414213562f) { t = (t - 1.0f) / (t + 1.0f); off = 0.785398163397448f; }
    float z = t * t, a = off + t + t * z * (-3.33329491539e-1f + z * (1.99777106478e-1f + z * (-1.38776856032e-1f + z * 8.05374449538e-2f)));
    if (ay > ax) a = 1.57079632679490f - a;
    if (x < 0.0f) a = G_PI - a;
    return y < 0.0f ? -a : a;
}
#endif
