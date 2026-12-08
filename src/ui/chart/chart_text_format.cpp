// SPDX-License-Identifier: MIT
//
// Number labels and UTF-8 helpers of chart text. No locale: std::format's plain "f" presentation
// is locale-independent, and every separator is part of the format.

#include "tessera/ui/chart/chart_text.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <format>

namespace tessera::ui::chart {
namespace {

constexpr std::array<const char*, 5> kCompactUnits{"", "K", "M", "B", "T"};

// `value` rounded to `digits` fraction digits, as the formatter will print it.
double pow1000(std::size_t exponent) {
    return std::pow(1000.0, static_cast<int>(exponent));
}

double rounded(double value, int digits) {
    const double scale = std::pow(10.0, digits);
    return std::round(value * scale) / scale;
}

std::string group_thousands(const std::string& digits, const std::string& separator) {
    std::string out;
    const std::size_t n = digits.size();
    for (std::size_t i = 0; i < n; ++i) {
        if (i != 0 && (n - i) % 3 == 0) {
            out += separator;
        }
        out += digits[i];
    }
    return out;
}

} // namespace

std::string format_chart_number(double value, const ChartNumberFormat& f, int auto_decimals) {
    if (!std::isfinite(value)) {
        return {};
    }
    const bool negative = value < 0.0;
    double magnitude = std::fabs(value);
    const bool trim = f.decimals < 0;
    const int digits =
        std::clamp(f.decimals >= 0 ? f.decimals : (f.compact ? 1 : auto_decimals), 0, 10);
    std::size_t unit = 0;
    if (f.compact) {
        while (unit + 1 < kCompactUnits.size() && magnitude >= pow1000(unit + 1)) {
            ++unit;
        }
        // 999999 rounds to 1000K, which reads better as 1M.
        if (unit + 1 < kCompactUnits.size() &&
            rounded(magnitude / pow1000(unit), digits) >= 1000.0) {
            ++unit;
        }
        magnitude /= pow1000(unit);
    }
    std::string text = std::format("{:.{}f}", magnitude, digits);
    std::string whole = text;
    std::string fraction;
    if (const std::size_t dot = text.find('.'); dot != std::string::npos) {
        whole = text.substr(0, dot);
        fraction = text.substr(dot + 1);
    }
    if (trim) {
        while (!fraction.empty() && fraction.back() == '0') {
            fraction.pop_back();
        }
    }
    const bool zero = std::ranges::all_of(whole, [](char c) { return c == '0'; }) &&
                      std::ranges::all_of(fraction, [](char c) { return c == '0'; });
    std::string out;
    if (negative && !zero) {
        out += '-';
    }
    out += f.prefix;
    out += f.thousands ? group_thousands(whole, f.thousands_separator) : whole;
    if (!fraction.empty()) {
        out += f.decimal_separator;
        out += fraction;
    }
    out += kCompactUnits[unit];
    out += f.suffix;
    return out;
}

std::string format_chart_label(double value, const ChartLabelFormat& format, int auto_decimals) {
    if (format.hook != nullptr) {
        return format.hook(value, format.hook_user);
    }
    return format_chart_number(value, format.number, auto_decimals);
}

int chart_tick_decimals(std::span<const double> ticks) {
    if (ticks.size() < 2) {
        return 0;
    }
    const double step = std::fabs(ticks[1] - ticks[0]);
    double scale = 1.0;
    for (int digits = 0; digits <= 6; ++digits, scale *= 10.0) {
        const double scaled = step * scale;
        if (std::fabs(scaled - std::round(scaled)) <= 1e-6 * std::max(1.0, scaled)) {
            return digits;
        }
    }
    return 6;
}

namespace {

// Bytes of the UTF-8 sequence that starts with `lead`, 1 for a stray or invalid byte.
std::size_t sequence_length(unsigned char lead) noexcept {
    if (lead >= 0xF0 && lead < 0xF8) {
        return 4;
    }
    if (lead >= 0xE0) {
        return lead < 0xF0 ? 3 : 1;
    }
    return lead >= 0xC2 && lead < 0xE0 ? 2 : 1;
}

} // namespace

std::string_view chart_utf8_prefix(std::string_view utf8, std::size_t count) noexcept {
    std::size_t at = 0;
    for (std::size_t i = 0; i < count && at < utf8.size(); ++i) {
        at += std::min(sequence_length(static_cast<unsigned char>(utf8[at])), utf8.size() - at);
    }
    return utf8.substr(0, at);
}

std::size_t chart_utf8_length(std::string_view utf8) noexcept {
    std::size_t at = 0;
    std::size_t n = 0;
    while (at < utf8.size()) {
        at += std::min(sequence_length(static_cast<unsigned char>(utf8[at])), utf8.size() - at);
        ++n;
    }
    return n;
}

} // namespace tessera::ui::chart