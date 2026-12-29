// SPDX-License-Identifier: MIT

#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>

// The colour conversions of the pure function table (docs/specs/ir-v1-expr.md section 4.2):
// `hexToHsv` and `hsvToHex`, shared by the IR evaluator and generated C++ so the two agree byte for
// byte. Both are total and locale-independent. Hue is in degrees; saturation, value and alpha are
// percentages. The numbers are not rounded, so a colour survives `hexToHsv` then `hsvToHex`
// exactly.
namespace tessera::ui {

namespace color_detail {

[[nodiscard]] constexpr int hex_digit(char c) noexcept {
    if (c >= '0' && c <= '9') {
        return c - '0';
    }
    if (c >= 'a' && c <= 'f') {
        return c - 'a' + 10;
    }
    if (c >= 'A' && c <= 'F') {
        return c - 'A' + 10;
    }
    return -1;
}

// `#rgb`, `#rgba`, `#rrggbb` or `#rrggbbaa`, the `#` optional and ASCII space around it ignored.
[[nodiscard]] inline bool parse_hex_color(std::string_view text,
                                          std::array<int, 4>& channels) noexcept {
    constexpr std::string_view kSpace = " \t\n\r\f\v";
    const std::size_t first = text.find_first_not_of(kSpace);
    if (first == std::string_view::npos) {
        return false;
    }
    text = text.substr(first, text.find_last_not_of(kSpace) - first + 1);
    if (text.front() == '#') {
        text.remove_prefix(1);
    }
    const bool shorthand = text.size() == 3 || text.size() == 4;
    if (!shorthand && text.size() != 6 && text.size() != 8) {
        return false;
    }
    const std::size_t width = shorthand ? 1 : 2;
    channels = {0, 0, 0, 255};
    for (std::size_t i = 0; i < text.size() / width; ++i) {
        const int high = hex_digit(text[i * width]);
        const int low = shorthand ? high : hex_digit(text[i * width + 1]);
        if (high < 0 || low < 0) {
            return false;
        }
        channels[i] = high * 16 + low;
    }
    return true;
}

// `value` in `[0, limit]`; NaN reads as 0.
[[nodiscard]] inline double bounded(double value, double limit) noexcept {
    return value > 0.0 ? std::min(value, limit) : 0.0;
}

} // namespace color_detail

// Channel 0 is the hue (0 to 360, 0 for a grey), 1 the saturation, 2 the value and 3 the alpha
// (each 0 to 100). -1 when `text` is not a hex colour or `channel` is out of range.
[[nodiscard]] inline double hex_to_hsv(std::string_view text, std::int32_t channel) noexcept {
    std::array<int, 4> rgba{};
    if (channel < 0 || channel > 3 || !color_detail::parse_hex_color(text, rgba)) {
        return -1.0;
    }
    if (channel == 3) {
        return rgba[3] * 100.0 / 255.0;
    }
    const double r = rgba[0] / 255.0;
    const double g = rgba[1] / 255.0;
    const double b = rgba[2] / 255.0;
    const double high = std::max({r, g, b});
    const double span = high - std::min({r, g, b});
    if (channel == 2) {
        return high * 100.0;
    }
    if (channel == 1) {
        return high > 0.0 ? span / high * 100.0 : 0.0;
    }
    if (span <= 0.0) {
        return 0.0;
    }
    double sector = 0.0;
    if (high == r) {
        sector = (g - b) / span;
    } else if (high == g) {
        sector = (b - r) / span + 2.0;
    } else {
        sector = (r - g) / span + 4.0;
    }
    return sector < 0.0 ? sector * 60.0 + 360.0 : sector * 60.0;
}

// `#rrggbb` in lower case, or `#rrggbbaa` when the alpha byte is below 255. The hue wraps and the
// other inputs clamp.
[[nodiscard]] inline std::string hsv_to_hex(double hue, double saturation, double value,
                                            double alpha) {
    const double turn = std::isfinite(hue) ? std::fmod(hue, 360.0) : 0.0;
    const double h = (turn < 0.0 ? turn + 360.0 : turn) / 60.0;
    const double s = color_detail::bounded(saturation, 100.0) / 100.0;
    const double v = color_detail::bounded(value, 100.0) / 100.0;
    const auto channel = [h, s, v](double offset) {
        const double k = std::fmod(offset + h, 6.0);
        return v - v * s * std::max(0.0, std::min({k, 4.0 - k, 1.0}));
    };
    const std::array<double, 4> parts{channel(5.0), channel(3.0), channel(1.0),
                                      color_detail::bounded(alpha, 100.0) / 100.0};
    constexpr std::string_view kDigits = "0123456789abcdef";
    std::string out = "#";
    for (std::size_t i = 0; i < parts.size(); ++i) {
        const auto byte = static_cast<unsigned>(std::lround(parts[i] * 255.0));
        if (i == 3 && byte == 255U) {
            break;
        }
        out += kDigits[(byte >> 4U) & 0xFU];
        out += kDigits[byte & 0xFU];
    }
    return out;
}

} // namespace tessera::ui
