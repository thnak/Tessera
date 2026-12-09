// SPDX-License-Identifier: MIT

#pragma once

#include "tessera/platform/platform_caps.hpp"

#include <cstdint>

namespace tessera::platform {

// What a service (or any consumer) needs from the machine. The defaults require nothing.
struct CapabilityRequirement {
    // Tiers that must be usable. Rarely needed: a kernel with a portable path should not require
    // a tier; this is for code that has no portable fallback.
    IsaSet isas{};
    GpuClass min_gpu = GpuClass::none;
    MemoryClass min_memory = MemoryClass::unknown;
    bool clipboard = false;
    bool audio_output = false;
    bool audio_input = false;
    bool camera = false;
};

// Which parts of a requirement a caps value does not meet, as a bit set (one bit per field).
enum class CapabilityGap : std::uint8_t {
    isa = 1U << 0,
    gpu = 1U << 1,
    memory = 1U << 2,
    clipboard = 1U << 3,
    audio_output = 1U << 4,
    audio_input = 1U << 5,
    camera = 1U << 6,
};

[[nodiscard]] constexpr bool has_gap(std::uint8_t gaps, CapabilityGap gap) noexcept {
    return (gaps & static_cast<std::uint8_t>(gap)) != 0;
}

// `unknown` passes: a fact that is not detected yet cannot be proven missing, and the consumer
// still handles a runtime failure. Only `absent`, an adapter class below the minimum, or a tier
// that is not usable fails.
[[nodiscard]] constexpr std::uint8_t capability_gaps(const PlatformCaps& caps,
                                                     const CapabilityRequirement& need) noexcept {
    std::uint8_t gaps = 0;
    const auto set = [&](bool failed, CapabilityGap gap) {
        gaps = static_cast<std::uint8_t>(gaps | (failed ? static_cast<std::uint8_t>(gap) : 0U));
    };
    bool isa_missing = false;
    for (std::uint8_t i = 0; i < kIsaCount; ++i) {
        const auto isa = static_cast<Isa>(i);
        isa_missing = isa_missing || (need.isas.has(isa) && !caps.isa_usable(isa));
    }
    set(isa_missing, CapabilityGap::isa);
    set(caps.gpu != GpuClass::unknown && need.min_gpu != GpuClass::unknown &&
            caps.gpu < need.min_gpu,
        CapabilityGap::gpu);
    set(caps.memory != MemoryClass::unknown && caps.memory < need.min_memory,
        CapabilityGap::memory);
    set(need.clipboard && caps.clipboard == Availability::absent, CapabilityGap::clipboard);
    set(need.audio_output && caps.audio_output == Availability::absent,
        CapabilityGap::audio_output);
    set(need.audio_input && caps.audio_input == Availability::absent, CapabilityGap::audio_input);
    set(need.camera && caps.camera == Availability::absent, CapabilityGap::camera);
    return gaps;
}

[[nodiscard]] constexpr bool satisfies(const PlatformCaps& caps,
                                       const CapabilityRequirement& need) noexcept {
    return capability_gaps(caps, need) == 0;
}

} // namespace tessera::platform
