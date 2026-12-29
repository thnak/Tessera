// SPDX-License-Identifier: MIT

// The `background-image` paint path: a list of gradient layers (issue #614), each layer either a
// linear or a radial gradient (issue #613). The layer list is walked bottom to top, which is the
// CSS paint order, and each layer is resolved into the sink's own draw type.

#include "paint_background_geometry.hpp"
#include "paint_gradient.hpp"
#include "paint_mask.hpp"
#include "paint_mask_tiles.hpp"
#include "paint_properties.hpp"
#include "tessera/foundation/value/background_layers.hpp"
#include "tessera/foundation/value/gradient.hpp"
#include "tessera/foundation/value/mask_layers.hpp"
#include "tessera/rendering/gpu/mask_composite.hpp"
#include "tessera/ui/paint/background_layer_cache.hpp"
#include "tessera/ui/scene/node.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <optional>
#include <string>
#include <type_traits>
#include <variant>

namespace tessera::ui::paint::detail {
namespace {

using style::GradientStopValue;
using style::GradientValue;

// The resolved gradient in the paint pass's own terms: the stops are already fixed up against the
// box, sorted and opacity-folded, and the geometry is either an angle (linear) or a centre plus two
// radii (radial). A repeating ramp is carried as authored with `repeating` set: the renderer wraps
// it, so no period can overflow a stop cap.
struct ResolvedGradient {
    GradientValue::Kind kind = GradientValue::Kind::Linear;
    std::array<LinearGradientStop, style::kMaxGradientStops> stops{};
    std::size_t stop_count = 0;
    bool repeating = false;
    float angle_degrees = 180.0f;
    float center_x = 0.0f;
    float center_y = 0.0f;
    float radius_x = 0.0f;
    float radius_y = 0.0f;
    // Conic only: the sweep's start angle, measured from 12 o'clock clockwise.
    float from_angle_degrees = 0.0f;
};

// The least period a repeating ramp may have (in the ramp's own units, a fraction of the line). A
// shorter one is below what a float can wrap, so it paints the average colour like a zero one.
constexpr float kMinRepeatPeriod = 1.0e-6f;

// Copies the authored stops into the resolved list, folding node opacity into each alpha. A stop
// authored in px (or left without a position beside one) is placed against `line_length`, the
// length of the gradient line (linear), ray (radial) or 1 for a conic (whose stops are never px).
// Offsets are NOT clamped to 0..1: a ramp may start before the line does. A repeating ramp keeps
// its authored stops; a degenerate one (no positive period) is a single colour, the last stop's.
// `count` is capped at the authored maximum: a payload set in code can carry a larger count than
// the value grammar allows.
void copy_stops(const GradientStopValue* source, std::size_t count, style::StopPositions positions,
                float line_length, bool repeating, float opacity, ResolvedGradient& out) {
    std::array<GradientStopValue, style::kMaxGradientStops> stops{};
    count = std::min(count, style::kMaxGradientStops);
    std::copy(source, source + count, stops.begin());
    style::resolve_stop_positions(stops.data(), count, positions, line_length);
    out.stop_count = count;
    out.repeating = repeating;
    for (std::size_t index = 0; index < count; ++index) {
        out.stops[index].offset = stops[index].offset;
        const style::ColorRgba& color = stops[index].color;
        out.stops[index].color = rhi::Color{color.r, color.g, color.b, color.a * opacity};
    }
    std::stable_sort(out.stops.begin(), out.stops.begin() + out.stop_count,
                     [](const LinearGradientStop& lhs, const LinearGradientStop& rhs) {
                         return lhs.offset < rhs.offset;
                     });
    if (repeating && count >= 2 &&
        !(out.stops[count - 1].offset - out.stops[0].offset > kMinRepeatPeriod)) {
        // CSS Images 3 asks for the average colour, but Chromium (the pixel baseline, ADR-063)
        // paints the LAST stop's colour over the whole box (measured: red/green/blue, translucent
        // red then blue, radial and conic alike all come out blue), so that is what a degenerate
        // ramp is.
        const rhi::Color last = out.stops[count - 1].color;
        out.stops[0] = {0.0f, last};
        out.stop_count = 1;
        out.repeating = false;
    }
}

// The gradient line's length across `rect` for a linear gradient at `angle_degrees` (CSS Images 3
// section 3.1.1); the same expression `gpu::gradient::pack` divides by, so a px stop lands on the
// pixel the shader measures.
float linear_line_length(const rhi::Rect& rect, float angle_degrees) {
    const float radians = angle_degrees * 3.14159265358979323846f / 180.0f;
    return std::max(
        rect.width * std::abs(std::sin(radians)) + rect.height * std::abs(std::cos(radians)), 1.0f);
}

// One parsed layer value in the paint pass's terms. `rect` resolves the radial geometry, because a
// size keyword and a percentage position are relative to the box being painted.
ResolvedGradient resolve_value(const GradientValue& value, const rhi::Rect& rect, float opacity) {
    ResolvedGradient resolved;
    resolved.kind = value.kind;
    if (value.kind == GradientValue::Kind::Linear) {
        resolved.angle_degrees = value.linear.angle_degrees;
        copy_stops(value.linear.stops.data(), value.linear.stop_count, value.linear.positions,
                   linear_line_length(rect, value.linear.angle_degrees), value.repeating, opacity,
                   resolved);
        return resolved;
    }
    if (value.kind == GradientValue::Kind::Conic) {
        const style::ConicGradientValue& conic = value.conic;
        resolved.center_x = rect.x + conic.position.x * rect.width;
        resolved.center_y = rect.y + conic.position.y * rect.height;
        resolved.from_angle_degrees = conic.from_angle_degrees;
        copy_stops(conic.stops.data(), conic.stop_count, conic.positions, 1.0f, value.repeating,
                   opacity, resolved);
        return resolved;
    }
    const style::RadialGradientValue& radial = value.radial;
    resolved.center_x = rect.x + radial.position.x * rect.width;
    resolved.center_y = rect.y + radial.position.y * rect.height;
    // A size keyword resolves against the box: `farthest-corner` (the CSS default) reaches the
    // farthest corner from the centre, `closest-side` the nearest edge, and the explicit form is
    // already in px.
    const float dx = std::max(resolved.center_x - rect.x, rect.x + rect.width - resolved.center_x);
    const float dy = std::max(resolved.center_y - rect.y, rect.y + rect.height - resolved.center_y);
    const float near_x =
        std::min(resolved.center_x - rect.x, rect.x + rect.width - resolved.center_x);
    const float near_y =
        std::min(resolved.center_y - rect.y, rect.y + rect.height - resolved.center_y);
    switch (radial.size) {
    case style::RadialSize::Explicit:
        resolved.radius_x = radial.radius_x;
        resolved.radius_y = radial.radius_y;
        break;
    case style::RadialSize::ClosestSide:
        resolved.radius_x = near_x;
        resolved.radius_y = near_y;
        break;
    case style::RadialSize::FarthestSide:
        resolved.radius_x = dx;
        resolved.radius_y = dy;
        break;
    case style::RadialSize::ClosestCorner:
        resolved.radius_x = std::sqrt(near_x * near_x + near_y * near_y);
        resolved.radius_y = resolved.radius_x;
        break;
    case style::RadialSize::FarthestCorner:
    default:
        resolved.radius_x = std::sqrt(dx * dx + dy * dy);
        resolved.radius_y = resolved.radius_x;
        break;
    }
    if (radial.shape == style::RadialShape::Circle) {
        // A circle uses one radius; the larger axis keeps the whole ramp inside the box.
        resolved.radius_x = std::max(resolved.radius_x, resolved.radius_y);
        resolved.radius_y = resolved.radius_x;
    }
    // A px stop is measured along the gradient ray, whose length is the horizontal radius (a
    // circle's only one).
    copy_stops(radial.stops.data(), radial.stop_count, radial.positions, resolved.radius_x,
               value.repeating, opacity, resolved);
    return resolved;
}

// One gradient layer drawn into `tile`: resolved against the tile (a radial's size keyword and a
// percentage position are relative to the box being painted), then emitted as the sink's own draw.
// `luminance` turns every stop's alpha into its luminance times its alpha (mask-mode: luminance).
void emit_gradient(const style::BackgroundLayer& layer, const rhi::Rect& tile,
                   const RoundedClip& clip, float opacity, bool luminance, PaintSink& sink,
                   PaintStats& stats) {
    ResolvedGradient gradient = resolve_value(layer.gradient, tile, opacity);
    if (gradient.stop_count == 0) {
        return;
    }
    if (luminance) {
        for (std::size_t stop = 0; stop < gradient.stop_count; ++stop) {
            rhi::Color& color = gradient.stops[stop].color;
            color.a *= 0.2126f * color.r + 0.7152f * color.g + 0.0722f * color.b;
        }
    }
    if (gradient.kind == GradientValue::Kind::Linear) {
        GradientDraw draw;
        draw.rect = tile;
        draw.clip = clip;
        draw.angle_degrees = gradient.angle_degrees;
        draw.repeating = gradient.repeating;
        for (std::size_t stop = 0; stop < gradient.stop_count; ++stop) {
            draw.stops[stop] = gradient.stops[stop];
        }
        draw.stop_count = gradient.stop_count;
        sink.fill_linear_gradient(draw);
        ++stats.gradients;
        return;
    }
    if (gradient.kind == GradientValue::Kind::Conic) {
        ConicGradientDraw draw;
        draw.rect = tile;
        draw.clip = clip;
        draw.center_x = gradient.center_x;
        draw.center_y = gradient.center_y;
        draw.from_angle_degrees = gradient.from_angle_degrees;
        draw.repeating = gradient.repeating;
        for (std::size_t stop = 0; stop < gradient.stop_count; ++stop) {
            draw.stops[stop] = gradient.stops[stop];
        }
        draw.stop_count = gradient.stop_count;
        sink.fill_conic_gradient(draw);
        ++stats.gradients;
        return;
    }
    RadialGradientDraw draw;
    draw.rect = tile;
    draw.clip = clip;
    draw.center_x = gradient.center_x;
    draw.center_y = gradient.center_y;
    draw.radius_x = gradient.radius_x;
    draw.radius_y = gradient.radius_y;
    draw.repeating = gradient.repeating;
    for (std::size_t stop = 0; stop < gradient.stop_count; ++stop) {
        draw.stops[stop] = gradient.stops[stop];
    }
    draw.stop_count = gradient.stop_count;
    sink.fill_radial_gradient(draw);
    ++stats.gradients;
}

} // namespace

void emit_gradient_layer(const style::BackgroundLayer& layer, const rhi::Rect& tile,
                         const RoundedClip& clip, float opacity, bool luminance, PaintSink& sink,
                         PaintStats& stats) {
    emit_gradient(layer, tile, clip, opacity, luminance, sink, stats);
}

void paint_gradient(const Node& node, const style::ComputedStyle& style, const rhi::Rect& rect,
                    const Frame& frame, float opacity, PaintSink& sink, PaintStats& stats,
                    BackgroundLayerCache* const cache, const bool square_corners) {
    if (opacity <= 0.0f || rect.width <= 0.0f || rect.height <= 0.0f) {
        return;
    }
    std::optional<style::BackgroundLayerList> storage;
    const style::BackgroundLayerList* const list =
        resolve_layers(node, style, rect, cache, storage);
    if (list == nullptr || list->empty()) {
        return;
    }
    RoundedClip clip = square_corners ? RoundedClip{rect} : corner_clip(style, rect);
    if (frame.active) {
        // The quad is emitted in the node's local frame and transformed by the sink; the shader
        // tests a clip at gl_FragCoord, so the clip has to be mapped into device space too.
        if (const std::optional<RoundedClip> mapped = device_clip(clip, frame);
            mapped.has_value()) {
            clip = *mapped;
        } else {
            // A rotation or skew cannot stay a rounded rect; an unrounded clip paints the gradient
            // with square corners instead of dropping it (the overflow clip's conservative rule).
            clip.top_left = 0.0f;
            clip.top_right = 0.0f;
            clip.bottom_right = 0.0f;
            clip.bottom_left = 0.0f;
        }
    }
    const BackgroundGeometry geometry = resolve_background_geometry(style);
    if (is_initial_background_geometry(geometry)) {
        emit_background_layers(*list, rect, clip, opacity, sink, stats);
        return;
    }
    emit_background_layers_tiled(*list, geometry, rect, clip, opacity, sink, stats);
}

} // namespace tessera::ui::paint::detail
