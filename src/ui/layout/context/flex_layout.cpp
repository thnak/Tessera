// SPDX-License-Identifier: MIT
//
// The flex layout pass: the old engine's `calculateLayoutImpl` steps 1 to 10 over a `LayoutNode`
// (ADR-143 slice 3). Absolute descendants are placed by the dispatcher after this returns, so step
// 11 lives in dispatcher_absolute.cpp.

#include "context/flex_internal.hpp"

#include <algorithm>
#include <cfloat>

namespace tessera::ui::layout::ctx::flex_detail {

using namespace style_math;

namespace {

void measure_without_children(LayoutNode& node, const LayoutArgs& args, float available_width,
                              float available_height, float margin_row, float margin_column) {
    const float inner_w = available_width - margin_row;
    float width = inner_w;
    if (args.width_mode == SizingMode::MaxContent || args.width_mode == SizingMode::FitContent) {
        width = padding_border_for_dimension(node.style, Dimension::Width, args.owner_width);
    }
    node.calc_width =
        bound_axis(node.style, FlexDirection::Row, width, args.owner_width, args.owner_width);
    const float inner_h = available_height - margin_column;
    float height = inner_h;
    if (args.height_mode == SizingMode::MaxContent || args.height_mode == SizingMode::FitContent) {
        height = padding_border_for_dimension(node.style, Dimension::Height, args.owner_width);
    }
    node.calc_height =
        bound_axis(node.style, FlexDirection::Column, height, args.owner_height, args.owner_width);
}

bool measure_with_fixed_size(LayoutNode& node, const LayoutArgs& args, float available_width,
                             float available_height, float margin_row, float margin_column) {
    const float inner_w = available_width - margin_row;
    const float inner_h = available_height - margin_column;
    if (!((is_defined(inner_w) && args.width_mode == SizingMode::FitContent && inner_w <= 0.0f) ||
          (is_defined(inner_h) && args.height_mode == SizingMode::FitContent && inner_h <= 0.0f) ||
          (args.width_mode == SizingMode::StretchFit &&
           args.height_mode == SizingMode::StretchFit))) {
        return false;
    }
    const float width =
        is_undefined(inner_w) || (args.width_mode == SizingMode::FitContent && inner_w < 0.0f)
            ? 0.0f
            : inner_w;
    const float height =
        is_undefined(inner_h) || (args.height_mode == SizingMode::FitContent && inner_h < 0.0f)
            ? 0.0f
            : inner_h;
    node.calc_width =
        bound_axis(node.style, FlexDirection::Row, width, args.owner_width, args.owner_width);
    node.calc_height =
        bound_axis(node.style, FlexDirection::Column, height, args.owner_height, args.owner_width);
    return true;
}

void set_dim(LayoutNode& node, Dimension dim, float value) noexcept {
    if (dim == Dimension::Width) {
        node.calc_width = value;
    } else {
        node.calc_height = value;
    }
}

} // namespace

void calculate_layout_impl(LayoutTree& tree, LayoutNode& node, const LayoutArgs& args) {
    resolve_style_edges(node, args.owner_width);
    collect_layout_items(node);
    const float margin_row = margin_for_axis(node.style, FlexDirection::Row, args.owner_width);
    const float margin_column =
        margin_for_axis(node.style, FlexDirection::Column, args.owner_width);

    if (node.items.empty()) {
        measure_without_children(node, args, args.available_width, args.available_height,
                                 margin_row, margin_column);
        return;
    }
    if (!args.perform_layout &&
        measure_with_fixed_size(node, args, args.available_width, args.available_height, margin_row,
                                margin_column)) {
        return;
    }

    const Direction direction = node.style.direction;
    const FlexDirection main_axis = resolve_direction(node.style.flex_direction, direction);
    const FlexDirection cross_axis = resolve_cross_direction(main_axis, direction);
    const bool is_main_row = is_row(main_axis);
    const bool is_node_flex_wrap = node.style.flex_wrap != FlexWrap::NoWrap;
    const float main_axis_owner_size = is_main_row ? args.owner_width : args.owner_height;
    const float cross_axis_owner_size = is_main_row ? args.owner_height : args.owner_width;
    const float padding_border_main =
        padding_border_for_axis(node.style, main_axis, direction, args.owner_width);
    const float padding_border_cross =
        padding_border_for_axis(node.style, cross_axis, direction, args.owner_width);
    const float leading_padding_border_cross =
        flex_start_padding_border(node.style, cross_axis, args.owner_width);
    SizingMode sizing_mode_main = is_main_row ? args.width_mode : args.height_mode;
    SizingMode sizing_mode_cross = is_main_row ? args.height_mode : args.width_mode;
    const float padding_border_row = is_main_row ? padding_border_main : padding_border_cross;
    const float padding_border_column = is_main_row ? padding_border_cross : padding_border_main;

    float available_inner_width = calculate_available_inner_dimension(
        node, Dimension::Width, args.available_width - margin_row, padding_border_row,
        args.owner_width, args.owner_width);
    float available_inner_height = calculate_available_inner_dimension(
        node, Dimension::Height, args.available_height - margin_column, padding_border_column,
        args.owner_height, args.owner_width);
    float available_inner_main = is_main_row ? available_inner_width : available_inner_height;
    const float available_inner_cross =
        is_main_row ? available_inner_height : available_inner_width;

    float total_main_dim = compute_flex_basis_for_children(tree, node, args, available_inner_width,
                                                           available_inner_height, main_axis);
    if (node.items.size() > 1) {
        total_main_dim += gap_for_axis(node.style, main_axis, available_inner_main) *
                          static_cast<float>(node.items.size() - 1);
    }
    const bool main_axis_overflows =
        sizing_mode_main != SizingMode::MaxContent && total_main_dim > available_inner_main;
    if (is_node_flex_wrap && main_axis_overflows && sizing_mode_main == SizingMode::FitContent) {
        sizing_mode_main = SizingMode::StretchFit;
    }

    std::size_t cursor = 0;
    std::size_t line_count = 0;
    float total_line_cross_dim = 0.0f;
    const float cross_axis_gap = gap_for_axis(node.style, cross_axis, available_inner_cross);
    float max_line_main_dim = 0.0f;

    while (cursor < node.items.size()) {
        FlexLine line;
        calculate_flex_line(tree, node, args, main_axis_owner_size, available_inner_width,
                            available_inner_main, cursor, line_count, line);

        const bool can_skip_flex =
            !args.perform_layout && sizing_mode_cross == SizingMode::StretchFit;
        bool size_based_on_content = false;
        if (sizing_mode_main != SizingMode::StretchFit) {
            const float min_inner_width =
                resolved_min_dimension(node.style, Dimension::Width, args.owner_width,
                                       args.owner_width) -
                padding_border_row;
            const float max_inner_width =
                resolved_max_dimension(node.style, Dimension::Width, args.owner_width,
                                       args.owner_width) -
                padding_border_row;
            const float min_inner_height =
                resolved_min_dimension(node.style, Dimension::Height, args.owner_height,
                                       args.owner_width) -
                padding_border_column;
            const float max_inner_height =
                resolved_max_dimension(node.style, Dimension::Height, args.owner_height,
                                       args.owner_width) -
                padding_border_column;
            const float min_inner_main = is_main_row ? min_inner_width : min_inner_height;
            const float max_inner_main = is_main_row ? max_inner_width : max_inner_height;
            if (is_defined(min_inner_main) && line.size_consumed < min_inner_main) {
                available_inner_main = min_inner_main;
            } else if (is_defined(max_inner_main) && line.size_consumed > max_inner_main) {
                available_inner_main = max_inner_main;
            } else {
                if ((is_defined(line.layout.total_flex_grow_factors) &&
                     line.layout.total_flex_grow_factors == 0.0f) ||
                    (is_defined(resolve_flex_grow(node)) && resolve_flex_grow(node) == 0.0f)) {
                    available_inner_main = line.size_consumed;
                }
                size_based_on_content = true;
            }
        }
        if (!size_based_on_content && is_defined(available_inner_main)) {
            line.layout.remaining_free_space = available_inner_main - line.size_consumed;
        } else if (line.size_consumed < 0.0f) {
            line.layout.remaining_free_space = -line.size_consumed;
        }
        if (!can_skip_flex) {
            const bool definite_main = !size_based_on_content && is_defined(available_inner_main);
            // A block's child of automatic height is as tall as its content, however definite the
            // block is; a flex column's items take a definite height from a definite column.
            const bool indefinite_column = !is_main_row && (!definite_main || node.content_height ||
                                                            node.kind == ContextKind::Block);
            for (LayoutNode* const child : node.line) {
                // A childless box has no basis to resolve, and the flag would only split its cache.
                child->content_height =
                    indefinite_column && !child->children.empty() &&
                    !item_length_is_definite(*child, Dimension::Height, available_inner_height);
            }
            resolve_flexible_length(tree, node, args, line, main_axis, cross_axis, args.owner_width,
                                    main_axis_owner_size, available_inner_main,
                                    available_inner_cross, available_inner_width,
                                    available_inner_height, main_axis_overflows, sizing_mode_cross,
                                    definite_main);
        }
        justify_main_axis(tree, node, args, line, main_axis, cross_axis, sizing_mode_main,
                          sizing_mode_cross, main_axis_owner_size, args.owner_width,
                          available_inner_main, available_inner_cross, available_inner_width);

        float container_cross_axis = available_inner_cross;
        if (sizing_mode_cross == SizingMode::MaxContent ||
            sizing_mode_cross == SizingMode::FitContent) {
            container_cross_axis =
                bound_axis(node.style, cross_axis, line.layout.cross_dim + padding_border_cross,
                           cross_axis_owner_size, args.owner_width) -
                padding_border_cross;
        }
        if (!is_node_flex_wrap && sizing_mode_cross == SizingMode::StretchFit) {
            line.layout.cross_dim = available_inner_cross;
        }
        if (!is_node_flex_wrap) {
            line.layout.cross_dim =
                bound_axis(node.style, cross_axis, line.layout.cross_dim + padding_border_cross,
                           cross_axis_owner_size, args.owner_width) -
                padding_border_cross;
        }
        align_cross_axis(tree, node, args, line, main_axis, cross_axis, args.owner_width,
                         available_inner_main, available_inner_cross, available_inner_width,
                         available_inner_height, container_cross_axis, leading_padding_border_cross,
                         is_node_flex_wrap, main_axis_overflows, sizing_mode_cross, line_count,
                         total_line_cross_dim, max_line_main_dim, cross_axis_gap);
        ++line_count;
    }

    if (args.perform_layout && (is_node_flex_wrap || is_baseline_layout(node))) {
        align_multiline_content(
            tree, node, args, main_axis, cross_axis, direction, sizing_mode_cross,
            padding_border_cross, leading_padding_border_cross, args.owner_width, args.owner_height,
            cross_axis_owner_size, available_inner_cross, available_inner_width,
            available_inner_height, cross_axis_gap, total_line_cross_dim, line_count);
    }

    node.calc_width = bound_axis(node.style, FlexDirection::Row, args.available_width - margin_row,
                                 args.owner_width, args.owner_width);
    node.calc_height =
        bound_axis(node.style, FlexDirection::Column, args.available_height - margin_column,
                   args.owner_height, args.owner_width);
    const Dimension main_dim = dimension_of(main_axis);
    const Dimension cross_dim = dimension_of(cross_axis);
    if (sizing_mode_main == SizingMode::MaxContent ||
        (node.style.overflow != Overflow::Scroll && sizing_mode_main == SizingMode::FitContent)) {
        set_dim(node, main_dim,
                bound_axis(node.style, main_axis, max_line_main_dim, main_axis_owner_size,
                           args.owner_width));
    } else if (sizing_mode_main == SizingMode::FitContent &&
               node.style.overflow == Overflow::Scroll) {
        const float allowed = available_inner_main + padding_border_main;
        const float bounded = bound_axis_within_min_and_max(node.style, main_dim, max_line_main_dim,
                                                            main_axis_owner_size, args.owner_width);
        set_dim(node, main_dim,
                max_or_defined(min_or_defined(allowed, bounded), padding_border_main));
    }
    if (sizing_mode_cross == SizingMode::MaxContent ||
        (node.style.overflow != Overflow::Scroll && sizing_mode_cross == SizingMode::FitContent)) {
        set_dim(node, cross_dim,
                bound_axis(node.style, cross_axis, total_line_cross_dim + padding_border_cross,
                           cross_axis_owner_size, args.owner_width));
    } else if (sizing_mode_cross == SizingMode::FitContent &&
               node.style.overflow == Overflow::Scroll) {
        const float allowed = available_inner_cross + padding_border_cross;
        const float bounded = bound_axis_within_min_and_max(
            node.style, cross_dim, total_line_cross_dim + padding_border_cross,
            cross_axis_owner_size, args.owner_width);
        set_dim(node, cross_dim,
                max_or_defined(min_or_defined(allowed, bounded), padding_border_cross));
    }

    if (args.perform_layout) {
        apply_wrap_reverse_and_trailing(node, main_axis, cross_axis);
        for (LayoutNode* const child : node.items) {
            if (child->kind == ContextKind::Hidden) {
                continue;
            }
            child->layout.position = Point{child->pos_left, child->pos_top};
        }
    }
}

void calculate_layout(LayoutTree& tree, LayoutNode& node, float available_width,
                      float available_height, Direction owner_direction, SizingMode width_mode,
                      SizingMode height_mode, float owner_width, float owner_height,
                      bool perform_layout) {
    LayoutArgs args;
    args.tree = &tree;
    args.node = &node;
    args.available_width = available_width;
    args.available_height = available_height;
    args.owner_direction = owner_direction;
    args.width_mode = width_mode;
    args.height_mode = height_mode;
    args.owner_width = owner_width;
    args.owner_height = owner_height;
    args.perform_layout = perform_layout;
    calculate_layout_impl(tree, node, args);
}

} // namespace tessera::ui::layout::ctx::flex_detail
