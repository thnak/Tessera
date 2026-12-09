// SPDX-License-Identifier: MIT

#pragma once

#include "tessera/platform/isa.hpp"

#include <cstdint>

// The capability registry (ADR-119, docs/specs/platform-caps-v1.md). Immutable facts about the
// machine the process runs on, detected once and read without allocating, kept apart from dynamic
// state (power, thermal, focus: ADR-019), which changes while the app runs.

namespace tessera::platform {

enum class CpuArch : std::uint8_t { unknown, x86_64, arm64, wasm32 };

// Ordered: a larger value is a more capable adapter, so a requirement is a minimum.
enum class GpuClass : std::uint8_t { unknown, none, software, virtual_gpu, integrated, discrete };

// Ordered the same way. Bands are of installed physical memory: low < 3 GiB, mid < 8 GiB, else
// high.
enum class MemoryClass : std::uint8_t { unknown, low, mid, high };

// A feature the platform may or may not offer. `unknown` means no detection exists yet, which is
// different from `absent`: a requirement fails on `absent` only.
enum class Availability : std::uint8_t { unknown, absent, present };

inline constexpr std::uint64_t kMemoryLowBelow = 3ULL << 30;
inline constexpr std::uint64_t kMemoryMidBelow = 8ULL << 30;

[[nodiscard]] constexpr MemoryClass classify_memory(std::uint64_t total_bytes) noexcept {
    if (total_bytes == 0) {
        return MemoryClass::unknown;
    }
    if (total_bytes < kMemoryLowBelow) {
        return MemoryClass::low;
    }
    return total_bytes < kMemoryMidBelow ? MemoryClass::mid : MemoryClass::high;
}

struct PlatformCaps {
    CpuArch arch = CpuArch::unknown;
    // What the CPU and OS can run, before build options and the portable override narrow it.
    IsaSet hardware_isas{};
    // TESSERA_FORCE_PORTABLE=1 was set: every dispatcher takes its portable path.
    bool force_portable = false;
    std::uint16_t logical_cores = 0; // 0 = unknown
    MemoryClass memory = MemoryClass::unknown;
    GpuClass gpu = GpuClass::unknown;
    Availability clipboard = Availability::unknown;
    Availability audio_output = Availability::unknown;
    Availability audio_input = Availability::unknown;
    Availability camera = Availability::unknown;

    // True when a kernel of tier `isa` may be chosen: the build carries it, the CPU has it, and
    // nothing forces the portable path. `portable` is always usable.
    [[nodiscard]] constexpr bool isa_usable(Isa isa) const noexcept {
        if (isa == Isa::portable) {
            return true;
        }
        return !force_portable && hardware_isas.has(isa) && compiled_isas().has(isa);
    }
};

// The caps every query reads: the injected ones while a test holds a ScopedPlatformCaps, otherwise
// the detected ones. The detection runs on the first call and never again; the result stays
// is done once for the process. Returned by value (a few words) so a published GPU class can never
// race a reader. No allocation, no lock after the first call.
[[nodiscard]] PlatformCaps platform_caps() noexcept;

// The real machine, ignoring any injection.
[[nodiscard]] PlatformCaps detected_platform_caps() noexcept;

// Detection with its inputs explicit, so a test can run the classification without the process
// environment. `hardware_isas` and the rest come from the platform probes.
[[nodiscard]] PlatformCaps detect_platform_caps(bool force_portable);

// Whether code may *execute* a kernel of tier `isa` now. Injected caps can narrow this and never
// widen it: a fake that claims AVX-512 on a CPU without it must not make the dispatcher run an
// instruction the CPU would trap on, so the real hardware is consulted as well.
[[nodiscard]] bool isa_can_execute(Isa isa) noexcept;

// The render backend publishes the adapter class once the device exists (the class is only known
// then). First publication wins; later ones are ignored, so the value stays immutable. A no-op
// while caps are injected.
void publish_gpu_class(GpuClass gpu) noexcept;

namespace detail {
// The testing seam (include/tessera/testing/fake_platform_caps.hpp is the supported way in).
const PlatformCaps* set_platform_caps_override(const PlatformCaps* caps) noexcept;
} // namespace detail

} // namespace tessera::platform
