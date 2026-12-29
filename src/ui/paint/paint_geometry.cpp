// SPDX-License-Identifier: MIT
//
// Rect-dependent paint geometry helpers split out of paint_properties.cpp (source-size budget).

#include "paint_properties.hpp"

#include <algorithm>
#include <cmath>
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

namespace {

// Below this difference between the two axes a corner is drawn circular (pixel-snapping noise).
constexpr float kCircularTolerance = 0.5f;

struct Corner {
    float x = 0.0f;
    float y = 0.0f;
};

Corner resolve_corner(const ParsedPaintStyle& parsed, int index, const rhi::Rect& rect) {
    const float value = parsed.corner_radii[index];
    if ((parsed.radius_percent & (1u << index)) != 0) {
        return {value * rect.width, value * rect.height};
    }
    return {value, value};
}

// The shared corner when all four are equal.
std::optional<Corner> shared_corner(const ParsedPaintStyle& parsed, const rhi::Rect& rect) {
    if (!parsed.radius_supported) {
        return std::nullopt;
    }
    const Corner first = resolve_corner(parsed, 0, rect);
    for (int index = 1; index < 4; ++index) {
        const Corner other = resolve_corner(parsed, index, rect);
        if (other.x != first.x || other.y != first.y) {
            return std::nullopt;
        }
    }
    return first;
}

} // namespace

std::optional<float> uniform_radius(const style::ComputedStyle& style, const rhi::Rect& rect) {
    const std::optional<Corner> corner = shared_corner(parsed_paint_style(style), rect);
    return corner ? std::optional<float>{std::min(corner->x, corner->y)} : std::nullopt;
}

std::optional<EllipticalRadius> elliptical_radius(const style::ComputedStyle& style,
                                                  const rhi::Rect& rect) {
    const ParsedPaintStyle& parsed = parsed_paint_style(style);
    if (parsed.radius_percent == 0) {
        return std::nullopt;
    }
    const std::optional<Corner> corner = shared_corner(parsed, rect);
    if (!corner || !(corner->x > 0.0f) || !(corner->y > 0.0f)) {
        return std::nullopt;
    }
    // CSS Backgrounds 3 section 5.5: one factor shrinks both axes until corners stop overlapping.
    const float factor =
        std::min({1.0f, rect.width / (2.0f * corner->x), rect.height / (2.0f * corner->y)});
    const EllipticalRadius radius{corner->x * factor, corner->y * factor};
    if (std::abs(radius.x - radius.y) < kCircularTolerance) {
        return std::nullopt;
    }
    return radius;
}

bool clips_children(const style::ComputedStyle& style) {
    return parsed_paint_style(style).clips_children;
}

RoundedClip corner_clip(const style::ComputedStyle& style, const rhi::Rect& rect) {
    const ParsedPaintStyle& parsed = parsed_paint_style(style);
    RoundedClip clip;
    clip.rect = rect;
    float* destinations[4] = {&clip.top_left, &clip.top_right, &clip.bottom_right,
                              &clip.bottom_left};
    const float limit = std::min(rect.width, rect.height) * 0.5f;
    for (int index = 0; index < 4; ++index) {
        const Corner corner = resolve_corner(parsed, index, rect);
        *destinations[index] =
            std::clamp(std::min(corner.x, corner.y), 0.0f, std::max(limit, 0.0f));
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
