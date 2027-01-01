// SPDX-License-Identifier: MIT

#pragma once

#include "paint_properties.hpp"
#include "tessera/ui/scene/node.hpp"

#include <algorithm>
#include <optional>

// Shared content-draw helpers for PaintData payloads: text and vector runs already share the
// placement rule, and images must not drift from vectors. Not installed.
namespace tessera::ui::paint::detail {

struct Padding {
    float left = 0.0f;
    float top = 0.0f;
    float right = 0.0f;
    float bottom = 0.0f;
};

// The padding paint draws `node`'s content inside. A side the style resolves by itself is the
// parsed value. A percentage, a container or viewport unit, `em` or a math function needs the box
// it was resolved against, so it is what layout applied: the node's content insets less the border.
// A node no layout has reached keeps the parsed value.
[[nodiscard]] inline Padding used_padding(const Node& node, const ParsedPaintStyle& parsed) {
    Padding out{parsed.padding_left, parsed.padding_top, parsed.padding_right,
                parsed.padding_bottom};
    if (parsed.relative_padding == 0) {
        return out;
    }
    const float left = node.used_content_left();
    const float top = node.used_content_top();
    const float width = node.used_content_width();
    const float height = node.used_content_height();
    if (left == 0.0f && top == 0.0f && width == 0.0f && height == 0.0f) {
        return out;
    }
    const rhi::Rect& bounds = node.bounds();
    if ((parsed.relative_padding & kPadLeft) != 0) {
        out.left = std::max(0.0f, left - parsed.border_left);
    }
    if ((parsed.relative_padding & kPadTop) != 0) {
        out.top = std::max(0.0f, top - parsed.border_top);
    }
    if ((parsed.relative_padding & kPadRight) != 0) {
        out.right = std::max(0.0f, bounds.width - left - width - parsed.border_right);
    }
    if ((parsed.relative_padding & kPadBottom) != 0) {
        out.bottom = std::max(0.0f, bounds.height - top - height - parsed.border_bottom);
    }
    return out;
}

// The node's padded content box (border box inset by padding-*), the rect a content payload is
// painted into. Empty when the insets consume the box.
[[nodiscard]] inline std::optional<rhi::Rect>
content_box(const Node& node, const style::ComputedStyle& style, const rhi::Rect& border_box) {
    if (border_box.width <= 0.0f || border_box.height <= 0.0f) {
        return std::nullopt;
    }
    const auto [padding_left, padding_top, padding_right, padding_bottom] =
        used_padding(node, parsed_paint_style(style));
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
