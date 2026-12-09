// SPDX-License-Identifier: MIT

#pragma once

#include <cstdint>

// Instruction-set tiers a Tessera build may carry a specialised kernel for (ADR-119). Compile
// options (TESSERA_ISA_*) decide which of them exist in a binary; the CPU decides which of those
// can run; `portable` is the reference and always exists.

// Each default is "on where the architecture has it", so a consumer that does not go through the
// project's CMake still sees every set the CPU family can offer.
#if defined(__x86_64__) || defined(_M_X64)
#define TESSERA_ISA_FAMILY_X86 1
#else
#define TESSERA_ISA_FAMILY_X86 0
#endif

#ifndef TESSERA_ISA_SSE2
#define TESSERA_ISA_SSE2 1
#endif
#ifndef TESSERA_ISA_AVX2
#define TESSERA_ISA_AVX2 1
#endif
#ifndef TESSERA_ISA_AVX512
#define TESSERA_ISA_AVX512 1
#endif
#ifndef TESSERA_ISA_NEON
#define TESSERA_ISA_NEON 1
#endif

namespace tessera::platform {

enum class Isa : std::uint8_t { portable, sse2, avx2, avx512, neon, wasm_simd128 };

inline constexpr std::uint8_t kIsaCount = 6;

[[nodiscard]] constexpr const char* isa_name(Isa isa) noexcept {
    switch (isa) {
    case Isa::portable:
        return "portable";
    case Isa::sse2:
        return "sse2";
    case Isa::avx2:
        return "avx2";
    case Isa::avx512:
        return "avx512";
    case Isa::neon:
        return "neon";
    case Isa::wasm_simd128:
        return "wasm_simd128";
    }
    return "portable";
}

// A set of instruction-set tiers: a bitmask, so a query is one AND and nothing allocates.
class IsaSet {
public:
    constexpr IsaSet() noexcept = default;

    [[nodiscard]] static constexpr IsaSet of(Isa isa) noexcept {
        return IsaSet{static_cast<std::uint8_t>(1U << static_cast<std::uint8_t>(isa))};
    }

    [[nodiscard]] constexpr bool has(Isa isa) const noexcept {
        return (bits_ & (1U << static_cast<std::uint8_t>(isa))) != 0;
    }
    [[nodiscard]] constexpr IsaSet with(Isa isa) const noexcept {
        return IsaSet{static_cast<std::uint8_t>(bits_ | of(isa).bits_)};
    }
    [[nodiscard]] constexpr IsaSet intersect(IsaSet other) const noexcept {
        return IsaSet{static_cast<std::uint8_t>(bits_ & other.bits_)};
    }
    // Sets in `required` that are not in this one.
    [[nodiscard]] constexpr IsaSet missing(IsaSet required) const noexcept {
        return IsaSet{static_cast<std::uint8_t>(required.bits_ & ~bits_)};
    }
    [[nodiscard]] constexpr bool empty() const noexcept {
        return bits_ == 0;
    }
    [[nodiscard]] constexpr std::uint8_t bits() const noexcept {
        return bits_;
    }

    friend constexpr bool operator==(IsaSet, IsaSet) noexcept = default;

private:
    explicit constexpr IsaSet(std::uint8_t bits) noexcept
        : bits_(bits) {}

    std::uint8_t bits_ = 0;
};

// The tiers this binary was built with kernels for: the architecture family, narrowed by the
// TESSERA_ISA_* options. `portable` is not listed: it is not a tier a build can drop.
[[nodiscard]] constexpr IsaSet compiled_isas() noexcept {
    IsaSet set;
#if TESSERA_ISA_FAMILY_X86
    if constexpr (TESSERA_ISA_SSE2 != 0) {
        set = set.with(Isa::sse2);
    }
    if constexpr (TESSERA_ISA_AVX2 != 0) {
        set = set.with(Isa::avx2);
    }
    if constexpr (TESSERA_ISA_AVX512 != 0) {
        set = set.with(Isa::avx512);
    }
#endif
#if defined(__aarch64__) || defined(_M_ARM64)
    if constexpr (TESSERA_ISA_NEON != 0) {
        set = set.with(Isa::neon);
    }
#endif
#if defined(__wasm_simd128__)
    set = set.with(Isa::wasm_simd128);
#endif
    return set;
}

} // namespace tessera::platform
