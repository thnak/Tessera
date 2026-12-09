// SPDX-License-Identifier: MIT

#pragma once

#include "tessera/platform/platform_caps.hpp"

namespace tessera::testing {

// Replaces what platform_caps() reports for the lifetime of the object, so a test can exercise a
// low-memory phone, a CPU without AVX2 or a machine without a clipboard on any host. Not
// thread-safe to install or remove while other threads query; install before the work starts.
// It can narrow which kernels run and never widen them (platform::isa_can_execute), so a fake
// that claims AVX-512 cannot make the host execute an instruction it lacks.
class ScopedPlatformCaps {
public:
    explicit ScopedPlatformCaps(const platform::PlatformCaps& caps) noexcept
        : caps_(caps),
          previous_(platform::detail::set_platform_caps_override(&caps_)) {}
    ~ScopedPlatformCaps() {
        platform::detail::set_platform_caps_override(previous_);
    }

    ScopedPlatformCaps(const ScopedPlatformCaps&) = delete;
    ScopedPlatformCaps& operator=(const ScopedPlatformCaps&) = delete;

private:
    platform::PlatformCaps caps_;
    const platform::PlatformCaps* previous_;
};

// A deterministic baseline for tests: a mid-range x86-64 desktop with every sibling flag present.
[[nodiscard]] constexpr platform::PlatformCaps fake_desktop_caps() noexcept {
    platform::PlatformCaps caps;
    caps.arch = platform::CpuArch::x86_64;
    caps.hardware_isas = platform::IsaSet{}.with(platform::Isa::sse2).with(platform::Isa::avx2);
    caps.logical_cores = 8;
    caps.memory = platform::MemoryClass::high;
    caps.gpu = platform::GpuClass::discrete;
    caps.clipboard = platform::Availability::present;
    caps.audio_output = platform::Availability::present;
    caps.audio_input = platform::Availability::present;
    caps.camera = platform::Availability::present;
    return caps;
}

} // namespace tessera::testing
