// SPDX-License-Identifier: MIT

#include "animation_paint_values.hpp"
#include "tessera/foundation/value/color_value.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>

namespace tessera::ui::animation {
namespace {

using style::BackgroundLayer;
using style::BackgroundLayerKind;
using style::BackgroundLayerList;
using style::BoxShadowListValue;
using style::BoxShadowValue;
using style::ColorRgba;
using style::GradientStopValue;
using style::GradientValue;
using style::LayerPosition;
using style::LayerPositionAxis;
using style::LayerPositionList;
using style::LayerRepeat;
using style::LayerRepeatKind;
using style::LayerRepeatList;
using style::LayerSize;
using style::LayerSizeList;
using style::TextShadowListValue;
using style::TextShadowValue;

// Same precision contract as the text interpolators (`transform_typed.cpp`): every blended number
// is written through `%.4f`, so the typed record equals what the old text path painted.
float round_number(double value) {
    if (std::abs(value) < 0.00005) {
        return 0.0f;
    }
    char buffer[64] = {};
    std::snprintf(buffer, sizeof(buffer), "%.4f", value);
    return std::strtof(buffer, nullptr);
}

// The colour a CSS text round trip yields: 8-bit channels and alpha rounded to three decimals.
ColorRgba css_round_color(const ColorRgba& color) {
    const auto channel = [](float value) {
        const float clamped = std::clamp(value, 0.0f, 1.0f);
        return static_cast<float>(std::lround(clamped * 255.0f)) / 255.0f;
    };
    ColorRgba out;
    out.r = channel(color.r);
    out.g = channel(color.g);
    out.b = channel(color.b);
    const float alpha = std::clamp(color.a, 0.0f, 1.0f);
    if (std::abs(alpha - 1.0f) < 0.0005f) {
        out.a = 1.0f;
    } else {
        char buffer[32] = {};
        std::snprintf(buffer, sizeof(buffer), "%.3f", alpha);
        out.a = std::strtof(buffer, nullptr);
    }
    return out;
}

float lerp(float from, float to, double t) {
    return static_cast<float>(from + (to - from) * t);
}

} // namespace

std::optional<BoxShadowListValue> interpolate_box_shadow_typed(const BoxShadowListValue& from,
                                                               const BoxShadowListValue& to,
                                                               double t) {
    if (!std::isfinite(t) || from.count > style::kMaxTypedBoxShadows ||
        to.count > style::kMaxTypedBoxShadows) {
        return std::nullopt;
    }
    BoxShadowListValue result;
    result.count = std::max(from.count, to.count);
    for (std::size_t index = 0; index < result.count; ++index) {
        BoxShadowValue a;
        BoxShadowValue b;
        a.color = ColorRgba{0.0f, 0.0f, 0.0f, 0.0f};
        b.color = ColorRgba{0.0f, 0.0f, 0.0f, 0.0f};
        if (index < from.count) {
            a = from.items[index];
            b.inset = a.inset;
        }
        if (index < to.count) {
            b = to.items[index];
            if (index >= from.count) {
                a.inset = b.inset;
            }
        }
        if (a.current_color || b.current_color || a.inset != b.inset) {
            return std::nullopt;
        }
        BoxShadowValue layer;
        layer.inset = a.inset;
        layer.offset_x = round_number(lerp(a.offset_x, b.offset_x, t));
        layer.offset_y = round_number(lerp(a.offset_y, b.offset_y, t));
        layer.blur = std::max(0.0f, round_number(lerp(a.blur, b.blur, t)));
        layer.spread = round_number(lerp(a.spread, b.spread, t));
        layer.color =
            css_round_color(style::interpolate_color(a.color, b.color, static_cast<float>(t)));
        result.items[index] = layer;
    }
    return result;
}

std::optional<TextShadowListValue> interpolate_text_shadow_typed(const TextShadowListValue& from,
                                                                 const TextShadowListValue& to,
                                                                 double t) {
    if (!std::isfinite(t) || from.count > style::kMaxTypedTextShadows ||
        to.count > style::kMaxTypedTextShadows) {
        return std::nullopt;
    }
    TextShadowListValue result;
    result.count = std::max(from.count, to.count);
    for (std::size_t index = 0; index < result.count; ++index) {
        TextShadowValue a;
        TextShadowValue b;
        a.color = ColorRgba{0.0f, 0.0f, 0.0f, 0.0f};
        b.color = ColorRgba{0.0f, 0.0f, 0.0f, 0.0f};
        if (index < from.count) {
            a = from.items[index];
        }
        if (index < to.count) {
            b = to.items[index];
        }
        if (a.current_color || b.current_color) {
            return std::nullopt;
        }
        TextShadowValue layer;
        layer.offset_x = round_number(lerp(a.offset_x, b.offset_x, t));
        layer.offset_y = round_number(lerp(a.offset_y, b.offset_y, t));
        layer.blur = std::max(0.0f, round_number(lerp(a.blur, b.blur, t)));
        layer.color =
            css_round_color(style::interpolate_color(a.color, b.color, static_cast<float>(t)));
        result.items[index] = layer;
    }
    return result;
}

namespace {

std::size_t blend_stops(std::array<GradientStopValue, style::kMaxGradientStops>& result,
                        const GradientStopValue* from, std::size_t from_count,
                        const GradientStopValue* to, std::size_t to_count, double t) {
    const std::size_t count = std::max(from_count, to_count);
    for (std::size_t index = 0; index < count; ++index) {
        const GradientStopValue& a = from[std::min(index, from_count - 1)];
        const GradientStopValue& b = to[std::min(index, to_count - 1)];
        GradientStopValue& stop = result[index];
        const float percent = round_number(lerp(a.offset * 100.0f, b.offset * 100.0f, t));
        stop.offset = percent * 0.01f;
        stop.color =
            css_round_color(style::interpolate_color(a.color, b.color, static_cast<float>(t)));
    }
    return count;
}

} // namespace

std::optional<BackgroundLayerList>
interpolate_background_image_typed(const BackgroundLayerList& from, const BackgroundLayerList& to,
                                   double t) {
    if (!std::isfinite(t) || from.count != 1 || to.count != 1) {
        return std::nullopt;
    }
    const BackgroundLayer& left = from.layers[0];
    const BackgroundLayer& right = to.layers[0];
    if (left.kind != BackgroundLayerKind::LinearGradient &&
        left.kind != BackgroundLayerKind::RadialGradient &&
        left.kind != BackgroundLayerKind::None) {
        return std::nullopt;
    }
    if (right.kind == BackgroundLayerKind::None || left.kind != right.kind) {
        return std::nullopt;
    }
    const GradientValue& a = left.gradient;
    const GradientValue& b = right.gradient;
    if (a.kind != b.kind || a.repeating != b.repeating || a.kind == GradientValue::Kind::Conic) {
        return std::nullopt;
    }
    if (a.kind == GradientValue::Kind::Linear) {
        if (a.linear.positions.pending() || b.linear.positions.pending() ||
            a.linear.stop_count == 0 || b.linear.stop_count == 0) {
            return std::nullopt;
        }
    } else {
        if (a.radial.positions.pending() || b.radial.positions.pending() ||
            a.radial.stop_count == 0 || b.radial.stop_count == 0 ||
            a.radial.shape != b.radial.shape) {
            return std::nullopt;
        }
    }
    BackgroundLayerList result;
    result.count = 1;
    BackgroundLayer& layer = result.layers[0];
    layer.kind = left.kind;
    layer.gradient.kind = a.kind;
    layer.gradient.repeating = a.repeating;
    std::array<GradientStopValue, style::kMaxGradientStops> stops{};
    std::size_t count = 0;
    if (a.kind == GradientValue::Kind::Linear) {
        count = blend_stops(stops, a.linear.stops.data(), a.linear.stop_count,
                            b.linear.stops.data(), b.linear.stop_count, t);
        layer.gradient.linear.angle_degrees =
            round_number(lerp(a.linear.angle_degrees, b.linear.angle_degrees, t));
        layer.gradient.linear.stop_count = count;
        for (std::size_t index = 0; index < count; ++index) {
            layer.gradient.linear.stops[index] = stops[index];
        }
    } else {
        count = blend_stops(stops, a.radial.stops.data(), a.radial.stop_count,
                            b.radial.stops.data(), b.radial.stop_count, t);
        style::RadialGradientValue radial;
        radial.shape = a.radial.shape;
        radial.size = style::RadialSize::Explicit;
        radial.radius_x = round_number(lerp(a.radial.radius_x, b.radial.radius_x, t));
        radial.radius_y = round_number(lerp(a.radial.radius_y, b.radial.radius_y, t));
        radial.position.x =
            round_number(lerp(a.radial.position.x * 100.0f, b.radial.position.x * 100.0f, t)) *
            0.01f;
        radial.position.y =
            round_number(lerp(a.radial.position.y * 100.0f, b.radial.position.y * 100.0f, t)) *
            0.01f;
        radial.stop_count = count;
        for (std::size_t index = 0; index < count; ++index) {
            radial.stops[index] = stops[index];
        }
        layer.gradient.radial = radial;
    }
    return result;
}

namespace {

bool blend_size_axis(const style::LayerLength& from, const style::LayerLength& to, double t,
                     style::LayerLength& out) {
    if (from.kind != to.kind) {
        return false;
    }
    out.kind = from.kind;
    if (from.kind == style::LayerLength::Kind::Auto) {
        return true;
    }
    out.value = round_number(lerp(from.value, to.value, t));
    return true;
}

bool blend_position_axis(const LayerPositionAxis& from, const LayerPositionAxis& to, double t,
                         LayerPositionAxis& out) {
    if (from.px != 0.0f && to.px != 0.0f && from.fraction != to.fraction) {
        return false; // different edge keywords with offsets: discrete
    }
    // A zero axis (0px / 0%) is neutral for either unit, matching the clip-path blend rule.
    if (from.fraction == 0.0f && from.px == 0.0f && to.fraction != 0.0f && to.px == 0.0f) {
        out.fraction = round_number(to.fraction * 100.0f * t) * 0.01f;
        out.px = 0.0f;
        return true;
    }
    if (to.fraction == 0.0f && to.px == 0.0f && from.fraction != 0.0f && from.px == 0.0f) {
        out.fraction = round_number(from.fraction * 100.0f * (1.0 - t)) * 0.01f;
        out.px = 0.0f;
        return true;
    }
    out.fraction = round_number(lerp(from.fraction * 100.0f, to.fraction * 100.0f, t)) * 0.01f;
    out.px = round_number(lerp(from.px, to.px, t));
    return true;
}

} // namespace

std::optional<LayerSizeList> interpolate_background_size_typed(const LayerSizeList& from,
                                                               const LayerSizeList& to, double t) {
    if (!std::isfinite(t) || from.count == 0 || from.count != to.count) {
        return std::nullopt;
    }
    LayerSizeList result;
    result.count = from.count;
    for (std::size_t index = 0; index < from.count; ++index) {
        const LayerSize& a = from.values[index];
        const LayerSize& b = to.values[index];
        LayerSize& out = result.values[index];
        if (a.cover || a.contain || b.cover || b.contain) {
            if (a.cover != b.cover || a.contain != b.contain) {
                return std::nullopt;
            }
            out = a;
            continue;
        }
        out.cover = false;
        out.contain = false;
        if (!blend_size_axis(a.width, b.width, t, out.width) ||
            !blend_size_axis(a.height, b.height, t, out.height)) {
            return std::nullopt;
        }
    }
    return result;
}

std::optional<LayerPositionList>
interpolate_background_position_typed(const LayerPositionList& from, const LayerPositionList& to,
                                      double t) {
    if (!std::isfinite(t) || from.count == 0 || from.count != to.count) {
        return std::nullopt;
    }
    LayerPositionList result;
    result.count = from.count;
    for (std::size_t index = 0; index < from.count; ++index) {
        const LayerPosition& a = from.values[index];
        const LayerPosition& b = to.values[index];
        LayerPosition& out = result.values[index];
        if (!blend_position_axis(a.x, b.x, t, out.x) || !blend_position_axis(a.y, b.y, t, out.y)) {
            return std::nullopt;
        }
    }
    return result;
}

} // namespace tessera::ui::animation
