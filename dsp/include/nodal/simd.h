#pragma once

// AVX2 + FMA kernels for the hot loops, chosen at run time (a CPU without them, or an ARM Mac,
// runs the plain loops, which the compiler vectorises as it can). MSVC compiles the intrinsics
// in any file; GCC / Clang need the target attribute on each function.

#include <cstdint>
#include <cstdlib>

#if defined(_M_X64) || defined(__x86_64__)
#define NODAL_X64 1
#include <immintrin.h>
#if defined(_MSC_VER) && !defined(__clang__)
#include <intrin.h>
#define NODAL_AVX2_FN
#else
#include <cpuid.h>
#define NODAL_AVX2_FN __attribute__((target("avx2,fma")))
#endif
#endif

namespace nodal::simd {

// True when the CPU and the OS run AVX2 and FMA (checked once). NODAL_NO_AVX2 (environment)
// turns them off, to measure the plain loops.
inline bool avx2() {
#ifdef NODAL_X64
    static const bool ok = [] {
#if defined(_MSC_VER) && !defined(__clang__)
        int r[4];
        __cpuid(r, 0);
        if (r[0] < 7) return false;
        __cpuid(r, 1);
        const bool fma = (r[2] & (1 << 12)) != 0, osxsave = (r[2] & (1 << 27)) != 0, avx = (r[2] & (1 << 28)) != 0;
        if (!fma || !osxsave || !avx) return false;
        if ((_xgetbv(0) & 6) != 6) return false;  // the OS saves the YMM registers
        __cpuidex(r, 7, 0);
        const bool has = (r[1] & (1 << 5)) != 0;
#else
        unsigned a, b, c, d;
        if (!__get_cpuid(1, &a, &b, &c, &d)) return false;
        const bool fma = (c & (1u << 12)) != 0, osxsave = (c & (1u << 27)) != 0, avx = (c & (1u << 28)) != 0;
        if (!fma || !osxsave || !avx) return false;
        unsigned lo, hi;
        __asm__("xgetbv" : "=a"(lo), "=d"(hi) : "c"(0));
        if ((lo & 6) != 6) return false;
        if (!__get_cpuid_count(7, 0, &a, &b, &c, &d)) return false;
        const bool has = (b & (1u << 5)) != 0;
#endif
#ifdef _MSC_VER
        char* off = nullptr;
        size_t length = 0;
        const bool disabled = _dupenv_s(&off, &length, "NODAL_NO_AVX2") == 0 && off != nullptr && off[0] == '1';
        std::free(off);
#else
        const char* off = std::getenv("NODAL_NO_AVX2");
        const bool disabled = off != nullptr && off[0] == '1';
#endif
        if (disabled) return false;
        return has;
    }();
    return ok;
#else
    return false;
#endif
}

// out[i] += w * in[i]
inline void axpyPlain(float* out, const float* in, float w, int n) {
    for (int i = 0; i < n; ++i) out[i] += w * in[i];
}

#ifdef NODAL_X64
NODAL_AVX2_FN inline void axpyAvx(float* out, const float* in, float w, int n) {
    const __m256 vw = _mm256_set1_ps(w);
    int i = 0;
    for (; i + 16 <= n; i += 16) {
        _mm256_storeu_ps(out + i, _mm256_fmadd_ps(vw, _mm256_loadu_ps(in + i), _mm256_loadu_ps(out + i)));
        _mm256_storeu_ps(out + i + 8, _mm256_fmadd_ps(vw, _mm256_loadu_ps(in + i + 8), _mm256_loadu_ps(out + i + 8)));
    }
    for (; i + 8 <= n; i += 8) _mm256_storeu_ps(out + i, _mm256_fmadd_ps(vw, _mm256_loadu_ps(in + i), _mm256_loadu_ps(out + i)));
    for (; i < n; ++i) out[i] += w * in[i];
}
NODAL_AVX2_FN inline float hsum(__m256 v) {
    __m128 s = _mm_add_ps(_mm256_castps256_ps128(v), _mm256_extractf128_ps(v, 1));
    s = _mm_add_ps(s, _mm_movehl_ps(s, s));
    s = _mm_add_ss(s, _mm_shuffle_ps(s, s, 1));
    return _mm_cvtss_f32(s);
}
NODAL_AVX2_FN inline float dotAvx(const float* a, const float* b, int n) {
    __m256 s0 = _mm256_setzero_ps(), s1 = _mm256_setzero_ps();
    int i = 0;
    for (; i + 16 <= n; i += 16) {
        s0 = _mm256_fmadd_ps(_mm256_loadu_ps(a + i), _mm256_loadu_ps(b + i), s0);
        s1 = _mm256_fmadd_ps(_mm256_loadu_ps(a + i + 8), _mm256_loadu_ps(b + i + 8), s1);
    }
    float s = hsum(_mm256_add_ps(s0, s1));
    for (; i < n; ++i) s += a[i] * b[i];
    return s;
}
#endif

inline void axpy(float* out, const float* in, float w, int n) {
#ifdef NODAL_X64
    if (avx2()) return axpyAvx(out, in, w, n);
#endif
    axpyPlain(out, in, w, n);
}

inline float dot(const float* a, const float* b, int n) {
#ifdef NODAL_X64
    if (avx2()) return dotAvx(a, b, n);
#endif
    float s = 0.0f;
    for (int i = 0; i < n; ++i) s += a[i] * b[i];
    return s;
}

}  // namespace nodal::simd
