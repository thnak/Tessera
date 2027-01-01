// SPDX-License-Identifier: MIT
//
// PaintData vector payload emission. The node's background/borders are already painted and the
// active overflow/scroll clip is pushed when this runs (same placement as text runs), so a vector
// asset is clipped and damage-replayed exactly like glyphs. Geometry, content box and tint come
// from paint_content.hpp (shared with the image payload); all GPU work is the sink's job. CSS
// `fill`/`stroke`/`stroke-width`/`stroke-linecap` overrides (issue #1883 slice 6) ride the draw to
// the sink, which applies them to the decoded shape paint.

#include "paint_content.hpp"
#include "paint_typed.hpp"
#include "paint_vector.hpp"
#include "tessera/detail/text_util.hpp"
#include "tessera/foundation/value/color_value.hpp"
#include "tessera/foundation/value/keyword.hpp"
#include "tessera/foundation/value/path_data_parse.hpp"
#include "tessera/foundation/value/path_data_value.hpp"
#include "tessera/foundation/value/sampled_paint_values.hpp"
#include "tessera/foundation/value/style_value.hpp"
#include "tessera/foundation/value/svg_paint_values.hpp"
#include "tessera/foundation/value/value_codec.hpp"
#include "tessera/ui/scene/node.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <optional>
#include <string>
#include <string_view>
#include <variant>
#include <vector>

namespace tessera::ui::paint::detail {
namespace {

using rendering::path::Rgba8;
using tessera::detail::lower;
using tessera::detail::trim;

Rgba8 to_rgba8(const style::ColorRgba& color) {
    const auto byte = [](float channel) {
        return static_cast<std::uint8_t>(std::clamp(channel, 0.0f, 1.0f) * 255.0f + 0.5f);
    };
    return Rgba8{byte(color.r), byte(color.g), byte(color.b), byte(color.a)};
}

Rgba8 to_rgba8(const rhi::Color& color) {
    return to_rgba8(style::ColorRgba{color.r, color.g, color.b, color.a});
}

struct PaintValue {
    VectorPaintOverride state = VectorPaintOverride::absent;
    Rgba8 color{};
};

// Tri-state `fill`/`stroke`: absent keeps the SVG paint, none clears it, a colour replaces it.
// `currentColor` resolves against the node's `color`, which the caller passes already converted.
PaintValue read_paint(const style::ComputedStyle& style, style::PropertyId id, const char* name,
                      const Rgba8 current) {
    if (const auto typed = style.typed_color(id)) {
        return PaintValue{VectorPaintOverride::color, to_rgba8(*typed)};
    }
    const style::Keyword keyword = style.keyword(id);
    if (keyword == style::Keyword::None) {
        return PaintValue{VectorPaintOverride::none, {}};
    }
    if (keyword == style::Keyword::Currentcolor) {
        return PaintValue{VectorPaintOverride::color, current};
    }
    const style::StyleValue raw = style.find_normalized(name);
    if (raw == nullptr) {
        return PaintValue{};
    }
    const std::string token = lower(trim(*raw));
    if (token.empty()) {
        return PaintValue{};
    }
    if (style::keyword_equals(token, "none")) {
        return PaintValue{VectorPaintOverride::none, {}};
    }
    if (style::keyword_equals(token, "currentcolor")) {
        return PaintValue{VectorPaintOverride::color, current};
    }
    const style::ColorParseResult parsed = style::color_from_text(*raw);
    if (parsed.ok) {
        return PaintValue{VectorPaintOverride::color, to_rgba8(parsed.color)};
    }
    return PaintValue{};
}

std::optional<float> read_stroke_width(const style::ComputedStyle& style) {
    if (const auto typed = typed_px_length(style, style::PropertyId::StrokeWidth)) {
        return *typed;
    }
    const style::StyleValue raw = style.find_normalized("stroke-width");
    if (raw == nullptr) {
        return std::nullopt;
    }
    return style::stroke_width_from_text(*raw);
}

std::optional<rendering::path::LineCap> read_stroke_cap(const style::ComputedStyle& style) {
    const auto map = [](style::SvgStrokeLineCap cap) {
        switch (cap) {
        case style::SvgStrokeLineCap::butt:
            return rendering::path::LineCap::butt;
        case style::SvgStrokeLineCap::round:
            return rendering::path::LineCap::round;
        case style::SvgStrokeLineCap::square:
            return rendering::path::LineCap::square;
        }
        return rendering::path::LineCap::butt;
    };
    const std::string_view keyword = style.typed_keyword(style::PropertyId::StrokeLinecap);
    if (!keyword.empty()) {
        if (const auto parsed = style::stroke_linecap_from_text(keyword)) {
            return map(*parsed);
        }
    }
    if (const style::StyleValue raw = style.find_normalized("stroke-linecap"); raw != nullptr) {
        if (const auto parsed = style::stroke_linecap_from_text(*raw)) {
            return map(*parsed);
        }
    }
    return std::nullopt;
}

// The parsed `d` for this paint: the animation overlay first (a steady morphing frame is typed),
// then the style's own aggregate. A raw/hole value is parsed by `read_path_segments`.
const style::PathDataValue* typed_path_data(const style::ComputedStyle& style) {
    if (const auto* overlay = style.paint_overlay(); overlay != nullptr && overlay->path_data) {
        return &*overlay->path_data;
    }
    if (const auto* aggregate = style.aggregate(style::PropertyId::D)) {
        return std::get_if<style::PathDataValue>(aggregate);
    }
    return nullptr;
}

void append_segments(const style::PathDataValue& value,
                     std::vector<rendering::path::PathSegment>& out) {
    using rendering::path::PathSegment;
    using rendering::path::SegmentKind;
    out.reserve(value.commands.size());
    for (const style::PathDataCommand& command : value.commands) {
        SegmentKind kind = SegmentKind::close;
        switch (command.kind) {
        case style::PathDataCommandKind::move_to:
            kind = SegmentKind::move_to;
            break;
        case style::PathDataCommandKind::line_to:
            kind = SegmentKind::line_to;
            break;
        case style::PathDataCommandKind::quad_to:
            kind = SegmentKind::quad_to;
            break;
        case style::PathDataCommandKind::cubic_to:
            kind = SegmentKind::cubic_to;
            break;
        case style::PathDataCommandKind::close:
            kind = SegmentKind::close;
            break;
        }
        out.push_back(PathSegment{kind,
                                  {command.p0.x, command.p0.y},
                                  {command.p1.x, command.p1.y},
                                  {command.p2.x, command.p2.y}});
    }
}

// CSS `d`: true when the style carries geometry that replaces the asset's. `d: none` keeps the
// asset (the conservative V1 reading; the empty initial already means "use the document").
bool read_path_segments(const style::ComputedStyle& style,
                        std::vector<rendering::path::PathSegment>& out) {
    if (const style::PathDataValue* value = typed_path_data(style)) {
        append_segments(*value, out);
        return !out.empty();
    }
    const style::StyleValue raw = style.keyword_or_raw(style::PropertyId::D);
    if (!raw || raw->empty() || style::keyword_equals(lower(trim(*raw)), "none")) {
        return false;
    }
    const style::PathDataParseResult parsed = style::path_data_from_text(*raw);
    if (!parsed.ok() || parsed.value.commands.empty()) {
        return false;
    }
    append_segments(parsed.value, out);
    return !out.empty();
}

std::optional<style::SvgDashArray> read_dash_array(const style::ComputedStyle& style) {
    const style::StyleValue raw = style.find_normalized("stroke-dasharray");
    if (raw == nullptr) {
        return std::nullopt;
    }
    return style::stroke_dasharray_from_text(*raw);
}

std::optional<float> read_dash_offset(const style::ComputedStyle& style) {
    if (const auto typed = typed_px_length_or_number(style, style::PropertyId::StrokeDashoffset)) {
        return *typed;
    }
    const style::StyleValue raw = style.find_normalized("stroke-dashoffset");
    if (raw == nullptr) {
        return std::nullopt;
    }
    return style::stroke_dashoffset_from_text(*raw);
}

} // namespace

void paint_vector_content(const Node& node, const style::ComputedStyle& style,
                          const rhi::Rect& border_box, float opacity, PaintSink& sink,
                          PaintStats& stats) {
    const auto& data = node.paint_data();
    if (!data.has_value() || data->kind != PaintKind::Vector) {
        return;
    }
    const PaintVectorStyle& payload = data->vector();
    // Names longer than the cap are ignored (truncation would silently paint a different asset).
    if (payload.asset.empty() || payload.asset.size() > PaintData::kMaxAssetBytes) {
        return;
    }
    // Content box and tint are shared with the image payload; clipping is already active for the
    // node and children paint after this content.
    const std::optional<rhi::Rect> rect = content_box(node, style, border_box);
    if (!rect.has_value()) {
        return;
    }
    const Rgba8 node_color = to_rgba8(current_color(style));
    const PaintValue fill = read_paint(style, style::PropertyId::Fill, "fill", node_color);
    const PaintValue stroke = read_paint(style, style::PropertyId::Stroke, "stroke", node_color);
    const std::optional<float> stroke_width = read_stroke_width(style);
    const std::optional<rendering::path::LineCap> stroke_cap = read_stroke_cap(style);
    // CSS `d` and dashing (issue #1322). Both borrow stack/local storage that lives until the
    // synchronous draw_vector below; a recording sink copies before the span dies.
    std::vector<rendering::path::PathSegment> segments;
    bool segment_override = read_path_segments(style, segments);
    // A dynamic `Path d` carries its geometry in the payload; a CSS `d` still wins.
    const auto& image_extras = data->image().extras;
    const style::PathDataValue* run_time_path =
        image_extras ? image_extras->vector_path.get() : nullptr;
    if (!segment_override && run_time_path != nullptr) {
        if (run_time_path->commands.empty()) {
            return;
        }
        append_segments(*run_time_path, segments);
        segment_override = true;
    }
    std::array<float, style::kMaxSvgDashEntries> dash_lengths{};
    std::size_t dash_count = 0;
    if (const auto dash = read_dash_array(style); dash && dash->count > 0) {
        dash_lengths = dash->lengths;
        dash_count = dash->count;
    }
    // `pathLength` rescales the units of both, whichever rule declared them.
    const float dash_scale = image_extras ? image_extras->dash_scale : 1.0f;
    for (std::size_t i = 0; i < dash_count; ++i) {
        dash_lengths[i] *= dash_scale;
    }
    const float dash_offset = read_dash_offset(style).value_or(0.0f) * dash_scale;

    const bool color_override =
        fill.state == VectorPaintOverride::color || stroke.state == VectorPaintOverride::color;
    // A Path with `fill="currentColor"` paints a white document tinted by the node's colour
    // (`tint_current_color`). A CSS colour override must stay exact, so the node colour is baked
    // into the untouched white channel by the sink and the quad tint becomes plain opacity.
    const bool bake_current_color =
        !payload.tint.has_value() && payload.tint_current_color && color_override;
    std::optional<rhi::Color> payload_tint = payload.tint;
    if (!payload_tint.has_value() && payload.tint_current_color && !bake_current_color) {
        payload_tint = current_color(style);
    }
    const std::optional<rhi::Color> tint = content_tint(payload_tint, payload.opacity, opacity);
    if (!tint.has_value()) {
        return;
    }

    VectorDraw draw;
    draw.rect = *rect;
    draw.asset = payload.asset;
    draw.raster_width = payload.raster_width;
    draw.raster_height = payload.raster_height;
    draw.scale = payload.scale;
    draw.tint = *tint;
    draw.fill = fill.state;
    draw.fill_color = fill.color;
    draw.stroke = stroke.state;
    draw.stroke_color = stroke.color;
    draw.stroke_width = stroke_width;
    draw.stroke_cap = stroke_cap;
    if (segment_override) {
        draw.segments = segments;
    }
    if (dash_count > 0) {
        draw.dash = std::span<const float>(dash_lengths.data(), dash_count);
        draw.dash_offset = dash_offset;
    }
    if (bake_current_color) {
        draw.current_color = node_color;
    }
    sink.draw_vector(draw);
    ++stats.vectors;
}

} // namespace tessera::ui::paint::detail
