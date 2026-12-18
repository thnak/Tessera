// SPDX-License-Identifier: MIT
//
// The level carried by the OS memory-pressure hint (`OsEventType::MemoryPressure` /
// `WindowEventType::MemoryPressure`; docs/specs/os-events-v1.md section 2; ADR-138 section 9.3,
// issue #1789).
//
// The HAL value is platform-neutral and maps one-to-one onto the appfw `PressureLevel`
// (`PressureDetector` maps it directly). A source that cannot tell finer reports `Advisory`, which
// is the default of every event field carrying it.
//
// The per-platform decode helpers are pure so every rule is tested without an OS: the platform
// backends only read the raw signal and hand it over. V1 targets Windows and Linux; the Android
// and Apple decodes are here for the post-V1 backends and are documented in os-events-v1.md
// section 2.5.

#pragma once

#include <cstdint>
#include <optional>
#include <string_view>

namespace tessera::hal {

// How hard the OS says memory pressure is. Ordered: Advisory < High < Critical.
enum class MemoryPressureLevel : std::uint8_t {
    Advisory,
    High,
    Critical,
};

// The spelling for diagnostics and the harness metrics dump.
[[nodiscard]] constexpr std::string_view
memory_pressure_level_name(MemoryPressureLevel level) noexcept {
    switch (level) {
    case MemoryPressureLevel::Advisory:
        return "advisory";
    case MemoryPressureLevel::High:
        return "high";
    case MemoryPressureLevel::Critical:
        return "critical";
    }
    return "unknown";
}

// True for the enumerators this build defines; an out-of-range value decodes as Advisory.
[[nodiscard]] constexpr bool memory_pressure_level_is_known(MemoryPressureLevel level) noexcept {
    return static_cast<std::uint8_t>(level) <=
           static_cast<std::uint8_t>(MemoryPressureLevel::Critical);
}

// --- Android `onTrimMemory` (`ComponentCallbacks2`) --------------------------------------------
// The constants are the framework's `TRIM_MEMORY_*` values. Running states name live pressure;
// background/UI-hidden states name release work the OS asks for. An unknown value is Advisory (a
// source that cannot tell does not escalate).
inline constexpr int kAndroidTrimMemoryRunningModerate = 5;
inline constexpr int kAndroidTrimMemoryRunningLow = 10;
inline constexpr int kAndroidTrimMemoryRunningCritical = 15;
inline constexpr int kAndroidTrimMemoryUiHidden = 20;
inline constexpr int kAndroidTrimMemoryBackground = 40;
inline constexpr int kAndroidTrimMemoryModerate = 60;
inline constexpr int kAndroidTrimMemoryComplete = 80;

[[nodiscard]] MemoryPressureLevel android_memory_pressure_level(int trim_level) noexcept;

// --- Windows `CreateMemoryResourceNotification(LowMemoryResourceNotification)` -----------------
// The OS notification has one severity: signalled is High, not signalled is no hint.
[[nodiscard]] std::optional<MemoryPressureLevel>
windows_memory_pressure_level(bool low_memory_notified) noexcept;

// --- Apple `DISPATCH_SOURCE_TYPE_MEMORYPRESSURE` flags ----------------------------------------
// The dispatch memory-pressure event flags (`dispatch_memorypressure_flags_t` values). `WARN` maps
// to Advisory, `CRITICAL` to Critical; `NORMAL` and unknown bits are no hint.
inline constexpr std::uint32_t kAppleMemoryPressureNormal = 0x01;
inline constexpr std::uint32_t kAppleMemoryPressureWarn = 0x02;
inline constexpr std::uint32_t kAppleMemoryPressureCritical = 0x04;

[[nodiscard]] std::optional<MemoryPressureLevel>
apple_memory_pressure_level(std::uint32_t dispatch_flags) noexcept;

// --- Linux PSI (`/proc/pressure/memory`) -------------------------------------------------------
// The two resource lines the kernel publishes, in percent of stall time over the 10/60/300 second
// windows. `full` is absent when the kernel/config does not expose it (`has_full` false).
struct LinuxPsiMemorySample {
    double some_avg10 = 0.0;
    double some_avg60 = 0.0;
    double some_avg300 = 0.0;
    double full_avg10 = 0.0;
    double full_avg60 = 0.0;
    double full_avg300 = 0.0;
    bool has_some = false;
    bool has_full = false;
};

// The thresholds in percent of stall time. A non-positive threshold disables that rung.
//   Advisory  `some` avg60 at or above `advisory_some_avg60` (some tasks stalled)
//   High      `full` avg10 at or above `high_full_avg10` (every task stalled recently)
//   Critical  `full` avg60 at or above `critical_full_avg60` (sustained full stall over 60 s)
struct LinuxPsiThresholds {
    double advisory_some_avg60 = 10.0;
    double high_full_avg10 = 10.0;
    double critical_full_avg60 = 10.0;
};

// Parses the two lines of `/proc/pressure/memory` (`some ...`, `full ...`). Allocation-free and
// strict: a malformed line, a non-finite/negative average, or an empty text returns false and
// leaves `out` untouched, so a garbled read cannot fabricate pressure.
[[nodiscard]] bool parse_psi_memory(std::string_view text, LinuxPsiMemorySample& out) noexcept;

// The highest level the sample names, or nullopt when no threshold is crossed.
[[nodiscard]] std::optional<MemoryPressureLevel>
linux_psi_memory_pressure_level(const LinuxPsiMemorySample& sample,
                                const LinuxPsiThresholds& thresholds = {}) noexcept;

} // namespace tessera::hal
