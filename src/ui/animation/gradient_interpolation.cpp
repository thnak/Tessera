// SPDX-License-Identifier: MIT

#include "gradient_interpolation.hpp"
#include "tessera/foundation/value/color_value.hpp"
#include "tessera/foundation/value/gradient.hpp"
#include "tessera/ui/style/values/gradient_parse.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

namespace tessera::ui::animation {
namespace {

using style::ColorRgba;
using style::GradientStopValue;
using style::GradientValue;

float lerp(float from, float to, double t) {
    return static_cast<float>(from + (to - from) * t);
}

// `%.4f` with trailing zeros trimmed, so an interpolated value is stable text (the same rule the
// box-shadow interpolator uses).
void format_number_into(std::string& out, float value) {
    if (std::abs(value) < 0.00005f) {
        value = 0.0f;
    }
    char buffer[48] = {};
    std::snprintf(buffer, sizeof(buffer), "%.4f", static_cast<double>(value));
    std::size_t length = std::strlen(buffer);
    while (length > 0 && buffer[length - 1] == '0') {
        --length;
    }
    if (length > 0 && buffer[length - 1] == '.') {
        --length;
    }
    out.assign(buffer, length == 0 ? std::size_t{1} : length);
    if (length == 0) {
        out[0] = '0';
    }
}

void format_percentage_into(std::string& out, float fraction) {
    format_number_into(out, fraction * 100.0f);
    out += '%';
}

// One interpolated stop list. The shorter list is padded by repeating its last stop at the same
// offset, which is CSS's rule for a mismatched stop count: the extra stops of the longer list hold
// their colour instead of fading toward an invented one.
// The blended stop list in a fixed array (the gradient grammar caps stops at
// `kMaxGradientStops`), so building the text allocates nothing.
std::size_t blend_stops(std::array<GradientStopValue, style::kMaxGradientStops>& result,
                        const GradientStopValue* from, std::size_t from_count,
                        const GradientStopValue* to, std::size_t to_count, double t) {
    const std::size_t count = std::max(from_count, to_count);
    for (std::size_t index = 0; index < count; ++index) {
        const GradientStopValue& a = from[std::min(index, from_count - 1)];
        const GradientStopValue& b = to[std::min(index, to_count - 1)];
        GradientStopValue& stop = result[index];
        stop.offset = lerp(a.offset, b.offset, t);
        stop.color = style::interpolate_color(a.color, b.color, static_cast<float>(t));
    }
    return count;
}

void append_stops(std::string& text,
                  const std::array<GradientStopValue, style::kMaxGradientStops>& stops,
                  std::size_t count) {
    std::string color;
    std::string offset;
    for (std::size_t index = 0; index < count; ++index) {
        // `text` here is the whole body built so far, which already ends with `deg, ` (linear) or
        // `, ` (radial): the separator belongs between stops, not before the first one, so the
        // check is on the stop index, not on emptiness.
        if (index != 0) {
            text += ", ";
        }
        style::format_color_into(color, stops[index].color);
        format_percentage_into(offset, stops[index].offset);
        text += color;
        text += ' ';
        text += offset;
    }
}

void format_linear_into(std::string& out, const GradientValue& gradient,
                        const std::array<GradientStopValue, style::kMaxGradientStops>& stops,
                        std::size_t count, double t, const GradientValue& other) {
    const float angle = lerp(gradient.linear.angle_degrees, other.linear.angle_degrees, t);
    out = "linear-gradient(";
    std::string number;
    format_number_into(number, angle);
    out += number;
    out += "deg, ";
    append_stops(out, stops, count);
    out += ')';
}

void format_radial_into(std::string& out, const GradientValue& gradient,
                        const std::array<GradientStopValue, style::kMaxGradientStops>& stops,
                        std::size_t count, double t, const GradientValue& other) {
    const auto& a = gradient.radial;
    const auto& b = other.radial;
    // The shape is discrete: a circle and an ellipse have no in-between, so the pair is only
    // interpolable when the shapes match (checked by the caller). The size keyword is likewise
    // discrete; the resolved radii are what actually blend, so the output names explicit radii.
    const float radius_x = lerp(a.radius_x, b.radius_x, t);
    const float radius_y = lerp(a.radius_y, b.radius_y, t);
    const float center_x = lerp(a.position.x, b.position.x, t);
    const float center_y = lerp(a.position.y, b.position.y, t);
    out = "radial-gradient(";
    out += a.shape == style::RadialShape::Circle ? "circle " : "ellipse ";
    std::string number;
    format_number_into(number, radius_x);
    out += number;
    out += "px ";
    format_number_into(number, radius_y);
    out += number;
    out += "px at ";
    format_percentage_into(number, center_x);
    out += number;
    out += ' ';
    format_percentage_into(number, center_y);
    out += number;
    out += ", ";
    append_stops(out, stops, count);
    out += ')';
}

} // namespace

bool interpolate_gradient_into(std::string& out, std::string_view from, std::string_view to,
                               double t) {
    if (!std::isfinite(t)) {
        return false;
    }
    const std::optional<GradientValue> lhs = style::parse_gradient(from);
    const std::optional<GradientValue> rhs = style::parse_gradient(to);
    if (!lhs || !rhs) {
        return false;
    }
    // A shape change or a repeating mismatch is discrete, not interpolable.
    if (lhs->kind != rhs->kind || lhs->repeating != rhs->repeating) {
        return false;
    }
    if (lhs->kind == GradientValue::Kind::Radial && lhs->radial.shape != rhs->radial.shape) {
        return false;
    }
    // This formatter writes percentages only: a conic value has its own prelude it does not write,
    // and a stop authored in px has no fraction until paint knows the box. Both stay discrete.
    if (lhs->kind == GradientValue::Kind::Conic) {
        return false;
    }
    const bool linear = lhs->kind == GradientValue::Kind::Linear;
    if ((linear ? lhs->linear.positions.pending() || rhs->linear.positions.pending()
                : lhs->radial.positions.pending() || rhs->radial.positions.pending())) {
        return false;
    }
    std::array<GradientStopValue, style::kMaxGradientStops> stops{};
    const std::size_t count =
        linear ? blend_stops(stops, lhs->linear.stops.data(), lhs->linear.stop_count,
                             rhs->linear.stops.data(), rhs->linear.stop_count, t)
               : blend_stops(stops, lhs->radial.stops.data(), lhs->radial.stop_count,
                             rhs->radial.stops.data(), rhs->radial.stop_count, t);
    // Build into a scratch first: the prefix is prepended to the formatted body, and a retained
    // `out` must not be half-written if formatting itself ever learns to fail.
    std::string body;
    if (linear) {
        format_linear_into(body, *lhs, stops, count, t, *rhs);
    } else {
        format_radial_into(body, *lhs, stops, count, t, *rhs);
    }
    out = lhs->repeating ? "repeating-" : "";
    out += body;
    return true;
}

std::optional<std::string> interpolate_gradient(std::string_view from, std::string_view to,
                                                double t) {
    std::string result;
    if (!interpolate_gradient_into(result, from, to, t)) {
        return std::nullopt;
    }
    return result;
}

} // namespace tessera::ui::animation
