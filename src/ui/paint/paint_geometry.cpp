// SPDX-License-Identifier: MIT
//
// Rect-dependent paint geometry helpers split out of paint_properties.cpp (source-size budget).

#include "paint_properties.hpp"

#include <optional>

namespace tessera::ui::paint::detail {

std::optional<rhi::Rect> padding_box(const style::ComputedStyle& style, const rhi::Rect& rect) {
    const BorderWidths widths = border_widths(style, rect);
    const float width = rect.width - widths.left - widths.right;
    const float height = rect.height - widths.top - widths.bottom;
    if (width <= 0.0f || height <= 0.0f) {
        return std::nullopt;
    }
    return rhi::Rect{rect.x + widths.left, rect.y + widths.top, width, height};
}

std::optional<rhi::Rect> scrollport_clip(const Node& node, const style::ComputedStyle& style,
                                         const rhi::Rect& rect) {
    if (!node.has_scrollport_insets()) {
        return padding_box(style, rect);
    }
    const float width = rect.width - node.scrollport_left() - node.scrollport_right();
    const float height = rect.height - node.scrollport_top() - node.scrollport_bottom();
    if (width <= 0.0f || height <= 0.0f) {
        return std::nullopt;
    }
    return rhi::Rect{rect.x + node.scrollport_left(), rect.y + node.scrollport_top(), width,
                     height};
}

std::optional<float> uniform_radius(const style::ComputedStyle& style) {
    return parsed_paint_style(style).uniform_radius;
}

bool clips_children(const style::ComputedStyle& style) {
    return parsed_paint_style(style).clips_children;
}

RoundedClip corner_clip(const style::ComputedStyle& style, const rhi::Rect& rect) {
    const float* radii = parsed_paint_style(style).corner_radii;
    RoundedClip clip;
    clip.rect = rect;
    float* destinations[4] = {&clip.top_left, &clip.top_right, &clip.bottom_right,
                              &clip.bottom_left};
    const float limit = std::min(rect.width, rect.height) * 0.5f;
    for (int index = 0; index < 4; ++index) {
        *destinations[index] = std::clamp(radii[index], 0.0f, std::max(limit, 0.0f));
    }
    return clip;
}

ParsedPaintStyle& mutable_parsed_paint_style(const style::ComputedStyle& style) {
    (void)parsed_paint_style(style); // build the shared value first if it has storage
    if (const void* hit = style.derived_value(style::ComputedStyle::DerivedSlot::Paint)) {
        return *static_cast<ParsedPaintStyle*>(const_cast<void*>(hit));
    }
    static ParsedPaintStyle kEmpty;
    return kEmpty;
}

} // namespace tessera::ui::paint::detail
