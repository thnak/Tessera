// SPDX-License-Identifier: MIT
//
// Flex-axis mapping and helpers for the flex context (ADR-143): direction flips, edge selection
// and the per-axis margin/padding/border sums the old engine computes. Everything here resolves
// lengths through style_math_core.hpp.

#pragma once

#include "context/style_math_core.hpp"

#include <cstdint>

namespace tessera::ui::layout::ctx::style_math {

[[nodiscard]] constexpr bool is_row(FlexDirection direction) noexcept {
    return direction == FlexDirection::Row || direction == FlexDirection::RowReverse;
}
[[nodiscard]] constexpr bool is_column(FlexDirection direction) noexcept {
    return direction == FlexDirection::Column || direction == FlexDirection::ColumnReverse;
}
[[nodiscard]] constexpr Dimension dimension_of(FlexDirection direction) noexcept {
    return is_row(direction) ? Dimension::Width : Dimension::Height;
}
[[nodiscard]] constexpr FlexDirection resolve_direction(FlexDirection direction,
                                                        Direction dir) noexcept {
    if (dir == Direction::Rtl) {
        if (direction == FlexDirection::Row) {
            return FlexDirection::RowReverse;
        }
        if (direction == FlexDirection::RowReverse) {
            return FlexDirection::Row;
        }
    }
    return direction;
}
[[nodiscard]] constexpr FlexDirection resolve_cross_direction(FlexDirection direction,
                                                              Direction dir) noexcept {
    return is_column(direction) ? resolve_direction(FlexDirection::Row, dir)
                                : FlexDirection::Column;
}
[[nodiscard]] constexpr PhysicalEdge flex_start_edge(FlexDirection direction) noexcept {
    switch (direction) {
    case FlexDirection::Column:
        return PhysicalEdge::Top;
    case FlexDirection::ColumnReverse:
        return PhysicalEdge::Bottom;
    case FlexDirection::Row:
        return PhysicalEdge::Left;
    case FlexDirection::RowReverse:
        return PhysicalEdge::Right;
    }
    return PhysicalEdge::Left;
}
[[nodiscard]] constexpr PhysicalEdge flex_end_edge(FlexDirection direction) noexcept {
    switch (direction) {
    case FlexDirection::Column:
        return PhysicalEdge::Bottom;
    case FlexDirection::ColumnReverse:
        return PhysicalEdge::Top;
    case FlexDirection::Row:
        return PhysicalEdge::Right;
    case FlexDirection::RowReverse:
        return PhysicalEdge::Left;
    }
    return PhysicalEdge::Right;
}
[[nodiscard]] constexpr bool needs_trailing_position(FlexDirection axis) noexcept {
    return axis == FlexDirection::RowReverse || axis == FlexDirection::ColumnReverse;
}
[[nodiscard]] constexpr PhysicalEdge inline_start_edge(FlexDirection axis, Direction dir) noexcept {
    if (is_row(axis)) {
        return dir == Direction::Rtl ? PhysicalEdge::Right : PhysicalEdge::Left;
    }
    return PhysicalEdge::Top;
}
[[nodiscard]] constexpr PhysicalEdge inline_end_edge(FlexDirection axis, Direction dir) noexcept {
    if (is_row(axis)) {
        return dir == Direction::Rtl ? PhysicalEdge::Left : PhysicalEdge::Right;
    }
    return PhysicalEdge::Bottom;
}
[[nodiscard]] inline float margin_for_axis(const ResolvedStyle& style, FlexDirection axis,
                                           float width_size) noexcept {
    // The old engine hardcodes LTR here: the total is the physical-left + physical-right (or
    // top+bottom) sum.
    if (is_row(axis)) {
        return margin_value(style, PhysicalEdge::Left, width_size) +
               margin_value(style, PhysicalEdge::Right, width_size);
    }
    return margin_value(style, PhysicalEdge::Top, width_size) +
           margin_value(style, PhysicalEdge::Bottom, width_size);
}

[[nodiscard]] inline float flex_start_margin(const ResolvedStyle& style, FlexDirection axis,
                                             float width_size) noexcept {
    return margin_value(style, flex_start_edge(axis), width_size);
}
[[nodiscard]] inline float flex_end_margin(const ResolvedStyle& style, FlexDirection axis,
                                           float width_size) noexcept {
    return margin_value(style, flex_end_edge(axis), width_size);
}
[[nodiscard]] inline float inline_start_margin(const ResolvedStyle& style, FlexDirection axis,
                                               Direction dir, float width_size) noexcept {
    return margin_value(style, inline_start_edge(axis, dir), width_size);
}
[[nodiscard]] inline float inline_end_margin(const ResolvedStyle& style, FlexDirection axis,
                                             Direction dir, float width_size) noexcept {
    return margin_value(style, inline_end_edge(axis, dir), width_size);
}
[[nodiscard]] inline bool flex_start_margin_auto(const ResolvedStyle& style, FlexDirection axis,
                                                 Direction dir) noexcept {
    (void)dir;
    return margin_is_auto(style, flex_start_edge(axis));
}
[[nodiscard]] inline bool flex_end_margin_auto(const ResolvedStyle& style, FlexDirection axis,
                                               Direction dir) noexcept {
    (void)dir;
    return margin_is_auto(style, flex_end_edge(axis));
}

[[nodiscard]] inline float flex_start_position(const ResolvedStyle& style, FlexDirection axis,
                                               float axis_size) noexcept {
    return edge_resolved(axis == FlexDirection::Column || axis == FlexDirection::ColumnReverse
                             ? style.inset_top
                             : style.inset_left,
                         axis_size, 0.0f);
}
[[nodiscard]] inline float inline_start_position(const ResolvedStyle& style, FlexDirection axis,
                                                 Direction dir, float axis_size) noexcept {
    if (is_column(axis)) {
        return edge_resolved(style.inset_top, axis_size, 0.0f);
    }
    return edge_resolved(dir == Direction::Rtl ? style.inset_right : style.inset_left, axis_size,
                         0.0f);
}
[[nodiscard]] inline float inline_end_position(const ResolvedStyle& style, FlexDirection axis,
                                               Direction dir, float axis_size) noexcept {
    if (is_column(axis)) {
        return edge_resolved(style.inset_bottom, axis_size, 0.0f);
    }
    return edge_resolved(dir == Direction::Rtl ? style.inset_left : style.inset_right, axis_size,
                         0.0f);
}

[[nodiscard]] inline float flex_start_border(const ResolvedStyle& style,
                                             FlexDirection axis) noexcept {
    return border_value(style, flex_start_edge(axis));
}
[[nodiscard]] inline float flex_end_border(const ResolvedStyle& style,
                                           FlexDirection axis) noexcept {
    return border_value(style, flex_end_edge(axis));
}
[[nodiscard]] inline float flex_start_padding(const ResolvedStyle& style, FlexDirection axis,
                                              float width_size) noexcept {
    return padding_value(style, flex_start_edge(axis), width_size);
}
[[nodiscard]] inline float flex_end_padding(const ResolvedStyle& style, FlexDirection axis,
                                            float width_size) noexcept {
    return padding_value(style, flex_end_edge(axis), width_size);
}
[[nodiscard]] inline float inline_start_padding(const ResolvedStyle& style, FlexDirection axis,
                                                Direction dir, float width_size) noexcept {
    return padding_value(style, inline_start_edge(axis, dir), width_size);
}
[[nodiscard]] inline float inline_end_padding(const ResolvedStyle& style, FlexDirection axis,
                                              Direction dir, float width_size) noexcept {
    return padding_value(style, inline_end_edge(axis, dir), width_size);
}
[[nodiscard]] inline float inline_start_border(const ResolvedStyle& style, FlexDirection axis,
                                               Direction dir) noexcept {
    return border_value(style, inline_start_edge(axis, dir));
}
[[nodiscard]] inline float inline_end_border(const ResolvedStyle& style, FlexDirection axis,
                                             Direction dir) noexcept {
    return border_value(style, inline_end_edge(axis, dir));
}
[[nodiscard]] inline float flex_start_padding_border(const ResolvedStyle& style, FlexDirection axis,
                                                     float width_size) noexcept {
    return flex_start_padding(style, axis, width_size) + flex_start_border(style, axis);
}
[[nodiscard]] inline float flex_end_padding_border(const ResolvedStyle& style, FlexDirection axis,
                                                   float width_size) noexcept {
    return flex_end_padding(style, axis, width_size) + flex_end_border(style, axis);
}
[[nodiscard]] inline float padding_border_for_axis(const ResolvedStyle& style, FlexDirection axis,
                                                   Direction dir, float width_size) noexcept {
    return inline_start_padding(style, axis, dir, width_size) +
           inline_end_padding(style, axis, dir, width_size) +
           inline_start_border(style, axis, dir) + inline_end_border(style, axis, dir);
}
[[nodiscard]] inline float padding_border_for_dimension(const ResolvedStyle& style, Dimension dim,
                                                        float width_size) noexcept {
    const FlexDirection axis = dim == Dimension::Width ? FlexDirection::Row : FlexDirection::Column;
    return flex_start_padding_border(style, axis, width_size) +
           flex_end_padding_border(style, axis, width_size);
}
[[nodiscard]] inline float border_for_axis(const ResolvedStyle& style,
                                           FlexDirection axis) noexcept {
    return flex_start_border(style, axis) + flex_end_border(style, axis);
}

[[nodiscard]] inline float gap_for_axis(const ResolvedStyle& style, FlexDirection axis,
                                        float owner_size) noexcept {
    const Length& gap = is_row(axis) ? style.column_gap : style.row_gap;
    return max_or_defined(resolve_length(gap, owner_size), 0.0f);
}
// padding+border when the box is content-box (so the result is a border-box size).
[[nodiscard]] inline float resolved_dimension(const ResolvedStyle& style, Dimension dim,
                                              float reference_length, float owner_width) noexcept {
    const float value = resolve_length(processed_dimension(style, dim), reference_length);
    if (style.box_sizing == BoxSizing::BorderBox) {
        return value;
    }
    return value + padding_border_for_dimension(style, dim, owner_width);
}

[[nodiscard]] inline float resolved_min_dimension(const ResolvedStyle& style, Dimension dim,
                                                  float reference_length,
                                                  float owner_width) noexcept {
    const Length& min_value = dim == Dimension::Width ? style.min_width : style.min_height;
    const float value = resolve_length(min_value, reference_length);
    if (is_undefined(value)) {
        return value;
    }
    if (style.box_sizing == BoxSizing::BorderBox) {
        return value;
    }
    return value + padding_border_for_dimension(style, dim, owner_width);
}

[[nodiscard]] inline float resolved_max_dimension(const ResolvedStyle& style, Dimension dim,
                                                  float reference_length,
                                                  float owner_width) noexcept {
    const Length& max_value = dim == Dimension::Width ? style.max_width : style.max_height;
    const float value = resolve_length(max_value, reference_length);
    if (is_undefined(value)) {
        return value;
    }
    if (style.box_sizing == BoxSizing::BorderBox) {
        return value;
    }
    return value + padding_border_for_dimension(style, dim, owner_width);
}
[[nodiscard]] inline float bound_axis_within_min_and_max(const ResolvedStyle& style, Dimension dim,
                                                         float value, float axis_size,
                                                         float width_size) noexcept {
    const float min_value = resolved_min_dimension(style, dim, axis_size, width_size);
    const float max_value = resolved_max_dimension(style, dim, axis_size, width_size);
    if (max_value >= 0.0f && value > max_value) {
        return max_value;
    }
    if (min_value >= 0.0f && value < min_value) {
        return min_value;
    }
    return value;
}

inline float bound_axis(const ResolvedStyle& style, FlexDirection axis, float value,
                        float axis_size, float width_size) noexcept {
    const float bounded =
        bound_axis_within_min_and_max(style, dimension_of(axis), value, axis_size, width_size);
    return max_or_defined(bounded,
                          padding_border_for_axis(style, axis, Direction::Ltr, width_size));
}

// `resolveFlexBasis`: flex-basis resolved against the main axis owner size, plus padding+border
// under content-box.
[[nodiscard]] inline float resolve_flex_basis(const ResolvedStyle& style, FlexDirection axis,
                                              float reference_length, float owner_width) noexcept {
    const Length& basis = style.flex_basis;
    const bool definite = basis.kind == Length::Kind::Points || basis.kind == Length::Kind::Percent;
    const float value = definite ? resolve_length(basis, reference_length) : kUndefined;
    if (style.box_sizing == BoxSizing::BorderBox) {
        return value;
    }
    const float padding_border =
        padding_border_for_dimension(style, dimension_of(axis), owner_width);
    return value + (is_defined(padding_border) ? padding_border : 0.0f);
}

// `resolveFlexGrow` / `resolveFlexShrink`: a root node (no parent) never flexes.
[[nodiscard]] inline float resolve_flex_grow(const LayoutNode& node) noexcept {
    return node.parent == nullptr ? 0.0f : node.style.flex_grow;
}
[[nodiscard]] inline float resolve_flex_shrink(const LayoutNode& node) noexcept {
    return node.parent == nullptr || node.content_floored ? 0.0f : node.style.flex_shrink;
}
[[nodiscard]] inline bool is_node_flexible(const LayoutNode& node) noexcept {
    return !node.is_out_of_flow() &&
           (resolve_flex_grow(node) != 0.0f || resolve_flex_shrink(node) != 0.0f);
}
} // namespace tessera::ui::layout::ctx::style_math
