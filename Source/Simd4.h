#pragma once

#include <cmath>
#if defined (__SSE2__) || defined (_M_X64)
 #include <emmintrin.h>
 #define REANIMA_SSE 1
#elif defined (__ARM_NEON) || defined (__ARM_NEON__)
 #include <arm_neon.h>
 #define REANIMA_NEON 1
#endif

// Four floats at once (23-12-2026): SSE2 on Intel, NEON on Apple's chips, plain floats elsewhere. Only what the meters
// and the limiter need.
struct Simd4
{
   #if REANIMA_SSE
    __m128 v;
    static Simd4 zero() noexcept { return { _mm_setzero_ps() }; }
    static Simd4 of (float x) noexcept { return { _mm_set1_ps (x) }; }
    static Simd4 load (const float* p) noexcept { return { _mm_loadu_ps (p) }; }
    void store (float* p) const noexcept { _mm_storeu_ps (p, v); }
    Simd4 operator+ (Simd4 o) const noexcept { return { _mm_add_ps (v, o.v) }; }
    Simd4 operator- (Simd4 o) const noexcept { return { _mm_sub_ps (v, o.v) }; }
    Simd4 operator* (Simd4 o) const noexcept { return { _mm_mul_ps (v, o.v) }; }
    Simd4 abs() const noexcept { return { _mm_andnot_ps (_mm_set1_ps (-0.0f), v) }; }
    // (with something that is not a number in b, a stays: ANA-19. Of the two, the instruction gives back the second)
    static Simd4 max (Simd4 a, Simd4 b) noexcept { return { _mm_max_ps (b.v, a.v) }; }
   #elif REANIMA_NEON
    float32x4_t v;
    static Simd4 zero() noexcept { return { vdupq_n_f32 (0.0f) }; }
    static Simd4 of (float x) noexcept { return { vdupq_n_f32 (x) }; }
    static Simd4 load (const float* p) noexcept { return { vld1q_f32 (p) }; }
    void store (float* p) const noexcept { vst1q_f32 (p, v); }
    Simd4 operator+ (Simd4 o) const noexcept { return { vaddq_f32 (v, o.v) }; }
    Simd4 operator- (Simd4 o) const noexcept { return { vsubq_f32 (v, o.v) }; }
    Simd4 operator* (Simd4 o) const noexcept { return { vmulq_f32 (v, o.v) }; }
    Simd4 abs() const noexcept { return { vabsq_f32 (v) }; }
    static Simd4 max (Simd4 a, Simd4 b) noexcept { return { vmaxnmq_f32 (a.v, b.v) }; }     // (and here the number of the two)
   #else
    float v[4];
    static Simd4 zero() noexcept { return of (0.0f); }
    static Simd4 of (float x) noexcept { return { { x, x, x, x } }; }
    static Simd4 load (const float* p) noexcept { return { { p[0], p[1], p[2], p[3] } }; }
    void store (float* p) const noexcept { for (int i = 0; i < 4; ++i) p[i] = v[i]; }
    Simd4 operator+ (Simd4 o) const noexcept { return { { v[0] + o.v[0], v[1] + o.v[1], v[2] + o.v[2], v[3] + o.v[3] } }; }
    Simd4 operator- (Simd4 o) const noexcept { return { { v[0] - o.v[0], v[1] - o.v[1], v[2] - o.v[2], v[3] - o.v[3] } }; }
    Simd4 operator* (Simd4 o) const noexcept { return { { v[0] * o.v[0], v[1] * o.v[1], v[2] * o.v[2], v[3] * o.v[3] } }; }
    Simd4 abs() const noexcept { return { { std::abs (v[0]), std::abs (v[1]), std::abs (v[2]), std::abs (v[3]) } }; }
    static Simd4 max (Simd4 a, Simd4 b) noexcept
    {
        Simd4 r = a;
        for (int i = 0; i < 4; ++i)
            r.v[i] = b.v[i] > a.v[i] ? b.v[i] : a.v[i];
        return r;
    }
   #endif

    // the largest size of n values
    static float peakOf (const float* x, int n) noexcept
    {
        Simd4 m = zero();
        int i = 0;
        for (; i + 4 <= n; i += 4)
            m = max (m, load (x + i).abs());
        float lanes[4];
        m.store (lanes);
        float top = 0.0f;
        for (float lane : lanes)
            top = lane > top ? lane : top;
        for (; i < n; ++i)
            top = std::abs (x[i]) > top ? std::abs (x[i]) : top;
        return top;
    }
};
