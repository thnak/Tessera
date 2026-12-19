// SPDX-License-Identifier: MIT

// The `background-image` layer list (issue #614) with both gradient shapes (issue #613).
//
// A layer is `none` or a gradient. The gradient is the whole `GradientValue`, so the shape tag and
// the repeating flag inside it are authoritative and this module never has to know which shape a
// layer carries beyond "is it a gradient at all".

#include "tessera/detail/text_util.hpp"
#include "tessera/ui/style/values/background_layers.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace tessera::ui::style {

using tessera::detail::lower;
using tessera::detail::split_commas;
using tessera::detail::trim;
namespace {

// Splits at commas outside parentheses, so a gradient's own commas stay inside its layer.

std::string format_number(float value) {
    char buffer[32] = {};
    std::snprintf(buffer, sizeof(buffer), "%g", static_cast<double>(value));
    return std::string(buffer);
}

// The signed difference between two angles in (-180, 180], so an angle interpolates along the
// shorter arc: 350deg to 10deg moves 20 degrees forward, not 340 back.
float wrap_degrees(float degrees) {
    float value = std::fmod(degrees, 360.0f);
    if (value > 180.0f) {
        value -= 360.0f;
    } else if (value <= -180.0f) {
        value += 360.0f;
    }
    return value;
}

// A `none` layer is the transparent image: the same gradient with every stop's alpha at 0. Pairing
// a gradient with it is what makes a layer fade in or out, and it keeps the stop count and the
// geometry of the layer it pairs with so the ramp does not slide while it fades.
// The stop list of a gradient value, whichever shape it carries. A conic gradient has the same
// stop contract as the other two, so the layer code reads it the same way.
std::span<const GradientStopValue> stops_of(const GradientValue& gradient) {
    switch (gradient.kind) {
    case GradientValue::Kind::Linear:
        return {gradient.linear.stops.data(), gradient.linear.stop_count};
    case GradientValue::Kind::Radial:
        return {gradient.radial.stops.data(), gradient.radial.stop_count};
    case GradientValue::Kind::Conic:
        return {gradient.conic.stops.data(), gradient.conic.stop_count};
    }
    return {};
}

// The mutable form, for the opacity fold.
std::span<GradientStopValue> mutable_stops_of(GradientValue& gradient) {
    switch (gradient.kind) {
    case GradientValue::Kind::Linear:
        return {gradient.linear.stops.data(), gradient.linear.stop_count};
    case GradientValue::Kind::Radial:
        return {gradient.radial.stops.data(), gradient.radial.stop_count};
    case GradientValue::Kind::Conic:
        return {gradient.conic.stops.data(), gradient.conic.stop_count};
    }
    return {};
}

BackgroundLayer transparent_like(const BackgroundLayer& layer) {
    BackgroundLayer result = layer;
    if (result.kind == BackgroundLayerKind::None) {
        return result;
    }
    for (GradientStopValue& stop : mutable_stops_of(result.gradient)) {
        stop.color.a = 0.0f;
    }
    return result;
}

// One gradient layer at progress `t`. Stops pair up positionally; the shorter list repeats its last
// stop, which is the CSS rule for a stop-count mismatch (CSS Images 4 section 3.1). A shape change
// between the two sides is discrete: the ramp switches at the halfway point rather than pretending
// a linear angle is a radial centre.
GradientValue blend_gradients(const GradientValue& from, const GradientValue& to, float t) {
    if (from.kind != to.kind) {
        return t < 0.5f ? from : to;
    }
    GradientValue result = from;
    if (from.kind == GradientValue::Kind::Linear) {
        const LinearGradientValue& a = from.linear;
        const LinearGradientValue& b = to.linear;
        if (a.stop_count == 0 || b.stop_count == 0) {
            return a.stop_count == 0 ? to : from;
        }
        // Stops placed in px (or beside one) only mean something against a box, so two lists that
        // do not place their stops the same way switch at the halfway point instead of blending a
        // px offset into a fraction.
        if (a.positions != b.positions) {
            return t < 0.5f ? from : to;
        }
        result.linear.angle_degrees = std::fmod(
            std::fmod(a.angle_degrees + wrap_degrees(b.angle_degrees - a.angle_degrees) * t,
                      360.0f) +
                360.0f,
            360.0f);
        result.linear.stop_count = std::max(a.stop_count, b.stop_count);
        for (std::size_t index = 0; index < result.linear.stop_count; ++index) {
            const GradientStopValue& lhs = a.stops[std::min(index, a.stop_count - 1)];
            const GradientStopValue& rhs = b.stops[std::min(index, b.stop_count - 1)];
            result.linear.stops[index].offset = lhs.offset + (rhs.offset - lhs.offset) * t;
            result.linear.stops[index].color = interpolate_color(lhs.color, rhs.color, t);
        }
        return result;
    }
    if (from.kind == GradientValue::Kind::Conic) {
        const ConicGradientValue& a = from.conic;
        const ConicGradientValue& b = to.conic;
        if (a.stop_count == 0 || b.stop_count == 0) {
            return a.stop_count == 0 ? to : from;
        }
        if (a.positions != b.positions) {
            return t < 0.5f ? from : to;
        }
        // The sweep is periodic, so the start angle interpolates along the shorter arc exactly as a
        // linear gradient's angle does.
        result.conic.from_angle_degrees =
            std::fmod(std::fmod(a.from_angle_degrees +
                                    wrap_degrees(b.from_angle_degrees - a.from_angle_degrees) * t,
                                360.0f) +
                          360.0f,
                      360.0f);
        result.conic.position.x = a.position.x + (b.position.x - a.position.x) * t;
        result.conic.position.y = a.position.y + (b.position.y - a.position.y) * t;
        result.conic.stop_count = std::max(a.stop_count, b.stop_count);
        for (std::size_t index = 0; index < result.conic.stop_count; ++index) {
            const GradientStopValue& lhs = a.stops[std::min(index, a.stop_count - 1)];
            const GradientStopValue& rhs = b.stops[std::min(index, b.stop_count - 1)];
            result.conic.stops[index].offset = lhs.offset + (rhs.offset - lhs.offset) * t;
            result.conic.stops[index].color = interpolate_color(lhs.color, rhs.color, t);
        }
        return result;
    }
    const RadialGradientValue& a = from.radial;
    const RadialGradientValue& b = to.radial;
    if (a.stop_count == 0 || b.stop_count == 0) {
        return a.stop_count == 0 ? to : from;
    }
    if (a.positions != b.positions) {
        return t < 0.5f ? from : to;
    }
    // The geometry interpolates only when both sides name it the same way; a size keyword change is
    // discrete for the same reason a shape change is.
    if (a.size == b.size && a.shape == b.shape) {
        result.radial.radius_x = a.radius_x + (b.radius_x - a.radius_x) * t;
        result.radial.radius_y = a.radius_y + (b.radius_y - a.radius_y) * t;
        result.radial.position.x = a.position.x + (b.position.x - a.position.x) * t;
        result.radial.position.y = a.position.y + (b.position.y - a.position.y) * t;
    } else if (t >= 0.5f) {
        result.radial = b;
    }
    result.radial.stop_count = std::max(a.stop_count, b.stop_count);
    for (std::size_t index = 0; index < result.radial.stop_count; ++index) {
        const GradientStopValue& lhs = a.stops[std::min(index, a.stop_count - 1)];
        const GradientStopValue& rhs = b.stops[std::min(index, b.stop_count - 1)];
        result.radial.stops[index].offset = lhs.offset + (rhs.offset - lhs.offset) * t;
        result.radial.stops[index].color = interpolate_color(lhs.color, rhs.color, t);
    }
    return result;
}

BackgroundLayer blend_layers(const BackgroundLayer& from, const BackgroundLayer& to, float t) {
    if (from.kind == BackgroundLayerKind::None && to.kind == BackgroundLayerKind::None) {
        return BackgroundLayer{};
    }
    // A `none` on either side pairs as the transparent form of the other layer, so the pair is
    // always two gradients and the fade is a ramp of alpha rather than a discrete switch.
    const BackgroundLayer& lhs =
        from.kind == BackgroundLayerKind::None ? transparent_like(to) : from;
    const BackgroundLayer& rhs = to.kind == BackgroundLayerKind::None ? transparent_like(from) : to;
    BackgroundLayer result;
    result.kind = lhs.kind;
    result.gradient = blend_gradients(lhs.gradient, rhs.gradient, t);
    return result;
}

} // namespace

bool BackgroundLayer::operator==(const BackgroundLayer& other) const {
    if (kind != other.kind) {
        return false;
    }
    if (kind == BackgroundLayerKind::None) {
        return true;
    }
    if (gradient.kind != other.gradient.kind || gradient.repeating != other.gradient.repeating) {
        return false;
    }
    switch (gradient.kind) {
    case GradientValue::Kind::Linear:
        return gradient.linear == other.gradient.linear;
    case GradientValue::Kind::Radial:
        return gradient.radial == other.gradient.radial;
    case GradientValue::Kind::Conic:
        return gradient.conic == other.gradient.conic;
    }
    return false;
}

std::optional<BackgroundLayerList> parse_background_layers(std::string_view text) {
    const std::string_view body = trim(text);
    if (body.empty()) {
        return std::nullopt;
    }
    const std::vector<std::string_view> parts = split_commas(body);
    if (parts.empty() || parts.size() > kMaxBackgroundLayers) {
        return std::nullopt;
    }

    BackgroundLayerList list;
    for (const std::string_view part : parts) {
        if (part.empty()) {
            return std::nullopt;
        }
        BackgroundLayer layer;
        if (lower(part) == "none") {
            layer.kind = BackgroundLayerKind::None;
        } else if (const std::optional<GradientValue> gradient = parse_gradient(part)) {
            switch (gradient->kind) {
            case GradientValue::Kind::Linear:
                layer.kind = BackgroundLayerKind::LinearGradient;
                break;
            case GradientValue::Kind::Radial:
                layer.kind = BackgroundLayerKind::RadialGradient;
                break;
            case GradientValue::Kind::Conic:
                layer.kind = BackgroundLayerKind::ConicGradient;
                break;
            }
            layer.gradient = *gradient;
        } else {
            // `url()` or a malformed stop list: outside this grammar, so the whole value is
            // rejected rather than painted as a guess.
            return std::nullopt;
        }
        list.layers[list.count++] = layer;
    }
    return list;
}

std::string format_background_layers(const BackgroundLayerList& list) {
    std::string out;
    for (std::size_t index = 0; index < list.count; ++index) {
        if (index != 0) {
            out += ", ";
        }
        const BackgroundLayer& layer = list.layers[index];
        if (layer.kind == BackgroundLayerKind::None) {
            out += "none";
            continue;
        }
        const GradientValue& gradient = layer.gradient;
        const bool linear = gradient.kind == GradientValue::Kind::Linear;
        const bool conic = gradient.kind == GradientValue::Kind::Conic;
        out += gradient.repeating ? "repeating-" : "";
        out += linear ? "linear-gradient(" : conic ? "conic-gradient(" : "radial-gradient(";
        if (linear) {
            out += format_number(gradient.linear.angle_degrees);
            out += "deg";
        } else if (conic) {
            // The prelude is printed in full so a round trip is exact, including the default angle
            // and centre, which the parser accepts and the formatter therefore always writes.
            out += "from ";
            out += format_number(gradient.conic.from_angle_degrees);
            out += "deg at ";
            out += format_number(gradient.conic.position.x * 100.0f);
            out += "% ";
            out += format_number(gradient.conic.position.y * 100.0f);
            out += '%';
        } else {
            // The geometry is printed in the explicit form so a round trip is exact; a keyword form
            // would have to be re-resolved against a box the formatter does not have.
            out += format_number(gradient.radial.radius_x);
            out += "px ";
            out += format_number(gradient.radial.radius_y);
            out += "px at ";
            out += format_number(gradient.radial.position.x * 100.0f);
            out += "% ";
            out += format_number(gradient.radial.position.y * 100.0f);
            out += '%';
        }
        const std::span<const GradientStopValue> stops = stops_of(gradient);
        for (std::size_t stop = 0; stop < stops.size(); ++stop) {
            const GradientStopValue& value = stops[stop];
            out += ", ";
            out += format_color(value.color);
            out.push_back(' ');
            out += format_number(value.offset * 100.0f);
            out.push_back('%');
        }
        out.push_back(')');
    }
    return out;
}

std::optional<std::string> interpolate_background_layers(std::string_view from, std::string_view to,
                                                         double t) {
    const std::optional<BackgroundLayerList> lhs = parse_background_layers(from);
    const std::optional<BackgroundLayerList> rhs = parse_background_layers(to);
    if (!lhs || !rhs) {
        return std::nullopt;
    }
    const float fraction =
        static_cast<float>(std::isfinite(t) ? t : 0.0); // extrapolates, like every other property

    // CSS pads the shorter list at the bottom (the end of the list), so a layer added on top of a
    // shorter list fades in over the layers that already exist instead of shifting them.
    const std::size_t count = std::max(lhs->count, rhs->count);
    BackgroundLayerList result;
    result.count = count;
    for (std::size_t index = 0; index < count; ++index) {
        const BackgroundLayer missing;
        const BackgroundLayer& a = index < lhs->count ? lhs->layers[index] : missing;
        const BackgroundLayer& b = index < rhs->count ? rhs->layers[index] : missing;
        result.layers[index] = blend_layers(a, b, fraction);
    }
    return format_background_layers(result);
}

} // namespace tessera::ui::style
