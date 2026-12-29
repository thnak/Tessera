// SPDX-License-Identifier: MIT

#pragma once

#include "paint_properties.hpp"

#include <algorithm>
#include <optional>

// Shared content-draw helpers for PaintData payloads: text and vector runs already share the
// placement rule, and images must not drift from vectors. Not installed.
namespace tessera::ui::paint::detail {

// The node's padded content box (border box inset by padding-*), the rect a content payload is
// painted into. Empty when the insets consume the box.
[[nodiscard]] inline std::optional<rhi::Rect> content_box(const style::ComputedStyle& style,
                                                          const rhi::Rect& border_box) {
    if (border_box.width <= 0.0f || border_box.height <= 0.0f) {
        return std::nullopt;
    }
    const ParsedPaintStyle& parsed = parsed_paint_style(style);
    const float padding_left = parsed.padding_left;
    const float padding_right = parsed.padding_right;
    const float padding_top = parsed.padding_top;
    const float padding_bottom = parsed.padding_bottom;
    const float width = std::max(0.0f, border_box.width - padding_left - padding_right);
    const float height = std::max(0.0f, border_box.height - padding_top - padding_bottom);
    if (width <= 0.0f || height <= 0.0f) {
        return std::nullopt;
    }
    return rhi::Rect{border_box.x + padding_left, border_box.y + padding_top, width, height};
}

// Payload tint (white when absent) with its alpha folded with payload opacity and the node's
// effective opacity (the product of its own `opacity` and every ancestor's; see paint-pass.md
// section 14.1). Nullopt when the effective alpha is zero (nothing would be painted).
[[nodiscard]] inline std::optional<rhi::Color>
content_tint(const std::optional<rhi::Color>& payload_tint, float payload_opacity,
             float effective_opacity) {
    const float opacity = effective_opacity * std::clamp(payload_opacity, 0.0f, 1.0f);
    if (opacity <= 0.0f) {
        return std::nullopt;
    }
    rhi::Color tint = payload_tint.value_or(rhi::Color{1.0f, 1.0f, 1.0f, 1.0f});
    tint.a = std::clamp(tint.a, 0.0f, 1.0f) * opacity;
    if (tint.a <= 0.0f) {
        return std::nullopt;
    }
    return tint;
}

} // namespace tessera::ui::paint::detail
