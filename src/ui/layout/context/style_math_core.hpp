// SPDX-License-Identifier: MIT
//
// Float and length arithmetic compatible with the old engine, for the formatting contexts
// (ADR-143): the undefined (NaN) helpers, the physical-edge accessors, and the dimension resolution
// shared by every context. The flex-axis mapping lives in flex_math.hpp; style_math.hpp includes
// both.

#pragma once

#include "calc_length.hpp"
#include "context/layout_node.hpp"
#include "context/resolved_style.hpp"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <limits>

namespace tessera::ui::layout::ctx::style_math {

inline constexpr float kUndefined = std::numeric_limits<float>::quiet_NaN();

[[nodiscard]] constexpr bool is_undefined(float value) noexcept {
    return value != value;
}
[[nodiscard]] constexpr bool is_defined(float value) noexcept {
    return !is_undefined(value);
}
[[nodiscard]] constexpr float max_or_defined(float a, float b) noexcept {
    if (is_defined(a) && is_defined(b)) {
        return std::max(a, b);
    }
    return is_undefined(a) ? b : a;
}
[[nodiscard]] constexpr float min_or_defined(float a, float b) noexcept {
    if (is_defined(a) && is_defined(b)) {
        return std::min(a, b);
    }
    return is_undefined(a) ? b : a;
}
[[nodiscard]] inline bool inexact_equals(float a, float b) noexcept {
    if (is_defined(a) && is_defined(b)) {
        return std::abs(a - b) < 0.0001f;
    }
    return is_undefined(a) && is_undefined(b);
}

enum class PhysicalEdge : std::uint8_t { Left = 0, Top = 1, Right = 2, Bottom = 3 };
enum class Dimension : std::uint8_t { Width = 0, Height = 1 };
// StyleLength semantics: points resolve to their value; percent multiplies by 0.01 * reference
// (undefined reference propagates NaN); Auto and undefined resolve undefined.
[[nodiscard]] inline float resolve_length(const Length& length, float reference) noexcept {
    switch (length.kind) {
    case Length::Kind::Points:
        return length.value;
    case Length::Kind::Percent:
        return length.value * reference * 0.01f;
    case Length::Kind::Calc:
        return resolve_calc(length, reference);
    case Length::Kind::Auto:
    case Length::Kind::Invalid:
        return kUndefined;
    }
    return kUndefined;
}

[[nodiscard]] inline float edge_resolved(const Length& edge, float reference,
                                         float default_value) noexcept {
    const float value = resolve_length(edge, reference);
    return is_defined(value) ? value : default_value;
}

[[nodiscard]] constexpr bool length_is_defined_for_size(const Length& length) noexcept {
    return length.is_defined();
}

// One of the physical edge arrays (margin/padding/border) resolved in points. Percentages resolve
// against the containing block width (`width_size`, the parent's inner width, as the old engine
// does).
[[nodiscard]] inline float margin_value(const ResolvedStyle& style, PhysicalEdge edge,
                                        float width_size) noexcept {
    const Length* value = &style.margin.left;
    switch (edge) {
    case PhysicalEdge::Left:
        value = &style.margin.left;
        break;
    case PhysicalEdge::Top:
        value = &style.margin.top;
        break;
    case PhysicalEdge::Right:
        value = &style.margin.right;
        break;
    case PhysicalEdge::Bottom:
        value = &style.margin.bottom;
        break;
    }
    return edge_resolved(*value, width_size, 0.0f);
}

[[nodiscard]] inline bool margin_is_auto(const ResolvedStyle& style, PhysicalEdge edge) noexcept {
    switch (edge) {
    case PhysicalEdge::Left:
        return style.margin.left.is_auto();
    case PhysicalEdge::Top:
        return style.margin.top.is_auto();
    case PhysicalEdge::Right:
        return style.margin.right.is_auto();
    case PhysicalEdge::Bottom:
        return style.margin.bottom.is_auto();
    }
    return false;
}

[[nodiscard]] inline float padding_value(const ResolvedStyle& style, PhysicalEdge edge,
                                         float width_size) noexcept {
    const Length* value = &style.padding.left;
    switch (edge) {
    case PhysicalEdge::Left:
        value = &style.padding.left;
        break;
    case PhysicalEdge::Top:
        value = &style.padding.top;
        break;
    case PhysicalEdge::Right:
        value = &style.padding.right;
        break;
    case PhysicalEdge::Bottom:
        value = &style.padding.bottom;
        break;
    }
    const float resolved = edge_resolved(*value, width_size, 0.0f);
    return std::max(resolved, 0.0f);
}

[[nodiscard]] inline float border_value(const ResolvedStyle& style, PhysicalEdge edge) noexcept {
    const Length* value = &style.border.left;
    switch (edge) {
    case PhysicalEdge::Left:
        value = &style.border.left;
        break;
    case PhysicalEdge::Top:
        value = &style.border.top;
        break;
    case PhysicalEdge::Right:
        value = &style.border.right;
        break;
    case PhysicalEdge::Bottom:
        value = &style.border.bottom;
        break;
    }
    return value->is_points() ? std::max(value->value, 0.0f) : 0.0f;
}

[[nodiscard]] inline float inset_value(const ResolvedStyle& style, PhysicalEdge edge,
                                       float reference) noexcept {
    const Length* value = &style.inset_left;
    switch (edge) {
    case PhysicalEdge::Left:
        value = &style.inset_left;
        break;
    case PhysicalEdge::Top:
        value = &style.inset_top;
        break;
    case PhysicalEdge::Right:
        value = &style.inset_right;
        break;
    case PhysicalEdge::Bottom:
        value = &style.inset_bottom;
        break;
    }
    return edge_resolved(*value, reference, 0.0f);
}

[[nodiscard]] inline bool inset_is_defined(const ResolvedStyle& style, PhysicalEdge edge) noexcept {
    const Length* value = &style.inset_left;
    switch (edge) {
    case PhysicalEdge::Left:
        value = &style.inset_left;
        break;
    case PhysicalEdge::Top:
        value = &style.inset_top;
        break;
    case PhysicalEdge::Right:
        value = &style.inset_right;
        break;
    case PhysicalEdge::Bottom:
        value = &style.inset_bottom;
        break;
    }
    return value->is_defined() || value->is_auto();
}
[[nodiscard]] inline bool inset_is_auto(const ResolvedStyle& style, PhysicalEdge edge) noexcept {
    const Length* value = &style.inset_left;
    switch (edge) {
    case PhysicalEdge::Left:
        value = &style.inset_left;
        break;
    case PhysicalEdge::Top:
        value = &style.inset_top;
        break;
    case PhysicalEdge::Right:
        value = &style.inset_right;
        break;
    case PhysicalEdge::Bottom:
        value = &style.inset_bottom;
        break;
    }
    return value->is_auto();
}
// the old engine's `processDimensions`: when a defined max equals min, the processed dimension is
// max.
[[nodiscard]] inline bool lengths_same(const Length& a, const Length& b) noexcept {
    if (a.kind != b.kind) {
        return false;
    }
    return inexact_equals(a.value, b.value);
}
[[nodiscard]] inline Length processed_dimension(const ResolvedStyle& style,
                                                Dimension dim) noexcept {
    const Length& max_value = dim == Dimension::Width ? style.max_width : style.max_height;
    const Length& min_value = dim == Dimension::Width ? style.min_width : style.min_height;
    const Length& value = dim == Dimension::Width ? style.width : style.height;
    if (length_is_defined_for_size(max_value) && lengths_same(max_value, min_value)) {
        return max_value;
    }
    return value;
}

[[nodiscard]] inline bool has_definite_length(const ResolvedStyle& style, Dimension dim,
                                              float owner_size) noexcept {
    const float value = resolve_length(processed_dimension(style, dim), owner_size);
    return is_defined(value) && value >= 0.0f;
}

// `getResolvedDimension`: processed dimension resolved against `reference_length`, plus
// Resolves the node's own margin/padding/border for the pass into the scratch arrays (used by
// box emission for the content insets and by the absolute dispatcher).
inline void resolve_style_edges(LayoutNode& node, float owner_width) noexcept {
    for (std::uint8_t i = 0; i < 4; ++i) {
        const auto edge = static_cast<PhysicalEdge>(i);
        node.resolved_margin[i] = margin_value(node.style, edge, owner_width);
        node.resolved_padding[i] = padding_value(node.style, edge, owner_width);
        node.resolved_border[i] = border_value(node.style, edge);
    }
    node.layout.inset_left = node.resolved_padding[0] + node.resolved_border[0];
    node.layout.inset_top = node.resolved_padding[1] + node.resolved_border[1];
    node.layout.inset_right = node.resolved_padding[2] + node.resolved_border[2];
    node.layout.inset_bottom = node.resolved_padding[3] + node.resolved_border[3];
}

// Reads one physical edge position from the scratch fields.
[[nodiscard]] inline float& edge_position(LayoutNode& node, PhysicalEdge edge) noexcept {
    switch (edge) {
    case PhysicalEdge::Left:
        return node.pos_left;
    case PhysicalEdge::Top:
        return node.pos_top;
    case PhysicalEdge::Right:
        return node.pos_right;
    case PhysicalEdge::Bottom:
        return node.pos_bottom;
    }
    return node.pos_left;
}
} // namespace tessera::ui::layout::ctx::style_math
