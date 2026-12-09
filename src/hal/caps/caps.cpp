// SPDX-License-Identifier: MIT

#include "caps_probe.hpp"
#include "tessera/platform/platform_caps.hpp"

#include <atomic>
#include <thread>

namespace tessera::platform {

namespace {

constexpr CpuArch compiled_arch() noexcept {
#if TESSERA_ISA_FAMILY_X86
    return CpuArch::x86_64;
#elif defined(__aarch64__) || defined(_M_ARM64)
    return CpuArch::arm64;
#elif defined(__wasm__)
    return CpuArch::wasm32;
#else
    return CpuArch::unknown;
#endif
}

// Parity with the HAL: availability here means "a HAL implementation exists in this build", the
// same condition src/hal/clipboard/CMakeLists.txt uses to pick a backend.
#ifndef TESSERA_CAPS_CLIPBOARD
#define TESSERA_CAPS_CLIPBOARD 0
#endif

std::atomic<const PlatformCaps*> g_override{nullptr};
// GpuClass of the published adapter; 0 (unknown) until the backend publishes.
std::atomic<std::uint8_t> g_gpu{0};

const PlatformCaps& detected_base() noexcept {
    static const PlatformCaps caps =
        detect_platform_caps(detail::env_flag_enabled("TESSERA_FORCE_PORTABLE"));
    return caps;
}

PlatformCaps with_gpu(PlatformCaps caps) noexcept {
    caps.gpu = static_cast<GpuClass>(g_gpu.load(std::memory_order_acquire));
    return caps;
}

} // namespace

PlatformCaps detect_platform_caps(bool force_portable) {
    PlatformCaps caps;
    caps.arch = compiled_arch();
    caps.hardware_isas = detail::probe_hardware_isas();
    caps.force_portable = force_portable;
    const unsigned cores = std::thread::hardware_concurrency();
    caps.logical_cores = static_cast<std::uint16_t>(cores > 0xFFFFU ? 0xFFFFU : cores);
    caps.memory = classify_memory(detail::probe_total_memory_bytes());
    caps.clipboard = TESSERA_CAPS_CLIPBOARD != 0 ? Availability::present : Availability::absent;
    return caps;
}

PlatformCaps detected_platform_caps() noexcept {
    return with_gpu(detected_base());
}

PlatformCaps platform_caps() noexcept {
    if (const PlatformCaps* injected = g_override.load(std::memory_order_acquire)) {
        return *injected;
    }
    return detected_platform_caps();
}

bool isa_can_execute(Isa isa) noexcept {
    return platform_caps().isa_usable(isa) && detected_base().isa_usable(isa);
}

void publish_gpu_class(GpuClass gpu) noexcept {
    if (g_override.load(std::memory_order_acquire) != nullptr) {
        return;
    }
    std::uint8_t expected = 0;
    g_gpu.compare_exchange_strong(expected, static_cast<std::uint8_t>(gpu),
                                  std::memory_order_acq_rel);
}

namespace detail {

const PlatformCaps* set_platform_caps_override(const PlatformCaps* caps) noexcept {
    return g_override.exchange(caps, std::memory_order_acq_rel);
}

} // namespace detail

} // namespace tessera::platform
