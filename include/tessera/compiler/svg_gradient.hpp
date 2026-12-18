// SPDX-License-Identifier: MIT
//
// The canonical text descriptor of a paint-server gradient carried on a `Path` (issue #1159).
// The `<svg>` rewrite resolves a `linearGradient`/`radialGradient` (including href inheritance)
// once at front-end time and writes this literal into `Path.fillGradient` / `strokeGradient`;
// codegen parses it back and synthesizes the gradient's `<defs>` in the Path's embedded SVG.
// Shared header-only rule so the front end and codegen cannot drift on the encoding.
//
// Grammar (no spaces):
//   <kind>|<units>|<spread>|<transform>|<coords>|<stop>[,<stop>...]
//   kind      linear | radial
//   units     bbox | user        (objectBoundingBox | userSpaceOnUse)
//   spread    pad | reflect | repeat
//   transform none | matrix=a,b,c,d,e,f   (x' = a*x + c*y + e, y' = b*x + d*y + f)
//   coords    linear: x1,y1,x2,y2    radial: cx,cy,r,fx,fy,fr
//   stop      <offset>:#<rrggbbaa>  (alpha byte included; 8 lowercase hex digits)
// Numbers are shortest round-trip doubles; colors are always 8 digit lowercase hex.

#pragma once

#include <charconv>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace tessera::compiler::svg_gradient {

// Matches the CSS gradient draw cap (kMaxDrawStops) and keeps a Path literal bounded.
inline constexpr std::size_t kMaxStops = 32;

enum class Kind : std::uint8_t { linear = 0, radial = 1 };
enum class Units : std::uint8_t { object_bounding_box = 0, user_space_on_use = 1 };
enum class Spread : std::uint8_t { pad = 0, reflect = 1, repeat = 2 };

struct Stop {
    double offset = 0.0;
    std::uint8_t r = 0;
    std::uint8_t g = 0;
    std::uint8_t b = 0;
    std::uint8_t a = 255;
};

struct Transform {
    double a = 1.0;
    double b = 0.0;
    double c = 0.0;
    double d = 1.0;
    double e = 0.0;
    double f = 0.0;

    [[nodiscard]] bool is_identity() const noexcept {
        return a == 1.0 && b == 0.0 && c == 0.0 && d == 1.0 && e == 0.0 && f == 0.0;
    }
};

struct Gradient {
    Kind kind = Kind::linear;
    Units units = Units::object_bounding_box;
    Spread spread = Spread::pad;
    Transform transform;
    // linear: x1, y1, x2, y2; radial: cx, cy, r, fx, fy, fr.
    double coords[6] = {0.0, 0.0, 0.0, 0.0, 0.0, 0.0};
    std::vector<Stop> stops;
};

inline std::string format_number(double value) {
    if (value == 0.0) {
        return "0"; // normalize -0
    }
    char buffer[64];
    const std::to_chars_result result = std::to_chars(buffer, buffer + sizeof(buffer), value);
    return std::string(buffer, result.ptr);
}

inline std::string format(const Gradient& gradient) {
    const auto append_number = [](std::string& out, double value) { out += format_number(value); };
    const auto append_coords = [&](std::string& out) {
        const std::size_t count = gradient.kind == Kind::linear ? 4U : 6U;
        for (std::size_t i = 0; i < count; ++i) {
            if (i != 0U) {
                out += ',';
            }
            append_number(out, gradient.coords[i]);
        }
    };
    std::string out;
    out += gradient.kind == Kind::linear ? "linear|" : "radial|";
    out += gradient.units == Units::object_bounding_box ? "bbox|" : "user|";
    out += gradient.spread == Spread::pad       ? "pad|"
           : gradient.spread == Spread::reflect ? "reflect|"
                                                : "repeat|";
    if (gradient.transform.is_identity()) {
        out += "none|";
    } else {
        out += "matrix=";
        append_number(out, gradient.transform.a);
        out += ',';
        append_number(out, gradient.transform.b);
        out += ',';
        append_number(out, gradient.transform.c);
        out += ',';
        append_number(out, gradient.transform.d);
        out += ',';
        append_number(out, gradient.transform.e);
        out += ',';
        append_number(out, gradient.transform.f);
        out += '|';
    }
    append_coords(out);
    out += '|';
    for (std::size_t i = 0; i < gradient.stops.size(); ++i) {
        if (i != 0U) {
            out += ',';
        }
        const Stop& stop = gradient.stops[i];
        append_number(out, stop.offset);
        out += ":#";
        constexpr char kHex[] = "0123456789abcdef";
        for (const std::uint8_t byte : {stop.r, stop.g, stop.b, stop.a}) {
            out += kHex[(byte >> 4U) & 0xFU];
            out += kHex[byte & 0xFU];
        }
    }
    return out;
}

namespace detail {

inline bool parse_number(std::string_view& text, double& out) {
    if (text.empty()) {
        return false;
    }
    double value = 0.0;
    const char* begin = text.data();
    const char* end = text.data() + text.size();
    const std::from_chars_result parsed = std::from_chars(begin, end, value);
    if (parsed.ec != std::errc{} || parsed.ptr == begin || !std::isfinite(value)) {
        return false;
    }
    text.remove_prefix(static_cast<std::size_t>(parsed.ptr - begin));
    out = value;
    return true;
}

inline bool consume(std::string_view& text, std::string_view literal) {
    if (!text.starts_with(literal)) {
        return false;
    }
    text.remove_prefix(literal.size());
    return true;
}

inline bool consume_field(std::string_view& text, std::string_view& field) {
    const std::size_t bar = text.find('|');
    if (bar == std::string_view::npos) {
        return false;
    }
    field = text.substr(0, bar);
    text.remove_prefix(bar + 1U);
    return true;
}

inline int hex_digit(char c) {
    if (c >= '0' && c <= '9') {
        return c - '0';
    }
    if (c >= 'a' && c <= 'f') {
        return c - 'a' + 10;
    }
    return -1;
}

inline bool parse_hex_rgba(std::string_view text, Stop& stop) {
    if (text.size() != 9 || text[0] != '#') {
        return false;
    }
    std::uint8_t bytes[4] = {};
    for (std::size_t i = 0; i < 4U; ++i) {
        const int hi = hex_digit(text[1U + i * 2U]);
        const int lo = hex_digit(text[2U + i * 2U]);
        if (hi < 0 || lo < 0) {
            return false;
        }
        bytes[i] = static_cast<std::uint8_t>((hi << 4) | lo);
    }
    stop.r = bytes[0];
    stop.g = bytes[1];
    stop.b = bytes[2];
    stop.a = bytes[3];
    return true;
}

} // namespace detail

inline bool parse(std::string_view text, Gradient& out) {
    Gradient gradient;
    std::string_view kind;
    if (!detail::consume_field(text, kind)) {
        return false;
    }
    if (kind == "linear") {
        gradient.kind = Kind::linear;
    } else if (kind == "radial") {
        gradient.kind = Kind::radial;
    } else {
        return false;
    }
    std::string_view units;
    if (!detail::consume_field(text, units)) {
        return false;
    }
    if (units == "bbox") {
        gradient.units = Units::object_bounding_box;
    } else if (units == "user") {
        gradient.units = Units::user_space_on_use;
    } else {
        return false;
    }
    std::string_view spread;
    if (!detail::consume_field(text, spread)) {
        return false;
    }
    if (spread == "pad") {
        gradient.spread = Spread::pad;
    } else if (spread == "reflect") {
        gradient.spread = Spread::reflect;
    } else if (spread == "repeat") {
        gradient.spread = Spread::repeat;
    } else {
        return false;
    }
    std::string_view transform;
    if (!detail::consume_field(text, transform)) {
        return false;
    }
    if (transform != "none") {
        if (!detail::consume(transform, "matrix=")) {
            return false;
        }
        double* fields[6] = {&gradient.transform.a, &gradient.transform.b, &gradient.transform.c,
                             &gradient.transform.d, &gradient.transform.e, &gradient.transform.f};
        for (std::size_t i = 0; i < 6U; ++i) {
            if (i != 0U && !detail::consume(transform, ",")) {
                return false;
            }
            if (!detail::parse_number(transform, *fields[i])) {
                return false;
            }
        }
        if (!transform.empty()) {
            return false;
        }
    }
    std::string_view coords;
    if (!detail::consume_field(text, coords)) {
        return false;
    }
    const std::size_t coord_count = gradient.kind == Kind::linear ? 4U : 6U;
    for (std::size_t i = 0; i < coord_count; ++i) {
        if (i != 0U && !detail::consume(coords, ",")) {
            return false;
        }
        if (!detail::parse_number(coords, gradient.coords[i])) {
            return false;
        }
        if (gradient.kind == Kind::radial && (i == 2U || i == 5U) && gradient.coords[i] < 0.0) {
            return false; // radii cannot be negative
        }
    }
    if (!coords.empty()) {
        return false;
    }
    if (text.empty()) {
        return false; // at least one stop is required
    }
    double previous = 0.0;
    while (!text.empty()) {
        const std::size_t comma = text.find(',');
        const std::string_view token =
            comma == std::string_view::npos ? text : text.substr(0, comma);
        if (token.empty() || gradient.stops.size() >= kMaxStops) {
            return false;
        }
        Stop stop;
        std::string_view rest = token;
        if (!detail::parse_number(rest, stop.offset) || stop.offset < 0.0 || stop.offset > 1.0 ||
            stop.offset < previous || !detail::consume(rest, ":")) {
            return false;
        }
        if (!detail::parse_hex_rgba(rest, stop)) {
            return false;
        }
        previous = stop.offset;
        gradient.stops.push_back(stop);
        if (comma == std::string_view::npos) {
            text = {};
        } else {
            text.remove_prefix(comma + 1U);
            if (text.empty()) {
                return false; // trailing comma
            }
        }
    }
    if (gradient.stops.empty()) {
        return false;
    }
    out = std::move(gradient);
    return true;
}

} // namespace tessera::compiler::svg_gradient
