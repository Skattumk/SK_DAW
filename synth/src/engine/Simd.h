// SPDX-License-Identifier: AGPL-3.0-only
#pragma once

#include <cstdint>
#include <cmath>

#if defined(__SSE2__) || defined(_M_X64) || (defined(_M_IX86_FP) && _M_IX86_FP >= 2)
 #define SURR_SSE 1
 #include <emmintrin.h>
#else
 #define SURR_SSE 0
#endif

/** Four floats or integers at once. The four operators of a voice are the four lanes. */
namespace surr
{
#if SURR_SSE

struct F4
{
    __m128 v;
    F4() = default;
    F4 (__m128 x) : v (x) {}
    F4 (float x) : v (_mm_set1_ps (x)) {}
    F4 (float a, float b, float c, float d) : v (_mm_setr_ps (a, b, c, d)) {}
    static F4 load (const float* p) { return _mm_loadu_ps (p); }
    void store (float* p) const { _mm_storeu_ps (p, v); }
    friend F4 operator+ (F4 a, F4 b) { return _mm_add_ps (a.v, b.v); }
    friend F4 operator- (F4 a, F4 b) { return _mm_sub_ps (a.v, b.v); }
    friend F4 operator* (F4 a, F4 b) { return _mm_mul_ps (a.v, b.v); }
    friend F4 operator/ (F4 a, F4 b) { return _mm_div_ps (a.v, b.v); }
    F4& operator+= (F4 b) { v = _mm_add_ps (v, b.v); return *this; }
    template <int i> F4 splat() const { return _mm_shuffle_ps (v, v, _MM_SHUFFLE (i, i, i, i)); }
    float sum() const
    {
        const __m128 h = _mm_add_ps (v, _mm_movehl_ps (v, v));
        return _mm_cvtss_f32 (_mm_add_ss (h, _mm_shuffle_ps (h, h, 1)));
    }
};

struct I4
{
    __m128i v;
    I4() = default;
    I4 (__m128i x) : v (x) {}
    static I4 load (const uint32_t* p) { return _mm_loadu_si128 (reinterpret_cast<const __m128i*> (p)); }
    void store (uint32_t* p) const { _mm_storeu_si128 (reinterpret_cast<__m128i*> (p), v); }
    friend I4 operator+ (I4 a, I4 b) { return _mm_add_epi32 (a.v, b.v); }
    I4& operator+= (I4 b) { v = _mm_add_epi32 (v, b.v); return *this; }
};

/** The next random numbers (xorshift), and what they are from -1 to 1. */
inline I4 shuffleBits (I4 x)
{
    x.v = _mm_xor_si128 (x.v, _mm_slli_epi32 (x.v, 13));
    x.v = _mm_xor_si128 (x.v, _mm_srli_epi32 (x.v, 17));
    x.v = _mm_xor_si128 (x.v, _mm_slli_epi32 (x.v, 5));
    return x;
}
inline F4 bipolar (I4 x) { return _mm_mul_ps (_mm_cvtepi32_ps (x.v), _mm_set1_ps (1.0f / 2147483648.0f)); }

inline F4 min (F4 a, F4 b) { return _mm_min_ps (a.v, b.v); }
inline F4 max (F4 a, F4 b) { return _mm_max_ps (a.v, b.v); }

/** Turns cycles into a 32-bit phase that wraps round by itself. */
inline I4 toPhase (F4 cycles)
{
    const __m128 whole = _mm_cvtepi32_ps (_mm_cvtps_epi32 (cycles.v));
    return _mm_cvtps_epi32 (_mm_mul_ps (_mm_sub_ps (cycles.v, whole), _mm_set1_ps (4294967296.0f)));
}

/** sin (2 pi x) for a 32-bit phase, with an error below -110 dB. */
inline F4 sineOf (I4 phase)
{
    const __m128 x = _mm_mul_ps (_mm_cvtepi32_ps (phase.v), _mm_set1_ps (1.0f / 4294967296.0f));
    const __m128 signBit = _mm_and_ps (x, _mm_set1_ps (-0.0f));
    __m128 a = _mm_andnot_ps (_mm_set1_ps (-0.0f), x);
    a = _mm_min_ps (a, _mm_sub_ps (_mm_set1_ps (0.5f), a));
    const __m128 q = _mm_mul_ps (a, a);
    __m128 s = _mm_add_ps (_mm_set1_ps (-76.5646817f), _mm_mul_ps (q, _mm_set1_ps (39.6529171f)));
    s = _mm_add_ps (_mm_set1_ps (81.6016322f), _mm_mul_ps (q, s));
    s = _mm_add_ps (_mm_set1_ps (-41.3416647f), _mm_mul_ps (q, s));
    s = _mm_add_ps (_mm_set1_ps (6.28318516f), _mm_mul_ps (q, s));
    return _mm_xor_ps (_mm_mul_ps (a, s), signBit);
}

/** The fraction between two table points, for tables with 2^bits points. */
template <int bits> F4 fractionOf (I4 phase)
{
    const __m128i m = _mm_set1_epi32 ((1 << (32 - bits)) - 1);
    return _mm_mul_ps (_mm_cvtepi32_ps (_mm_and_si128 (phase.v, m)), _mm_set1_ps (1.0f / float (1u << (32 - bits))));
}

/** Reads p[l][i[l]] and the point after it, for the four lanes. */
inline void lookup (const float* const* p, const uint32_t* i, F4& now, F4& next)
{
    __m128 a = _mm_castsi128_ps (_mm_loadl_epi64 (reinterpret_cast<const __m128i*> (p[0] + i[0])));
    a = _mm_loadh_pi (a, reinterpret_cast<const __m64*> (p[1] + i[1]));
    __m128 b = _mm_castsi128_ps (_mm_loadl_epi64 (reinterpret_cast<const __m128i*> (p[2] + i[2])));
    b = _mm_loadh_pi (b, reinterpret_cast<const __m64*> (p[3] + i[3]));
    now = _mm_shuffle_ps (a, b, _MM_SHUFFLE (2, 0, 2, 0));
    next = _mm_shuffle_ps (a, b, _MM_SHUFFLE (3, 1, 3, 1));
}

/** Flushes numbers too small to hear to zero, because they are slow to calculate with. */
struct NoDenormals
{
    unsigned int old = _mm_getcsr();
    NoDenormals() { _mm_setcsr (old | 0x8040); }
    ~NoDenormals() { _mm_setcsr (old); }
};

#else

struct F4
{
    float v[4];
    F4() = default;
    F4 (float x) : v { x, x, x, x } {}
    F4 (float a, float b, float c, float d) : v { a, b, c, d } {}
    static F4 load (const float* p) { return { p[0], p[1], p[2], p[3] }; }
    void store (float* p) const { for (int i = 0; i < 4; ++i) p[i] = v[i]; }
    friend F4 operator+ (F4 a, F4 b) { for (int i = 0; i < 4; ++i) a.v[i] += b.v[i]; return a; }
    friend F4 operator- (F4 a, F4 b) { for (int i = 0; i < 4; ++i) a.v[i] -= b.v[i]; return a; }
    friend F4 operator* (F4 a, F4 b) { for (int i = 0; i < 4; ++i) a.v[i] *= b.v[i]; return a; }
    friend F4 operator/ (F4 a, F4 b) { for (int i = 0; i < 4; ++i) a.v[i] /= b.v[i]; return a; }
    F4& operator+= (F4 b) { *this = *this + b; return *this; }
    template <int i> F4 splat() const { return F4 (v[i]); }
    float sum() const { return (v[0] + v[2]) + (v[1] + v[3]); }
};

struct I4
{
    uint32_t v[4];
    static I4 load (const uint32_t* p) { return { { p[0], p[1], p[2], p[3] } }; }
    void store (uint32_t* p) const { for (int i = 0; i < 4; ++i) p[i] = v[i]; }
    friend I4 operator+ (I4 a, I4 b) { for (int i = 0; i < 4; ++i) a.v[i] += b.v[i]; return a; }
    I4& operator+= (I4 b) { *this = *this + b; return *this; }
};

inline I4 shuffleBits (I4 x)
{
    for (auto& v : x.v) { v ^= v << 13; v ^= v >> 17; v ^= v << 5; }
    return x;
}
inline F4 bipolar (I4 x)
{
    F4 r;
    for (int i = 0; i < 4; ++i) r.v[i] = float (int32_t (x.v[i])) * (1.0f / 2147483648.0f);
    return r;
}

inline F4 min (F4 a, F4 b) { for (int i = 0; i < 4; ++i) a.v[i] = a.v[i] < b.v[i] ? a.v[i] : b.v[i]; return a; }
inline F4 max (F4 a, F4 b) { for (int i = 0; i < 4; ++i) a.v[i] = a.v[i] > b.v[i] ? a.v[i] : b.v[i]; return a; }

inline I4 toPhase (F4 c)
{
    I4 r;
    for (int i = 0; i < 4; ++i)
        r.v[i] = uint32_t (int64_t ((double (c.v[i]) - std::floor (double (c.v[i]))) * 4294967296.0));
    return r;
}

inline F4 sineOf (I4 p)
{
    F4 r;
    for (int i = 0; i < 4; ++i)
        r.v[i] = std::sin (float (int32_t (p.v[i])) * (6.283185307f / 4294967296.0f));
    return r;
}

template <int bits> F4 fractionOf (I4 p)
{
    F4 r;
    for (int i = 0; i < 4; ++i)
        r.v[i] = float (p.v[i] & ((1u << (32 - bits)) - 1)) * (1.0f / float (1u << (32 - bits)));
    return r;
}

inline void lookup (const float* const* p, const uint32_t* i, F4& now, F4& next)
{
    for (int l = 0; l < 4; ++l) { now.v[l] = p[l][i[l]]; next.v[l] = p[l][i[l] + 1]; }
}

struct NoDenormals {};

#endif

inline float exp2f4 (float x) { return std::exp2 (x < -60.0f ? -60.0f : (x > 60.0f ? 60.0f : x)); }
inline float expNeg (float x) { return std::exp (-x); }
inline float clampf (float x, float lo, float hi) { return x < lo ? lo : (x > hi ? hi : x); }
}
