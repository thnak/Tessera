// SPDX-License-Identifier: MIT

// ADR-135 slice 25: the literal spelling of a FlowEdge's `waypoints`, shared by the lowering
// validation. The prop is whitespace-separated `x,y` pairs in authoring order (for example
// `"10,20 100,25 180,90"`); coordinates are plain decimals with an optional sign, no exponent,
// and at most kMaxWaypoints points keep the literal (and the compiled spline) bounded. Codegen
// has its own copy of this grammar in emit_flow_figure_values.hpp because it is a separate
// target and defends the IR itself, exactly like the gradient stops pair of parsers.

#pragma once

#include <cmath>
#include <cstddef>
#include <optional>
#include <string_view>
#include <vector>

namespace tessera::compiler::lowering::internal {

struct WaypointLiteral {
    double x = 0.0;
    double y = 0.0;
};

inline constexpr std::size_t kMaxWaypoints = 64;

namespace waypoint_literal_detail {

inline bool is_digit(char c) noexcept {
    return c >= '0' && c <= '9';
}

inline bool is_space(char c) noexcept {
    return c == ' ' || c == '\t' || c == '\n' || c == '\r';
}

// A plain signed decimal: optional '-', at least one integer digit, and an optional fraction
// with at least one digit. No exponent, inf, or nan spellings can reach the builder.
inline std::optional<double> parse_coordinate(std::string_view text) noexcept {
    if (text.empty()) {
        return std::nullopt;
    }
    std::size_t i = 0;
    bool negative = false;
    if (text[i] == '-') {
        negative = true;
        ++i;
    }
    if (i >= text.size() || !is_digit(text[i])) {
        return std::nullopt;
    }
    double value = 0.0;
    while (i < text.size() && is_digit(text[i])) {
        value = value * 10.0 + static_cast<double>(text[i] - '0');
        ++i;
    }
    if (i < text.size()) {
        if (text[i] != '.') {
            return std::nullopt;
        }
        ++i;
        if (i >= text.size() || !is_digit(text[i])) {
            return std::nullopt;
        }
        double scale = 0.1;
        while (i < text.size() && is_digit(text[i])) {
            value += static_cast<double>(text[i] - '0') * scale;
            scale *= 0.1;
            ++i;
        }
    }
    if (i != text.size() || !std::isfinite(value)) {
        return std::nullopt;
    }
    return negative ? -value : value;
}

inline std::string_view trim(std::string_view text) noexcept {
    while (!text.empty() && is_space(text.front())) {
        text.remove_prefix(1);
    }
    while (!text.empty() && is_space(text.back())) {
        text.remove_suffix(1);
    }
    return text;
}

} // namespace waypoint_literal_detail

// Parses the whole `waypoints` literal. Nullopt for anything malformed: an empty list, a
// point without exactly one comma, a non-decimal coordinate, or more than kMaxWaypoints.
inline std::optional<std::vector<WaypointLiteral>> parse_waypoints(std::string_view text) {
    using namespace waypoint_literal_detail;
    std::vector<WaypointLiteral> points;
    std::size_t begin = 0;
    while (begin <= text.size()) {
        while (begin < text.size() && is_space(text[begin])) {
            ++begin;
        }
        if (begin >= text.size()) {
            break;
        }
        std::size_t end = begin;
        while (end < text.size() && !is_space(text[end])) {
            ++end;
        }
        const std::string_view token = text.substr(begin, end - begin);
        const std::size_t comma = token.find(',');
        if (comma == std::string_view::npos ||
            token.find(',', comma + 1) != std::string_view::npos) {
            return std::nullopt;
        }
        const std::optional<double> x = parse_coordinate(trim(token.substr(0, comma)));
        const std::optional<double> y = parse_coordinate(trim(token.substr(comma + 1)));
        if (!x || !y) {
            return std::nullopt;
        }
        points.push_back(WaypointLiteral{*x, *y});
        if (points.size() > kMaxWaypoints) {
            return std::nullopt;
        }
        begin = end;
    }
    if (points.empty()) {
        return std::nullopt;
    }
    return points;
}

} // namespace tessera::compiler::lowering::internal
