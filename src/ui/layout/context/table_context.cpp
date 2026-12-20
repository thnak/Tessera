// SPDX-License-Identifier: MIT
//
// The table context's entry (ADR-143 slice 6): the container's content box from the dispatcher's
// input, the run, and the border-box size it reports. The measure rules are `measure_grid_box`'s
// for a table (a definite width is used as given, a shrink-to-fit width clamps the content, an
// authored height is the table box's and the captions come on top of it).

#include "context/flex_internal.hpp"
#include "context/style_math.hpp"
#include "context/table_context.hpp"
#include "context/table_internal.hpp"

#include <algorithm>

namespace tessera::ui::layout::ctx::table_detail {

namespace {

using style_math::border_value;
using style_math::is_defined;
using style_math::kUndefined;
using style_math::padding_value;
using style_math::PhysicalEdge;

// `layout_style.cpp`'s `table_declared_content_height`: the content-box height of a table with an
// authored point `height` (the table box's, which excludes its captions), after `box-sizing`,
// padding and border; negative when there is no such height.
float declared_content_height(const ResolvedStyle& style, float containing_width) {
    if (!style.height.is_points()) {
        return -1.0f;
    }
    float height = std::max(0.0f, style.height.value);
    if (style.box_sizing == BoxSizing::BorderBox) {
        height -= padding_value(style, PhysicalEdge::Top, containing_width) +
                  padding_value(style, PhysicalEdge::Bottom, containing_width) +
                  border_value(style, PhysicalEdge::Top) +
                  border_value(style, PhysicalEdge::Bottom);
    }
    return std::max(0.0f, height);
}

} // namespace

ContextOutput compute_table(LayoutTree& tree, LayoutNode& node, const ContextInput& input) {
    const float owner_width = input.parent_size.width.value_or(kUndefined);
    const float owner_height = input.parent_size.height.value_or(kUndefined);
    style_math::resolve_style_edges(node, owner_width);
    const float margin_row =
        style_math::margin_for_axis(node.style, FlexDirection::Row, owner_width);
    const float margin_column =
        style_math::margin_for_axis(node.style, FlexDirection::Column, owner_width);

    float available_width = kUndefined;
    flex_detail::SizingMode width_mode = flex_detail::SizingMode::MaxContent;
    if (input.known.width.has_value()) {
        available_width = *input.known.width + margin_row;
        width_mode = flex_detail::SizingMode::StretchFit;
    } else if (input.avail.width.kind == AvailableSpace::Kind::Definite) {
        available_width = input.avail.width.value;
        width_mode = flex_detail::SizingMode::FitContent;
    }
    float available_height = kUndefined;
    flex_detail::SizingMode height_mode = flex_detail::SizingMode::MaxContent;
    if (input.known.height.has_value()) {
        available_height = *input.known.height + margin_column;
        height_mode = flex_detail::SizingMode::StretchFit;
    } else if (input.avail.height.kind == AvailableSpace::Kind::Definite) {
        available_height = input.avail.height.value;
        height_mode = flex_detail::SizingMode::FitContent;
    }

    const float padding_border_row = style_math::padding_border_for_dimension(
        node.style, style_math::Dimension::Width, owner_width);
    const float padding_border_column = style_math::padding_border_for_dimension(
        node.style, style_math::Dimension::Height, owner_width);
    const float inner_width =
        is_defined(available_width)
            ? std::max(0.0f, available_width - margin_row - padding_border_row)
            : kUndefined;
    const float inner_height =
        is_defined(available_height)
            ? std::max(0.0f, available_height - margin_column - padding_border_column)
            : kUndefined;

    ContentBox content;
    content.containing_width = input.parent_size.width.value_or(-1.0f);
    content.width_definite = width_mode == flex_detail::SizingMode::StretchFit;
    content.width = content.width_definite ? inner_width : 0.0f;
    if (width_mode == flex_detail::SizingMode::FitContent) {
        content.max_width = std::max(0.0f, inner_width);
    }
    if (height_mode == flex_detail::SizingMode::StretchFit) {
        // The parent hands over the size it measured. For an authored percentage height that is
        // the wrapper (the table box plus captions), so the table box is the percentage of the
        // containing block, resolved here, and the captions come on top of it. Any other exact
        // size is the wrapper's content.
        content.height_definite = true;
        if (node.style.height.is_percent() && is_defined(owner_height)) {
            const float border_box = style_math::resolved_dimension(
                node.style, style_math::Dimension::Height, owner_height, owner_width);
            content.height = std::max(0.0f, border_box - padding_border_column);
            content.height_excludes_captions = true;
        } else {
            content.height = inner_height;
            content.height_excludes_captions = false;
        }
    } else {
        float declared = declared_content_height(node.style, content.containing_width);
        if (declared < 0.0f && node.style.height.is_percent() && is_defined(owner_height)) {
            // A percentage height is the table box's (content box), resolved against the
            // containing block; the captions come on top of it.
            const float border_box = style_math::resolved_dimension(
                node.style, style_math::Dimension::Height, owner_height, owner_width);
            declared = std::max(0.0f, border_box - padding_border_column);
        }
        if (declared >= 0.0f) {
            content.height_definite = true;
            content.height = declared;
            content.height_excludes_captions = true;
        }
    }

    TableLayout layout(tree, node, input.mode, content.containing_width);
    layout.run(content);

    // The container's border-box size follows `measure_grid_box`: an exact axis keeps the available
    // size, a fit-content or max-content axis takes the measured content plus padding and border,
    // then the style's min/max bounds apply.
    float width = kUndefined;
    if (width_mode == flex_detail::SizingMode::StretchFit) {
        width = style_math::bound_axis(node.style, FlexDirection::Row, available_width - margin_row,
                                       owner_width, owner_width);
    } else {
        float measured = layout.content_width();
        if (width_mode == flex_detail::SizingMode::FitContent) {
            measured = std::min(measured, content.max_width);
        }
        width = style_math::bound_axis(node.style, FlexDirection::Row,
                                       measured + padding_border_row, owner_width, owner_width);
    }
    float height = kUndefined;
    if (height_mode == flex_detail::SizingMode::StretchFit) {
        height =
            style_math::bound_axis(node.style, FlexDirection::Column,
                                   available_height - margin_column, owner_height, owner_width);
    } else {
        float measured = layout.content_height();
        if (height_mode == flex_detail::SizingMode::FitContent) {
            measured = std::min(measured, std::max(0.0f, inner_height));
        }
        height =
            style_math::bound_axis(node.style, FlexDirection::Column,
                                   measured + padding_border_column, owner_height, owner_width);
    }

    // A `min-height` (the page rule's, or an authored one) bounds the wrapper after the
    // content-sized run; the rows then absorb the extra block size, as the second old engine layout
    // pass did when a measure returned less than the bounded height.
    if (input.mode == RunMode::PerformLayout &&
        height_mode != flex_detail::SizingMode::StretchFit) {
        const float inner = std::max(0.0f, height - padding_border_column);
        if (inner > layout.content_height() + 0.001f) {
            content.height_definite = true;
            content.height = inner;
            content.height_excludes_captions = false;
            layout.run(content);
        }
    }

    ContextOutput out;
    out.size = Size{width, height};
    out.content_size = Size{layout.content_width(), layout.content_height()};
    return out;
}

} // namespace tessera::ui::layout::ctx::table_detail

namespace tessera::ui::layout::ctx {

ContextOutput compute_table(LayoutTree& tree, LayoutNode& node, const ContextInput& input) {
    return table_detail::compute_table(tree, node, input);
}

} // namespace tessera::ui::layout::ctx
