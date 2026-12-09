// SPDX-License-Identifier: MIT

#include "downscale_kernels.hpp"

#if TESSERA_DOWNSCALE_X86

#include <immintrin.h>

// GCC and Clang need the target on the function to use the intrinsics without a global -mavx2;
// MSVC compiles them as they are. Dispatch (downscale_kernels.cpp) only calls a kernel the CPU has,
// as reported by the capability registry (src/hal/caps), which also owns the CPUID/XGETBV probe.
#if defined(__GNUC__) || defined(__clang__)
#define TESSERA_TARGET(features) __attribute__((target(features)))
#else
#define TESSERA_TARGET(features)
#endif

namespace tessera::rendering::image {

// Accumulate helpers are named functions carrying the same target as their kernels: a lambda inside
// a target-attributed function does not inherit the target on GCC, so the intrinsics it calls
// cannot be inlined into it and the build fails ("target specific option mismatch").
namespace {

#if TESSERA_ISA_SSE2
void add_u32x4(std::uint32_t* plane, __m128i value) {
    auto* p = reinterpret_cast<__m128i*>(plane);
    _mm_storeu_si128(p, _mm_add_epi32(_mm_loadu_si128(p), value));
}

#endif

#if TESSERA_ISA_AVX2
TESSERA_TARGET("avx2")
void add_u32x8(std::uint32_t* plane, __m256i value) {
    auto* p = reinterpret_cast<__m256i*>(plane);
    _mm256_storeu_si256(p, _mm256_add_epi32(_mm256_loadu_si256(p), value));
}

#endif

#if TESSERA_ISA_AVX512
TESSERA_TARGET("avx512f,avx512bw")
void add_u32x16(std::uint32_t* plane, __m512i value) {
    _mm512_storeu_si512(plane, _mm512_add_epi32(_mm512_loadu_si512(plane), value));
}

#endif

} // namespace

// Each pixel is a 32-bit lane. A channel is at most 255, so the product of two of them is at most
// 65025 and a 16-bit multiply of lanes whose upper half is zero is exact, with a zero upper half
// again: mullo_epi16 is the cheapest exact multiply here.

#if TESSERA_ISA_SSE2
void accumulate_row_sse2(const std::uint8_t* rgba_row, std::uint32_t* planes, std::size_t stride,
                         std::size_t pixels) {
    std::uint32_t* const pr = planes;
    std::uint32_t* const pg = planes + stride;
    std::uint32_t* const pb = planes + 2 * stride;
    std::uint32_t* const pa = planes + 3 * stride;
    const __m128i mask = _mm_set1_epi32(0xFF);
    std::size_t i = 0;
    for (; i + 4 <= pixels; i += 4) {
        const __m128i v = _mm_loadu_si128(reinterpret_cast<const __m128i*>(rgba_row + i * 4));
        const __m128i a = _mm_srli_epi32(v, 24);
        const __m128i r = _mm_and_si128(v, mask);
        const __m128i g = _mm_and_si128(_mm_srli_epi32(v, 8), mask);
        const __m128i b = _mm_and_si128(_mm_srli_epi32(v, 16), mask);
        add_u32x4(pr + i, _mm_mullo_epi16(r, a));
        add_u32x4(pg + i, _mm_mullo_epi16(g, a));
        add_u32x4(pb + i, _mm_mullo_epi16(b, a));
        add_u32x4(pa + i, a);
    }
    accumulate_row_scalar(rgba_row, planes, stride, i, pixels);
}

#endif

#if TESSERA_ISA_AVX2
TESSERA_TARGET("avx2")
void accumulate_row_avx2(const std::uint8_t* rgba_row, std::uint32_t* planes, std::size_t stride,
                         std::size_t pixels) {
    std::uint32_t* const pr = planes;
    std::uint32_t* const pg = planes + stride;
    std::uint32_t* const pb = planes + 2 * stride;
    std::uint32_t* const pa = planes + 3 * stride;
    const __m256i mask = _mm256_set1_epi32(0xFF);
    std::size_t i = 0;
    for (; i + 8 <= pixels; i += 8) {
        const __m256i v = _mm256_loadu_si256(reinterpret_cast<const __m256i*>(rgba_row + i * 4));
        const __m256i a = _mm256_srli_epi32(v, 24);
        const __m256i r = _mm256_and_si256(v, mask);
        const __m256i g = _mm256_and_si256(_mm256_srli_epi32(v, 8), mask);
        const __m256i b = _mm256_and_si256(_mm256_srli_epi32(v, 16), mask);
        add_u32x8(pr + i, _mm256_mullo_epi16(r, a));
        add_u32x8(pg + i, _mm256_mullo_epi16(g, a));
        add_u32x8(pb + i, _mm256_mullo_epi16(b, a));
        add_u32x8(pa + i, a);
    }
    accumulate_row_scalar(rgba_row, planes, stride, i, pixels);
}

#endif

#if TESSERA_ISA_AVX512
TESSERA_TARGET("avx512f,avx512bw")
void accumulate_row_avx512(const std::uint8_t* rgba_row, std::uint32_t* planes, std::size_t stride,
                           std::size_t pixels) {
    std::uint32_t* const pr = planes;
    std::uint32_t* const pg = planes + stride;
    std::uint32_t* const pb = planes + 2 * stride;
    std::uint32_t* const pa = planes + 3 * stride;
    const __m512i mask = _mm512_set1_epi32(0xFF);
    std::size_t i = 0;
    for (; i + 16 <= pixels; i += 16) {
        const __m512i v = _mm512_loadu_si512(rgba_row + i * 4);
        const __m512i a = _mm512_srli_epi32(v, 24);
        const __m512i r = _mm512_and_si512(v, mask);
        const __m512i g = _mm512_and_si512(_mm512_srli_epi32(v, 8), mask);
        const __m512i b = _mm512_and_si512(_mm512_srli_epi32(v, 16), mask);
        add_u32x16(pr + i, _mm512_mullo_epi16(r, a));
        add_u32x16(pg + i, _mm512_mullo_epi16(g, a));
        add_u32x16(pb + i, _mm512_mullo_epi16(b, a));
        add_u32x16(pa + i, a);
    }
    accumulate_row_scalar(rgba_row, planes, stride, i, pixels);
}
#endif

} // namespace tessera::rendering::image

#endif // TESSERA_DOWNSCALE_X86
