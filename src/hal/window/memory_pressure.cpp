// SPDX-License-Identifier: MIT
//
// The per-platform memory-pressure hint decodes (docs/specs/os-events-v1.md section 2.5;
// ADR-138 section 9.3, issue #1789). Every rule is pure: the platform backends read the raw OS
// signal and pass it here, so the mapping is tested on every lane without an OS.

#include "tessera/hal/memory_pressure.hpp"

#include <charconv>
#include <cmath>
#include <string_view>

namespace tessera::hal {
namespace {

// Trims ASCII spaces at both ends; the kernel pads nothing today, but a hand-written fixture may.
[[nodiscard]] std::string_view trim_spaces(std::string_view text) noexcept {
    while (!text.empty() && text.front() == ' ') {
        text.remove_prefix(1);
    }
    while (!text.empty() && text.back() == ' ') {
        text.remove_suffix(1);
    }
    return text;
}

[[nodiscard]] bool parse_percent(std::string_view token, double& out) noexcept {
    if (token.empty()) {
        return false;
    }
    double value = 0.0;
    const auto [ptr, ec] = std::from_chars(token.data(), token.data() + token.size(), value);
    if (ec != std::errc{} || ptr != token.data() + token.size() || !std::isfinite(value) ||
        value < 0.0) {
        return false;
    }
    out = value;
    return true;
}

[[nodiscard]] bool parse_total(std::string_view token) noexcept {
    if (token.empty()) {
        return false;
    }
    std::uint64_t value = 0;
    const auto [ptr, ec] = std::from_chars(token.data(), token.data() + token.size(), value);
    return ec == std::errc{} && ptr == token.data() + token.size();
}

[[nodiscard]] bool parse_psi_line(std::string_view line, LinuxPsiMemorySample& sample) noexcept {
    const std::size_t kind_end = line.find(' ');
    if (kind_end == std::string_view::npos) {
        return false;
    }
    const std::string_view kind = line.substr(0, kind_end);
    const bool some = kind == "some";
    const bool full = kind == "full";
    if (!some && !full) {
        return false;
    }
    std::string_view rest = trim_spaces(line.substr(kind_end + 1));
    unsigned mask = 0;
    double avg10 = 0.0;
    double avg60 = 0.0;
    double avg300 = 0.0;
    while (!rest.empty()) {
        const std::size_t token_end = rest.find(' ');
        const std::string_view token =
            rest.substr(0, token_end == std::string_view::npos ? rest.size() : token_end);
        rest = token_end == std::string_view::npos ? std::string_view{}
                                                   : trim_spaces(rest.substr(token_end + 1));
        const std::size_t equals = token.find('=');
        if (equals == std::string_view::npos) {
            return false;
        }
        const std::string_view key = token.substr(0, equals);
        const std::string_view value = token.substr(equals + 1);
        if (key == "avg10") {
            if (!parse_percent(value, avg10)) {
                return false;
            }
            mask |= 1U;
        } else if (key == "avg60") {
            if (!parse_percent(value, avg60)) {
                return false;
            }
            mask |= 2U;
        } else if (key == "avg300") {
            if (!parse_percent(value, avg300)) {
                return false;
            }
            mask |= 4U;
        } else if (key == "total") {
            if (!parse_total(value)) {
                return false;
            }
        } else {
            return false;
        }
    }
    if (mask != 7U) {
        return false;
    }
    if (some) {
        sample.some_avg10 = avg10;
        sample.some_avg60 = avg60;
        sample.some_avg300 = avg300;
        sample.has_some = true;
    } else {
        sample.full_avg10 = avg10;
        sample.full_avg60 = avg60;
        sample.full_avg300 = avg300;
        sample.has_full = true;
    }
    return true;
}

[[nodiscard]] bool threshold_crossed(bool present, double value, double threshold) noexcept {
    return present && std::isfinite(value) && std::isfinite(threshold) && threshold > 0.0 &&
           value >= threshold;
}

} // namespace

MemoryPressureLevel android_memory_pressure_level(int trim_level) noexcept {
    switch (trim_level) {
    case kAndroidTrimMemoryRunningModerate:
    case kAndroidTrimMemoryUiHidden:
    case kAndroidTrimMemoryBackground:
        return MemoryPressureLevel::Advisory;
    case kAndroidTrimMemoryRunningLow:
    case kAndroidTrimMemoryModerate:
        return MemoryPressureLevel::High;
    case kAndroidTrimMemoryRunningCritical:
    case kAndroidTrimMemoryComplete:
        return MemoryPressureLevel::Critical;
    default:
        // A value this build does not know maps to the safe Advisory default, never upward.
        return MemoryPressureLevel::Advisory;
    }
}

std::optional<MemoryPressureLevel>
windows_memory_pressure_level(bool low_memory_notified) noexcept {
    if (!low_memory_notified) {
        return std::nullopt;
    }
    return MemoryPressureLevel::High;
}

std::optional<MemoryPressureLevel>
apple_memory_pressure_level(std::uint32_t dispatch_flags) noexcept {
    if ((dispatch_flags & kAppleMemoryPressureCritical) != 0) {
        return MemoryPressureLevel::Critical;
    }
    if ((dispatch_flags & kAppleMemoryPressureWarn) != 0) {
        return MemoryPressureLevel::Advisory;
    }
    // NORMAL, or a bit this build does not understand, is no hint.
    return std::nullopt;
}

bool parse_psi_memory(std::string_view text, LinuxPsiMemorySample& out) noexcept {
    LinuxPsiMemorySample parsed{};
    bool any_line = false;
    while (!text.empty()) {
        const std::size_t newline = text.find('\n');
        std::string_view line =
            text.substr(0, newline == std::string_view::npos ? text.size() : newline);
        text.remove_prefix(newline == std::string_view::npos ? text.size() : newline + 1);
        if (!line.empty() && line.back() == '\r') {
            line.remove_suffix(1);
        }
        line = trim_spaces(line);
        if (line.empty()) {
            continue;
        }
        if (!parse_psi_line(line, parsed)) {
            return false;
        }
        any_line = true;
    }
    if (!any_line) {
        return false;
    }
    out = parsed;
    return true;
}

std::optional<MemoryPressureLevel>
linux_psi_memory_pressure_level(const LinuxPsiMemorySample& sample,
                                const LinuxPsiThresholds& thresholds) noexcept {
    if (threshold_crossed(sample.has_full, sample.full_avg60, thresholds.critical_full_avg60)) {
        return MemoryPressureLevel::Critical;
    }
    if (threshold_crossed(sample.has_full, sample.full_avg10, thresholds.high_full_avg10)) {
        return MemoryPressureLevel::High;
    }
    if (threshold_crossed(sample.has_some, sample.some_avg60, thresholds.advisory_some_avg60)) {
        return MemoryPressureLevel::Advisory;
    }
    return std::nullopt;
}

} // namespace tessera::hal
