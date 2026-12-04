// SPDX-License-Identifier: MIT

// The `background-image` paint path: a list of gradient layers (issue #614), each layer either a
// linear or a radial gradient (issue #613). The layer list is walked bottom to top, which is the
// CSS paint order, and each layer is resolved into the sink's own draw type.

#include "paint_gradient.hpp"
#include "paint_mask_tiles.hpp"
#include "paint_properties.hpp"
#include "tessera/rendering/gpu/mask_composite.hpp"
#include "tessera/ui/paint/background_layer_cache.hpp"
#include "tessera/ui/scene/node.hpp"
#include "tessera/ui/style/background_layers.hpp"
#include "tessera/ui/style/gradient.hpp"
#include "tessera/ui/style/mask_layers.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <optional>
#include <string>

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

// A payload gradient (set in code) wins; otherwise the stylesheet's `background-image` feeds the
// list. Reading it from the resolved style keeps themes, `var()` and state rules working without
// the scene holding a second copy. Empty when there is nothing to paint.
//
// Returns the list to paint, or null when there is none. A list is 1.6 KiB, so it is never copied
// or zero-filled on the way out: a cache hit returns the cache's own entry, and only a payload
// gradient or an uncached parse is built, into `storage` (empty on entry, owned by the caller).
const style::BackgroundLayerList* resolve_layers(const Node& node, const style::ComputedStyle& style,
                                                 const rhi::Rect& rect,
                                                 BackgroundLayerCache* const cache,
                                                 std::optional<style::BackgroundLayerList>& storage) {
    const auto& data = node.paint_data();
    if (data && data->gradient) {
        style::BackgroundLayerList& list = storage.emplace();
        // A payload may carry more stops than the value grammar allows (a caller can set any
        // count); the layer list is fixed-size, so clamp here rather than write past its array.
        // Its offsets are clamped to 0..1 as the payload contract says; only a stylesheet value
        // may place a stop outside the line.
        const std::size_t stops = std::min(data->gradient->stop_count, style::kMaxGradientStops);
        style::BackgroundLayer& layer = list.layers[0];
        const bool conic = data->gradient->shape == GradientShape::Conic;
        layer.kind = conic                         ? style::BackgroundLayerKind::ConicGradient
                     : data->gradient->is_radial() ? style::BackgroundLayerKind::RadialGradient
                                                   : style::BackgroundLayerKind::LinearGradient;
        layer.gradient.kind = conic                         ? GradientValue::Kind::Conic
                              : data->gradient->is_radial() ? GradientValue::Kind::Radial
                                                            : GradientValue::Kind::Linear;
        layer.gradient.repeating = data->gradient->repeating;
        // The three shapes share one union slot (issue #731), so each branch constructs the member
        // it writes: a union member's default member initializers do not run when it is not the one
        // the constructor activated.
        if (conic) {
            style::ConicGradientValue value{};
            value.from_angle_degrees = data->gradient->from_angle_degrees;
            value.position.x = data->gradient->radial.center_x;
            value.position.y = data->gradient->radial.center_y;
            value.stop_count = stops;
            for (std::size_t index = 0; index < stops; ++index) {
                const LinearGradientStop& stop = data->gradient->stops[index];
                value.stops[index].offset = std::clamp(stop.offset, 0.0f, 1.0f);
                value.stops[index].color =
                    style::ColorRgba{stop.color.r, stop.color.g, stop.color.b, stop.color.a};
            }
            layer.gradient.conic = value;
        } else if (data->gradient->is_radial()) {
            style::RadialGradientValue radial{};
            radial.size = style::RadialSize::Explicit;
            radial.shape = style::RadialShape::Ellipse;
            // The payload's geometry is a fraction of the box, so it is resolved here; the
            // stylesheet's explicit radii are already px and are used as they are.
            radial.radius_x = data->gradient->radial.radius_x * rect.width;
            radial.radius_y = data->gradient->radial.radius_y * rect.height;
            radial.position.x = data->gradient->radial.center_x;
            radial.position.y = data->gradient->radial.center_y;
            radial.stop_count = stops;
            for (std::size_t index = 0; index < stops; ++index) {
                const LinearGradientStop& stop = data->gradient->stops[index];
                radial.stops[index].offset = std::clamp(stop.offset, 0.0f, 1.0f);
                radial.stops[index].color =
                    style::ColorRgba{stop.color.r, stop.color.g, stop.color.b, stop.color.a};
            }
            layer.gradient.radial = radial;
        } else {
            style::LinearGradientValue linear{};
            linear.angle_degrees = data->gradient->angle_degrees;
            linear.stop_count = stops;
            for (std::size_t index = 0; index < stops; ++index) {
                const LinearGradientStop& stop = data->gradient->stops[index];
                linear.stops[index].offset = std::clamp(stop.offset, 0.0f, 1.0f);
                linear.stops[index].color =
                    style::ColorRgba{stop.color.r, stop.color.g, stop.color.b, stop.color.a};
            }
            layer.gradient.linear = linear;
        }
        list.count = 1;
        return &list;
    }
    const auto image = style.find(style::PropertyId::BackgroundImage);
    if (image == nullptr) {
        return nullptr;
    }
    // One parse per *style*, not per painted node per frame (issue #733 item 2). A null cache is
    // the uncached path and parses every call, byte-identical to before the cache existed.
    if (cache != nullptr) {
        const auto& parsed = cache->get(*image).parsed;
        return parsed ? &*parsed : nullptr;
    }
    storage = style::parse_background_layers(*image);
    return storage ? &*storage : nullptr;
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

// The four geometry lists of a mask (mask_layers.hpp). An absent or unparsable list is the initial
// value on every layer, which is what an empty list answers.
struct MaskGeometry {
    style::MaskValueList<style::MaskSize> sizes;
    style::MaskValueList<style::MaskPosition> positions;
    style::MaskValueList<style::MaskRepeat> repeats;
    style::MaskValueList<style::MaskMode> modes;
    style::MaskValueList<style::MaskBox> origins;
    style::MaskValueList<style::MaskBox> clips;
    style::MaskValueList<style::MaskComposite> composites;
    // The three boxes of the node, indexed by MaskBox (NoClip uses the border box).
    std::array<rhi::Rect, 4> boxes{};
};

// The padding box is the border box inside the borders, the content box is the padding box inside
// the padding (CSS Box 3); an inset that eats a whole axis leaves an empty box.
void resolve_mask_boxes(const style::ComputedStyle& style, const rhi::Rect& border,
                        MaskGeometry& geometry) {
    const auto inset = [](const rhi::Rect& box, float left, float top, float right, float bottom) {
        return rhi::Rect{box.x + left, box.y + top, std::max(0.0f, box.width - left - right),
                         std::max(0.0f, box.height - top - bottom)};
    };
    const BorderWidths widths = border_widths(style, border);
    const rhi::Rect padding = inset(border, widths.left, widths.top, widths.right, widths.bottom);
    const auto pad = [&style](const char* name) {
        return length_value(style, name).value_or(0.0f);
    };
    const rhi::Rect content = inset(padding, pad("padding-left"), pad("padding-top"),
                                    pad("padding-right"), pad("padding-bottom"));
    geometry.boxes = {border, padding, content, border};
}

rendering::gpu::MaskCompositeOp composite_op(style::MaskComposite value) {
    switch (value) {
    case style::MaskComposite::Subtract:
        return rendering::gpu::MaskCompositeOp::Subtract;
    case style::MaskComposite::Intersect:
        return rendering::gpu::MaskCompositeOp::Intersect;
    case style::MaskComposite::Exclude:
        return rendering::gpu::MaskCompositeOp::Exclude;
    case style::MaskComposite::Add:
    default:
        return rendering::gpu::MaskCompositeOp::Add;
    }
}

// One mask layer's tiles, inside the `mask-origin` box and cut to the `mask-clip` box.
void emit_mask_layer(const style::BackgroundLayer& layer, std::size_t index,
                     const RoundedClip& clip, float opacity, PaintSink& sink, PaintStats& stats,
                     const MaskGeometry& geometry) {
    const bool luminance = geometry.modes.at_layer(index) == style::MaskMode::Luminance;
    const style::MaskBox origin = geometry.origins.at_layer(index);
    const MaskTiling tiling = compute_mask_tiles(
        geometry.boxes[static_cast<std::size_t>(origin)], geometry.sizes.at_layer(index),
        geometry.positions.at_layer(index), geometry.repeats.at_layer(index));
    // A zero-size tile or area paints nothing for this layer.
    if (tiling.count == 0) {
        return;
    }
    if (tiling.truncated) {
        ++stats.mask_layers_truncated;
    }
    // `mask-clip` is the painting area: a tile outside it is cut away, and `no-clip` keeps it.
    const style::MaskBox clip_box = geometry.clips.at_layer(index);
    const rhi::Rect& clip_rect = geometry.boxes[static_cast<std::size_t>(clip_box)];
    const bool clipped = clip_box != style::MaskBox::NoClip;
    if (clipped && (clip_rect.width <= 0.0f || clip_rect.height <= 0.0f)) {
        return;
    }
    const bool cut = clipped && !tiles_within(tiling, clip_rect);
    if (cut) {
        sink.push_clip(RoundedClip{clip_rect, 0.0f, 0.0f, 0.0f, 0.0f});
    }
    for (std::size_t tile = 0; tile < tiling.count; ++tile) {
        emit_gradient(layer, tiling.tiles[tile], clip, opacity, luminance, sink, stats);
    }
    if (cut) {
        sink.pop_clip();
    }
}

// Walks a resolved layer list bottom to top and emits each gradient. Shared by the
// `background-image` paint and the `mask-image` paint (issue #617): the same grammar and the same
// draws, only the property read and the destination (the node's background, or a layer's mask
// target) differ. `geometry` is the mask's per-layer size/position/repeat/mode, null for a
// background.
void emit_layers(const style::BackgroundLayerList& list, const rhi::Rect& rect,
                 const RoundedClip& clip, float opacity, PaintSink& sink, PaintStats& stats,
                 const MaskGeometry* geometry = nullptr) {
    // CSS paints the LAST layer first and the FIRST layer on top (Backgrounds 3 section 2.1), so
    // the list is walked backwards. Each layer is a full-box fill, so a later (lower) layer is only
    // visible where the layers above it are translucent.
    for (std::size_t index = list.count; index-- > 0;) {
        const style::BackgroundLayer& layer = list.layers[index];
        const bool transparent = layer.kind == style::BackgroundLayerKind::None;
        if (geometry == nullptr) {
            if (!transparent) {
                emit_gradient(layer, rect, clip, opacity, false, sink, stats);
            }
            continue;
        }
        // The bottom layer has nothing below it, so its operator is ignored (Chromium does the
        // same). A sink that cannot combine this layer drops it, so the mask only ever loses what
        // it could not express; a transparent layer still counts, because intersecting or
        // subtracting nothing empties what is below.
        const rendering::gpu::MaskCompositeOp op =
            index + 1 == list.count ? rendering::gpu::MaskCompositeOp::Add
                                    : composite_op(geometry->composites.at_layer(index));
        const bool adds = op == rendering::gpu::MaskCompositeOp::Add;
        if (transparent && (adds || op == rendering::gpu::MaskCompositeOp::Exclude)) {
            continue; // nothing is added and nothing is removed
        }
        if (!adds && !sink.begin_mask_layer(op)) {
            continue;
        }
        if (!transparent) {
            emit_mask_layer(layer, index, clip, opacity, sink, stats, *geometry);
        }
        if (!adds) {
            sink.end_mask_layer();
        }
    }
}

} // namespace

void paint_gradient(const Node& node, const style::ComputedStyle& style, const rhi::Rect& rect,
                    float opacity, PaintSink& sink, PaintStats& stats,
                    BackgroundLayerCache* const cache) {
    if (opacity <= 0.0f || rect.width <= 0.0f || rect.height <= 0.0f) {
        return;
    }
    std::optional<style::BackgroundLayerList> storage;
    const style::BackgroundLayerList* const list = resolve_layers(node, style, rect, cache, storage);
    if (list == nullptr || list->empty()) {
        return;
    }
    emit_layers(*list, rect, corner_clip(style, rect), opacity, sink, stats);
}

bool has_mask_image(const style::ComputedStyle& style) {
    const auto image = style.find(style::PropertyId::MaskImage);
    if (image == nullptr) {
        return false;
    }
    const std::optional<style::BackgroundLayerList> parsed = style::parse_background_layers(*image);
    return parsed.has_value() && !parsed->empty() &&
           std::any_of(parsed->layers.begin(), parsed->layers.begin() + parsed->count,
                       [](const style::BackgroundLayer& layer) {
                           return layer.kind != style::BackgroundLayerKind::None;
                       });
}

void paint_mask_image(const style::ComputedStyle& style, const rhi::Rect& rect, PaintSink& sink,
                      PaintStats& stats) {
    const auto image = style.find(style::PropertyId::MaskImage);
    if (image == nullptr || rect.width <= 0.0f || rect.height <= 0.0f) {
        return;
    }
    const std::optional<style::BackgroundLayerList> parsed = style::parse_background_layers(*image);
    if (!parsed.has_value() || parsed->empty()) {
        return;
    }
    MaskGeometry geometry;
    const auto read = [&style](const char* name, auto& out, auto parse) {
        if (const auto text = style.find(name)) {
            if (auto parsed = parse(*text)) {
                out = *parsed;
            }
        }
    };
    read("mask-size", geometry.sizes, style::parse_mask_size_list);
    read("mask-position", geometry.positions, style::parse_mask_position_list);
    read("mask-repeat", geometry.repeats, style::parse_mask_repeat_list);
    read("mask-mode", geometry.modes, style::parse_mask_mode_list);
    read("mask-origin", geometry.origins, style::parse_mask_origin_list);
    read("mask-clip", geometry.clips, style::parse_mask_clip_list);
    read("mask-composite", geometry.composites, style::parse_mask_composite_list);
    resolve_mask_boxes(style, rect, geometry);
    // The mask areas are never rounded by border-radius, and the mask's own alpha is the whole
    // value, so there is no node opacity to fold in.
    emit_layers(*parsed, rect, RoundedClip{rect, 0.0f, 0.0f, 0.0f, 0.0f}, 1.0f, sink, stats,
                &geometry);
}

} // namespace tessera::ui::paint::detail
