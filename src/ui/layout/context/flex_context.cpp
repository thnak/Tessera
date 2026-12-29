// SPDX-License-Identifier: MIT
//
// The flex context entry, child dispatch, layout-item collection, flex-basis computation, baseline
// and initial-position helpers (ADR-143 slice 3; a native port of the old engine's flexbox steps).

#include "context/flex_internal.hpp"

#include <algorithm>
#include <cfloat>
#include <cmath>
#include <vector>

namespace tessera::ui::layout::ctx::flex_detail {

using namespace style_math;

namespace {

// Stable insertion sort of a node's direct children by CSS `order`, no allocation.
void sort_children_by_order(std::vector<LayoutNode*>& list) noexcept {
    for (std::size_t i = 1; i < list.size(); ++i) {
        LayoutNode* const key = list[i];
        const int key_order = key->style.order;
        std::size_t j = i;
        while (j > 0 && list[j - 1]->style.order > key_order) {
            list[j] = list[j - 1];
            --j;
        }
        list[j] = key;
    }
}

void append_contents_items(LayoutNode& contents, std::vector<LayoutNode*>& out) {
    contents.items.clear();
    contents.items.reserve(contents.children.size());
    for (LayoutNode* const child : contents.children) {
        contents.items.push_back(child);
    }
    sort_children_by_order(contents.items);
    for (LayoutNode* const child : contents.items) {
        if (child->is_out_of_flow()) {
            continue;
        }
        if (child->style.contents) {
            append_contents_items(*child, out);
        } else {
            out.push_back(child);
        }
    }
}

float relative_position(const LayoutNode& node, FlexDirection axis, Direction direction,
                        float axis_size) noexcept {
    if (node.style.position == Position::Static) {
        return 0.0f;
    }
    const PhysicalEdge start_edge = inline_start_edge(axis, direction);
    if (inset_is_defined(node.style, start_edge) && !inset_is_auto(node.style, start_edge)) {
        return inset_value(node.style, start_edge, axis_size);
    }
    return -1.0f * inset_value(node.style, inline_end_edge(axis, direction), axis_size);
}

} // namespace

ContextOutput call_child(LayoutTree& tree, LayoutNode& child, float available_width,
                         SizingMode width_mode, float available_height, SizingMode height_mode,
                         float owner_width, float owner_height, bool perform_layout) {
    ContextInput input;
    input.mode = perform_layout ? RunMode::PerformLayout : RunMode::ComputeSize;
    if (is_defined(owner_width)) {
        input.parent_size.width = owner_width;
    }
    if (is_defined(owner_height)) {
        input.parent_size.height = owner_height;
    }
    const float margin_row = margin_for_axis(child.style, FlexDirection::Row, owner_width);
    const float margin_column = margin_for_axis(child.style, FlexDirection::Column, owner_width);
    if (width_mode == SizingMode::StretchFit && is_defined(available_width)) {
        input.known.width = available_width - margin_row;
        input.avail.width = AvailableSpace::definite(std::max(0.0f, available_width));
    } else if (width_mode == SizingMode::FitContent && is_defined(available_width)) {
        input.avail.width = AvailableSpace::definite(available_width);
    } else {
        input.avail.width = AvailableSpace::max_content();
    }
    if (height_mode == SizingMode::StretchFit && is_defined(available_height)) {
        input.known.height = available_height - margin_column;
        input.avail.height = AvailableSpace::definite(std::max(0.0f, available_height));
    } else if (height_mode == SizingMode::FitContent && is_defined(available_height)) {
        input.avail.height = AvailableSpace::definite(available_height);
    } else {
        input.avail.height = AvailableSpace::max_content();
    }
    const ContextOutput out = compute_child_layout(tree, child, input);
    child.calc_width = out.size.width;
    child.calc_height = out.size.height;
    return out;
}

float calculate_available_inner_dimension(const LayoutNode& node, Dimension dimension,
                                          float available_dim, float padding_and_border,
                                          float owner_dim, float owner_width) noexcept {
    float inner = available_dim - padding_and_border;
    if (is_defined(inner)) {
        const float min_dim = resolved_min_dimension(node.style, dimension, owner_dim, owner_width);
        const float min_inner = is_undefined(min_dim) ? 0.0f : min_dim - padding_and_border;
        const float max_dim = resolved_max_dimension(node.style, dimension, owner_dim, owner_width);
        const float max_inner = is_undefined(max_dim) ? FLT_MAX : max_dim - padding_and_border;
        inner = max_or_defined(min_or_defined(inner, max_inner), min_inner);
    }
    return inner;
}

void collect_layout_items(LayoutNode& node) {
    node.line.clear();
    node.line.reserve(node.children.size());
    for (LayoutNode* const child : node.children) {
        node.line.push_back(child);
    }
    sort_children_by_order(node.line);
    node.items.clear();
    node.items.reserve(node.line.size());
    for (LayoutNode* const child : node.line) {
        if (child->is_out_of_flow()) {
            continue;
        }
        if (child->style.contents) {
            append_contents_items(*child, node.items);
        } else {
            node.items.push_back(child);
        }
    }
}

Align resolve_child_alignment(const LayoutNode& node, const LayoutNode& child) noexcept {
    const Align align =
        child.style.align_self == Align::Auto ? node.style.align_items : child.style.align_self;
    if (align == Align::Baseline && is_column(node.style.flex_direction)) {
        return Align::FlexStart;
    }
    return align;
}

Align fallback_alignment(Align align) noexcept {
    switch (align) {
    case Align::SpaceBetween:
    case Align::Stretch:
    case Align::SpaceAround:
    case Align::SpaceEvenly:
        return Align::FlexStart;
    default:
        return align;
    }
}

Justify fallback_alignment(Justify justify) noexcept {
    switch (justify) {
    case Justify::SpaceBetween:
    case Justify::SpaceAround:
    case Justify::SpaceEvenly:
        return Justify::FlexStart;
    default:
        return justify;
    }
}

float calculate_baseline(const LayoutNode& node) {
    if (node.items.empty() && node.kind != ContextKind::Leaf) {
        return node.calc_height;
    }
    LayoutNode* baseline_child = nullptr;
    for (LayoutNode* const child : node.items) {
        if (child->line_index > 0) {
            break;
        }
        if (child->is_out_of_flow()) {
            continue;
        }
        if (resolve_child_alignment(node, *child) == Align::Baseline) {
            baseline_child = child;
            break;
        }
        if (baseline_child == nullptr) {
            baseline_child = child;
        }
    }
    if (baseline_child == nullptr) {
        return node.calc_height;
    }
    return calculate_baseline(*baseline_child) + baseline_child->pos_top;
}

bool is_baseline_layout(const LayoutNode& node) {
    if (is_column(node.style.flex_direction)) {
        return false;
    }
    if (node.style.align_items == Align::Baseline) {
        return true;
    }
    for (LayoutNode* const child : node.items) {
        if (!child->is_out_of_flow() && child->style.align_self == Align::Baseline) {
            return true;
        }
    }
    return false;
}

void set_initial_position(LayoutNode& node, Direction direction, float owner_width,
                          float owner_height) noexcept {
    const Direction direction_respecting_root = node.parent != nullptr ? direction : Direction::Ltr;
    const FlexDirection main_axis =
        resolve_direction(node.style.flex_direction, direction_respecting_root);
    const FlexDirection cross_axis = resolve_cross_direction(main_axis, direction_respecting_root);
    const float relative_main = relative_position(node, main_axis, direction_respecting_root,
                                                  is_row(main_axis) ? owner_width : owner_height);
    const float relative_cross = relative_position(node, cross_axis, direction_respecting_root,
                                                   is_row(main_axis) ? owner_height : owner_width);
    edge_position(node, inline_start_edge(main_axis, direction)) =
        inline_start_margin(node.style, main_axis, direction, owner_width) + relative_main;
    edge_position(node, inline_end_edge(main_axis, direction)) =
        inline_end_margin(node.style, main_axis, direction, owner_width) + relative_main;
    edge_position(node, inline_start_edge(cross_axis, direction)) =
        inline_start_margin(node.style, cross_axis, direction, owner_width) + relative_cross;
    edge_position(node, inline_end_edge(cross_axis, direction)) =
        inline_end_margin(node.style, cross_axis, direction, owner_width) + relative_cross;
}

namespace {

// `min-height: 0`, or any overflow but `visible`, opts a column item out.
[[nodiscard]] bool has_automatic_minimum(const LayoutNode& child) noexcept {
    return child.style.overflow == Overflow::Visible && !child.style.min_height.is_defined();
}

} // namespace

float compute_flex_basis_for_child(LayoutTree& tree, LayoutNode& node, LayoutNode& child,
                                   const LayoutArgs& args, float width, SizingMode width_mode,
                                   float height, SizingMode height_mode, float owner_width,
                                   float owner_height) {
    const Direction direction = node.style.direction;
    const FlexDirection main_axis = resolve_direction(node.style.flex_direction, direction);
    const bool is_main_row = is_row(main_axis);
    const float main_axis_size = is_main_row ? width : height;
    const float main_axis_owner_size = is_main_row ? owner_width : owner_height;

    float child_width = kUndefined;
    float child_height = kUndefined;
    SizingMode child_width_mode = SizingMode::MaxContent;
    SizingMode child_height_mode = SizingMode::MaxContent;

    const float resolved_basis =
        resolve_flex_basis(child.style, main_axis, main_axis_owner_size, owner_width);
    const bool row_dim_defined = item_length_is_definite(child, Dimension::Width, owner_width);
    const bool column_dim_defined = item_length_is_definite(child, Dimension::Height, owner_height);
    child.content_floored = false;

    if (is_defined(resolved_basis) && is_defined(main_axis_size)) {
        const float padding_border =
            padding_border_for_axis(child.style, main_axis, direction, owner_width);
        child.computed_flex_basis = max_or_defined(resolved_basis, padding_border);
    } else if (is_main_row && row_dim_defined) {
        const float padding_border =
            padding_border_for_axis(child.style, FlexDirection::Row, direction, owner_width);
        child.computed_flex_basis = max_or_defined(
            resolved_dimension(child.style, Dimension::Width, owner_width, owner_width),
            padding_border);
    } else if (!is_main_row && column_dim_defined) {
        const float padding_border =
            padding_border_for_axis(child.style, FlexDirection::Column, direction, owner_width);
        child.computed_flex_basis = max_or_defined(
            resolved_dimension(child.style, Dimension::Height, owner_height, owner_width),
            padding_border);
    } else {
        const float margin_row = margin_for_axis(child.style, FlexDirection::Row, owner_width);
        const float margin_column =
            margin_for_axis(child.style, FlexDirection::Column, owner_width);
        if (row_dim_defined) {
            child_width =
                resolved_dimension(child.style, Dimension::Width, owner_width, owner_width) +
                margin_row;
            child_width_mode = SizingMode::StretchFit;
        }
        if (column_dim_defined) {
            child_height =
                resolved_dimension(child.style, Dimension::Height, owner_height, owner_width) +
                margin_column;
            child_height_mode = SizingMode::StretchFit;
        }
        if ((!is_main_row && node.style.overflow == Overflow::Scroll) ||
            node.style.overflow != Overflow::Scroll) {
            if (is_undefined(child_width) && is_defined(width)) {
                child_width = width;
                child_width_mode = SizingMode::FitContent;
            }
        }
        if ((is_main_row && node.style.overflow == Overflow::Scroll) ||
            node.style.overflow != Overflow::Scroll) {
            if (is_undefined(child_height) && is_defined(height)) {
                child_height = height;
                child_height_mode = SizingMode::FitContent;
            }
        }
        const float ratio = child.style.aspect_ratio;
        if (ratio > 0.0f) {
            if (!is_main_row && child_width_mode == SizingMode::StretchFit) {
                child_height = margin_column + (child_width - margin_row) / ratio;
                child_height_mode = SizingMode::StretchFit;
            } else if (is_main_row && child_height_mode == SizingMode::StretchFit) {
                child_width = margin_row + (child_height - margin_column) * ratio;
                child_width_mode = SizingMode::StretchFit;
            }
        }
        const bool has_exact_width = is_defined(width) && width_mode == SizingMode::StretchFit;
        const bool child_width_stretch = resolve_child_alignment(node, child) == Align::Stretch &&
                                         child_width_mode != SizingMode::StretchFit;
        if (!is_main_row && !row_dim_defined && has_exact_width && child_width_stretch) {
            child_width = width;
            child_width_mode = SizingMode::StretchFit;
            if (ratio > 0.0f) {
                child_height = (child_width - margin_row) / ratio;
                child_height_mode = SizingMode::StretchFit;
            }
        }
        const bool has_exact_height = is_defined(height) && height_mode == SizingMode::StretchFit;
        const bool child_height_stretch = resolve_child_alignment(node, child) == Align::Stretch &&
                                          child_height_mode != SizingMode::StretchFit;
        if (is_main_row && !column_dim_defined && has_exact_height && child_height_stretch) {
            child_height = height;
            child_height_mode = SizingMode::StretchFit;
            if (ratio > 0.0f) {
                child_width = (child_height - margin_column) * ratio;
                child_width_mode = SizingMode::StretchFit;
            }
        }
        constrain_max_size_for_mode(child, FlexDirection::Row, owner_width, owner_width,
                                    child_width_mode, child_width);
        constrain_max_size_for_mode(child, FlexDirection::Column, owner_height, owner_width,
                                    child_height_mode, child_height);
        const ContextOutput measured =
            call_child(tree, child, child_width, child_width_mode, child_height, child_height_mode,
                       owner_width, owner_height, /*perform_layout=*/false);
        (void)args;
        const float measured_main = is_main_row ? measured.size.width : measured.size.height;
        const float padding_border =
            padding_border_for_axis(child.style, main_axis, direction, owner_width);
        child.computed_flex_basis = max_or_defined(measured_main, padding_border);
        // Only the content-sized case: `min-height: 0`, or any overflow but `visible`, opts out.
        child.content_floored = !is_main_row && has_automatic_minimum(child);
    }
    return child.computed_flex_basis;
}

float compute_flex_basis_for_children(LayoutTree& tree, LayoutNode& node, const LayoutArgs& args,
                                      float inner_width, float inner_height,
                                      FlexDirection main_axis) {
    float total_outer_flex_basis = 0.0f;
    LayoutNode* single_flex_child = nullptr;
    const SizingMode sizing_mode_main = is_row(main_axis) ? args.width_mode : args.height_mode;
    if (sizing_mode_main == SizingMode::StretchFit) {
        for (LayoutNode* const child : node.items) {
            if (!is_node_flexible(*child)) {
                continue;
            }
            if (single_flex_child != nullptr || inexact_equals(resolve_flex_grow(*child), 0.0f) ||
                inexact_equals(child->style.flex_shrink, 0.0f)) {
                single_flex_child = nullptr;
                break;
            }
            single_flex_child = child;
        }
        // An item with an automatic minimum must be measured: its content is that minimum.
        if (single_flex_child != nullptr && !is_row(main_axis) &&
            has_automatic_minimum(*single_flex_child) &&
            !single_flex_child->style.flex_basis.is_defined()) {
            single_flex_child = nullptr;
        }
    }
    for (LayoutNode* const child : node.items) {
        if (child->kind == ContextKind::Hidden) {
            ContextInput hidden_input;
            hidden_input.mode = RunMode::PerformLayout;
            (void)compute_child_layout(tree, *child, hidden_input);
            child->calc_width = 0.0f;
            child->calc_height = 0.0f;
            continue;
        }
        if (args.perform_layout) {
            set_initial_position(*child, child->style.direction, inner_width, inner_height);
        }
        if (child == single_flex_child) {
            child->computed_flex_basis = 0.0f;
            child->content_floored = false;
        } else {
            child->computed_flex_basis = compute_flex_basis_for_child(
                tree, node, *child, args, inner_width, args.width_mode, inner_height,
                args.height_mode, inner_width, inner_height);
        }
        total_outer_flex_basis +=
            child->computed_flex_basis + margin_for_axis(child->style, main_axis, inner_width);
    }
    return total_outer_flex_basis;
}

namespace {

[[nodiscard]] bool uses_percentages(const ResolvedStyle& style) noexcept {
    if (style.row_gap.is_percent() || style.column_gap.is_percent()) {
        return true;
    }
    for (const Length* edge :
         {&style.margin.left, &style.margin.top, &style.margin.right, &style.margin.bottom,
          &style.padding.left, &style.padding.top, &style.padding.right, &style.padding.bottom}) {
        if (edge->is_percent()) {
            return true;
        }
    }
    return style.min_width.is_percent() || style.min_height.is_percent() ||
           style.max_width.is_percent() || style.max_height.is_percent();
}

bool has_baseline_child(const LayoutNode& node) {
    for (const LayoutNode* const child : node.children) {
        if (child->is_out_of_flow()) {
            continue;
        }
        if (child->style.contents) {
            if (has_baseline_child(*child)) {
                return true;
            }
            continue;
        }
        if (child->style.align_self == Align::Baseline) {
            return true;
        }
    }
    return false;
}

} // namespace

bool can_keep_clean_children(const LayoutNode& node) noexcept {
    const ResolvedStyle& style = node.style;
    if (style.contents || style.flex_wrap != FlexWrap::NoWrap || uses_percentages(style)) {
        return false;
    }
    if (style.flex_direction == FlexDirection::Row ||
        style.flex_direction == FlexDirection::RowReverse) {
        if (style.justify_content == Justify::SpaceBetween ||
            style.justify_content == Justify::SpaceAround ||
            style.justify_content == Justify::SpaceEvenly) {
            return false;
        }
        if (style.align_items == Align::Baseline || has_baseline_child(node)) {
            return false;
        }
    }
    return true;
}

ContextOutput compute_flex(LayoutTree& tree, LayoutNode& node, const ContextInput& input) {
    const float owner_width = input.parent_size.width.value_or(kUndefined);
    const float owner_height = input.parent_size.height.value_or(kUndefined);
    const float margin_row = margin_for_axis(node.style, FlexDirection::Row, owner_width);
    const float margin_column = margin_for_axis(node.style, FlexDirection::Column, owner_width);

    float available_width = kUndefined;
    SizingMode width_mode = SizingMode::MaxContent;
    if (input.known.width.has_value()) {
        available_width = *input.known.width + margin_row;
        width_mode = SizingMode::StretchFit;
    } else if (input.avail.width.kind == AvailableSpace::Kind::Definite) {
        available_width = input.avail.width.value;
        width_mode = SizingMode::FitContent;
    }
    float available_height = kUndefined;
    SizingMode height_mode = SizingMode::MaxContent;
    if (input.known.height.has_value()) {
        available_height = *input.known.height + margin_column;
        height_mode = SizingMode::StretchFit;
    } else if (input.avail.height.kind == AvailableSpace::Kind::Definite) {
        available_height = input.avail.height.value;
        height_mode = SizingMode::FitContent;
    }

    calculate_layout(tree, node, available_width, available_height, node.style.direction,
                     width_mode, height_mode, owner_width, owner_height,
                     input.mode == RunMode::PerformLayout);

    ContextOutput out;
    out.size = Size{node.calc_width, node.calc_height};
    out.content_size = out.size;
    out.first_baseline = calculate_baseline(node);
    return out;
}

} // namespace tessera::ui::layout::ctx::flex_detail
