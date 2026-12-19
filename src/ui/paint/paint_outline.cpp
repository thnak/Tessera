// SPDX-License-Identifier: MIT

#include "paint_frame.hpp"
#include "paint_outline.hpp"
#include "paint_properties.hpp"
#include "tessera/ui/style/text/text_readers.hpp"
#include "tessera/ui/style/values/outline_values.hpp"

#include <algorithm>
#include <optional>

namespace tessera::ui::paint::detail {
namespace {

struct Outline {
    float width = 0.0f;
    float offset = 0.0f;
};

// The width and offset of an outline that draws; nullopt for none, a zero width or bad text (the
// registry already dropped invalid declarations, so only a hand-built style can reach those).
std::optional<Outline> resolve(const style::ComputedStyle& style) {
    if (!parsed_paint_style(style).has_outline) {
        return std::nullopt;
    }
    const style::StyleValue line = style.keyword_or_raw(style::PropertyId::OutlineStyle);
    if (line == nullptr || !style::outline_style_paints(*line)) {
        return std::nullopt;
    }
    Outline outline;
    outline.width = 3.0f;
    if (const auto typed = style.effective_typed(style::PropertyId::OutlineWidth)) {
        if (typed->tag == style::ValueTag::Length && typed->unit == style::Unit::Px) {
            outline.width = typed->as_float();
        } else if (const auto keyword = style.keyword_or_raw(style::PropertyId::OutlineWidth);
                   keyword != nullptr) {
            outline.width = style::outline_width_from_text(*keyword).value_or(0.0f);
        } else {
            outline.width = 0.0f; // an unsupported length unit draws no outline
        }
    }
    if (const auto typed = style.effective_typed(style::PropertyId::OutlineOffset)) {
        if (typed->tag == style::ValueTag::Length && typed->unit == style::Unit::Px) {
            outline.offset = typed->as_float();
        } else if (typed->tag != style::ValueTag::Number) {
            outline.offset = 0.0f;
        }
    } else if (const auto raw = style.keyword_or_raw(style::PropertyId::OutlineOffset);
               raw != nullptr) {
        outline.offset = style::outline_offset_from_text(*raw).value_or(0.0f);
    }
    if (!(outline.width > 0.0f)) {
        return std::nullopt;
    }
    return outline;
}

} // namespace

bool has_outline(const style::ComputedStyle& style) {
    return parsed_paint_style(style).has_outline;
}

float outline_reach(const style::ComputedStyle& style) {
    const std::optional<Outline> outline = resolve(style);
    return outline.has_value() ? std::max(0.0f, outline->width + outline->offset) : 0.0f;
}

void paint_outline(const style::ComputedStyle& style, const rhi::Rect& rect, float opacity,
                   float device_scale, PaintSink& sink, PaintStats& stats) {
    const std::optional<Outline> outline = resolve(style);
    if (!outline.has_value() || opacity <= 0.0f) {
        return;
    }
    const rhi::Color current = current_color(style);
    const std::optional<rhi::Color> declared = color_value(style, "outline-color", current);
    rhi::Color color = declared.value_or(current);
    color.a *= opacity;
    if (color.a <= 0.0f) {
        return;
    }
    const float width = snap_border_width(outline->width, device_scale);
    const float grow = outline->offset + width;
    const rhi::Rect outer{rect.x - grow, rect.y - grow, rect.width + 2.0f * grow,
                          rect.height + 2.0f * grow};
    if (!(outer.width > 0.0f) || !(outer.height > 0.0f)) {
        return;
    }
    ++stats.borders;
    // No hole left (a negative offset swallowed the box): the ring is the whole rectangle.
    if (outer.width <= 2.0f * width || outer.height <= 2.0f * width) {
        sink.fill_rect(outer, color);
        return;
    }
    // The outline follows the corner radius, pushed out by the gap and the line (CSS UI 4).
    const std::optional<float> radius = uniform_radius(style);
    const float outer_radius = radius.has_value() && *radius > 0.0f ? *radius + grow : 0.0f;
    if (outer_radius > 0.0f) {
        sink.fill_rounded_ring(outer, color, clamp_radius(outer_radius, outer), width);
        return;
    }
    const float middle = outer.height - 2.0f * width;
    sink.fill_rect({outer.x, outer.y, outer.width, width}, color);
    sink.fill_rect({outer.x + outer.width - width, outer.y + width, width, middle}, color);
    sink.fill_rect({outer.x, outer.y + outer.height - width, outer.width, width}, color);
    sink.fill_rect({outer.x, outer.y + width, width, middle}, color);
}

} // namespace tessera::ui::paint::detail
