// SPDX-License-Identifier: MIT

// ADR-135 slice 14: the literal spelling of a FlowNode gradient's stops, shared by the
// lowering validation. The `stops` prop is one string of comma-separated `offset:#rrggbb`
// (alpha optional as `#rrggbbaa`) entries in authoring order; offsets are fractions in [0, 1]
// (the sink owns ramp sampling, order is kept as written). Keeping the spelling in one parser
// means the lowering rejects exactly what codegen would refuse to emit; the codegen emitter has
// its own copy in emit_flow_figure_values.hpp because it is a separate target and must defend
// the IR it is handed regardless of which front end produced it.

#pragma once

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string_view>
#include <vector>

namespace tessera::compiler::lowering::internal {

struct GradientStopLiteral {
    double offset = 0.0;
    std::uint32_t red = 0;
    std::uint32_t green = 0;
    std::uint32_t blue = 0;
    std::uint32_t alpha = 255;
};

// The renderer's per-gradient cap (paint::kMaxDrawStops); a literal spelling more stops than
// that is rejected here instead of being silently truncated downstream.
inline constexpr std::size_t kMaxGradientStops = 32;

namespace gradient_literal_detail {

inline bool is_digit(char c) noexcept {
    return c >= '0' && c <= '9';
}

inline std::optional<std::uint32_t> hex_byte(std::string_view text) noexcept {
    if (text.size() != 2) {
        return std::nullopt;
    }
    std::uint32_t value = 0;
    for (const char c : text) {
        value <<= 4U;
        if (c >= '0' && c <= '9') {
            value += static_cast<std::uint32_t>(c - '0');
        } else if (c >= 'a' && c <= 'f') {
            value += static_cast<std::uint32_t>(c - 'a' + 10);
        } else if (c >= 'A' && c <= 'F') {
            value += static_cast<std::uint32_t>(c - 'A' + 10);
        } else {
            return std::nullopt;
        }
    }
    return value;
}

// `#rrggbb` or `#rrggbbaa` exactly; no named colours, no shorthand: the literal is data for a
// compiler, so the spelling stays greppable and unambiguous.
inline std::optional<GradientStopLiteral> parse_color(std::string_view text) noexcept {
    if (text.size() != 7 && text.size() != 9) {
        return std::nullopt;
    }
    if (text.front() != '#') {
        return std::nullopt;
    }
    const std::optional<std::uint32_t> red = hex_byte(text.substr(1, 2));
    const std::optional<std::uint32_t> green = hex_byte(text.substr(3, 2));
    const std::optional<std::uint32_t> blue = hex_byte(text.substr(5, 2));
    if (!red || !green || !blue) {
        return std::nullopt;
    }
    GradientStopLiteral stop;
    stop.red = *red;
    stop.green = *green;
    stop.blue = *blue;
    if (text.size() == 9) {
        const std::optional<std::uint32_t> alpha = hex_byte(text.substr(7, 2));
        if (!alpha) {
            return std::nullopt;
        }
        stop.alpha = *alpha;
    }
    return stop;
}

// A plain decimal fraction, no exponent, no sign: the authoring spelling is a ramp position,
// and `[0, 1]` is enforced by the caller-facing parse below.
inline std::optional<double> parse_offset(std::string_view text) noexcept {
    if (text.empty() || !is_digit(text.front())) {
        return std::nullopt;
    }
    double value = 0.0;
    std::size_t i = 0;
    while (i < text.size() && is_digit(text[i])) {
        value = value * 10.0 + static_cast<double>(text[i] - '0');
        ++i;
    }
    if (i < text.size()) {
        if (text[i] != '.') {
            return std::nullopt;
        }
        ++i;
        double scale = 0.1;
        bool any = false;
        while (i < text.size() && is_digit(text[i])) {
            value += static_cast<double>(text[i] - '0') * scale;
            scale *= 0.1;
            any = true;
            ++i;
        }
        if (!any) {
            return std::nullopt;
        }
    }
    if (i != text.size()) {
        return std::nullopt;
    }
    return value;
}

inline std::string_view trim(std::string_view text) noexcept {
    while (!text.empty() && (text.front() == ' ' || text.front() == '\t')) {
        text.remove_prefix(1);
    }
    while (!text.empty() && (text.back() == ' ' || text.back() == '\t')) {
        text.remove_suffix(1);
    }
    return text;
}

} // namespace gradient_literal_detail

// Parses the whole `stops` literal. Nullopt for anything malformed: empty entries, a missing
// colon, a non-decimal or out-of-range offset, a colour that is not `#rrggbb[aa]`, or more
// than kMaxGradientStops entries.
inline std::optional<std::vector<GradientStopLiteral>> parse_gradient_stops(std::string_view text) {
    using namespace gradient_literal_detail;
    std::vector<GradientStopLiteral> stops;
    std::size_t begin = 0;
    while (begin <= text.size()) {
        const std::size_t comma = text.find(',', begin);
        const std::string_view entry = trim(text.substr(
            begin, comma == std::string_view::npos ? std::string_view::npos : comma - begin));
        if (entry.empty()) {
            return std::nullopt;
        }
        const std::size_t colon = entry.find(':');
        if (colon == std::string_view::npos) {
            return std::nullopt;
        }
        const std::optional<double> offset = parse_offset(trim(entry.substr(0, colon)));
        const std::optional<GradientStopLiteral> color = parse_color(trim(entry.substr(colon + 1)));
        if (!offset || !color || *offset < 0.0 || *offset > 1.0) {
            return std::nullopt;
        }
        GradientStopLiteral stop = *color;
        stop.offset = *offset;
        stops.push_back(stop);
        if (stops.size() > kMaxGradientStops) {
            return std::nullopt;
        }
        if (comma == std::string_view::npos) {
            break;
        }
        begin = comma + 1;
    }
    if (stops.empty()) {
        return std::nullopt;
    }
    return stops;
}

} // namespace tessera::compiler::lowering::internal
