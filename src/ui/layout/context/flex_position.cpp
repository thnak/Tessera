// SPDX-License-Identifier: MIT
//
// Main-axis justification, cross-axis alignment, multiline `align-content` and wrap/trailing
// position finalisation (ADR-143 slice 3). A native port of the old engine's steps 6 to 10.

#include "context/flex_internal.hpp"

#include <algorithm>
#include <cmath>

namespace tessera::ui::layout::ctx::flex_detail {

using namespace style_math;

namespace {

float calc_dim(const LayoutNode& node, Dimension dim) noexcept {
    return dim == Dimension::Width ? node.calc_width : node.calc_height;
}
float calc_dim(const LayoutNode& node, FlexDirection axis) noexcept {
    return calc_dim(node, dimension_of(axis));
}

} // namespace

void justify_main_axis(LayoutTree& tree, LayoutNode& node, const LayoutArgs& args, FlexLine& line,
                       FlexDirection main_axis, FlexDirection cross_axis,
                       SizingMode sizing_mode_main_dim, SizingMode sizing_mode_cross_dim,
                       float main_axis_owner_size, float owner_width,
                       float available_inner_main_dim, float available_inner_cross_dim,
                       float available_inner_width) {
    (void)tree;
    (void)cross_axis;
    const Direction direction = node.style.direction;
    const float leading_pb = flex_start_padding_border(node.style, main_axis, owner_width);
    const float trailing_pb = flex_end_padding_border(node.style, main_axis, owner_width);
    const float gap = gap_for_axis(node.style, main_axis, available_inner_main_dim);

    if (sizing_mode_main_dim == SizingMode::FitContent && line.layout.remaining_free_space > 0.0f) {
        const Dimension dim = dimension_of(main_axis);
        const Length& min_raw =
            dim == Dimension::Width ? node.style.min_width : node.style.min_height;
        const float min_resolved =
            resolved_min_dimension(node.style, dim, main_axis_owner_size, owner_width);
        if (length_is_defined_for_size(min_raw) && is_defined(min_resolved)) {
            const float min_available_main = min_resolved - leading_pb - trailing_pb;
            const float occupied = available_inner_main_dim - line.layout.remaining_free_space;
            line.layout.remaining_free_space = max_or_defined(0.0f, min_available_main - occupied);
        } else {
            line.layout.remaining_free_space = 0.0f;
        }
    }

    float leading_main_dim = 0.0f;
    float between_main_dim = gap;
    const Justify justify = line.layout.remaining_free_space >= 0.0f
                                ? node.style.justify_content
                                : fallback_alignment(node.style.justify_content);
    if (line.number_of_auto_margins == 0) {
        switch (justify) {
        case Justify::Center:
            leading_main_dim = line.layout.remaining_free_space / 2.0f;
            break;
        case Justify::FlexEnd:
            leading_main_dim = line.layout.remaining_free_space;
            break;
        case Justify::SpaceBetween:
            if (node.line.size() > 1) {
                between_main_dim +=
                    line.layout.remaining_free_space / static_cast<float>(node.line.size() - 1);
            }
            break;
        case Justify::SpaceEvenly:
            leading_main_dim =
                line.layout.remaining_free_space / static_cast<float>(node.line.size() + 1);
            between_main_dim += leading_main_dim;
            break;
        case Justify::SpaceAround:
            leading_main_dim =
                0.5f * line.layout.remaining_free_space / static_cast<float>(node.line.size());
            between_main_dim += leading_main_dim * 2.0f;
            break;
        case Justify::FlexStart:
            break;
        }
    }

    line.layout.main_dim = leading_pb + leading_main_dim;
    line.layout.cross_dim = 0.0f;
    float max_ascent = 0.0f;
    float max_descent = 0.0f;
    const bool baseline_layout = is_baseline_layout(node);
    for (std::size_t index = 0; index < node.line.size(); ++index) {
        LayoutNode& child = *node.line[index];
        if (flex_start_margin_auto(child.style, main_axis, direction) &&
            line.layout.remaining_free_space > 0.0f) {
            line.layout.main_dim +=
                line.layout.remaining_free_space / static_cast<float>(line.number_of_auto_margins);
        }
        if (args.perform_layout) {
            float& position = edge_position(child, flex_start_edge(main_axis));
            position = position + line.layout.main_dim;
        }
        if (index + 1 < node.line.size()) {
            line.layout.main_dim += between_main_dim;
        }
        if (flex_end_margin_auto(child.style, main_axis, direction) &&
            line.layout.remaining_free_space > 0.0f) {
            line.layout.main_dim +=
                line.layout.remaining_free_space / static_cast<float>(line.number_of_auto_margins);
        }
        const bool can_skip_flex =
            !args.perform_layout && sizing_mode_cross_dim == SizingMode::StretchFit;
        if (can_skip_flex) {
            // The hypothetical main size, so min-height and max-height reach an auto parent.
            line.layout.main_dim +=
                margin_for_axis(child.style, main_axis, available_inner_width) +
                bound_axis_within_min_and_max(child.style, dimension_of(main_axis),
                                              child.computed_flex_basis, main_axis_owner_size,
                                              available_inner_width);
            line.layout.cross_dim = available_inner_cross_dim;
        } else {
            line.layout.main_dim += calc_dim(child, main_axis) +
                                    margin_for_axis(child.style, main_axis, available_inner_width);
            if (baseline_layout) {
                const float ascent =
                    calculate_baseline(child) +
                    flex_start_margin(child.style, FlexDirection::Column, available_inner_width);
                const float descent =
                    child.calc_height +
                    margin_for_axis(child.style, FlexDirection::Column, available_inner_width) -
                    ascent;
                max_ascent = max_or_defined(max_ascent, ascent);
                max_descent = max_or_defined(max_descent, descent);
            } else {
                line.layout.cross_dim = max_or_defined(
                    line.layout.cross_dim,
                    calc_dim(child, cross_axis) +
                        margin_for_axis(child.style, cross_axis, available_inner_width));
            }
        }
    }
    line.layout.main_dim += trailing_pb;
    if (baseline_layout) {
        line.layout.cross_dim = max_ascent + max_descent;
    }
}

void align_cross_axis(LayoutTree& tree, LayoutNode& node, const LayoutArgs& args, FlexLine& line,
                      FlexDirection main_axis, FlexDirection cross_axis, float owner_width,
                      float available_inner_main_dim, float available_inner_cross_dim,
                      float available_inner_width, float available_inner_height,
                      float container_cross_axis, float leading_padding_and_border_cross,
                      bool is_node_flex_wrap, bool main_axis_overflows,
                      SizingMode sizing_mode_cross_dim, std::size_t line_index,
                      float& total_line_cross_dim, float& max_line_main_dim, float cross_axis_gap) {
    const Direction direction = node.style.direction;
    const bool is_main_row = is_row(main_axis);
    (void)owner_width;
    if (args.perform_layout) {
        for (LayoutNode* const child : node.line) {
            float leading_cross_dim = leading_padding_and_border_cross;
            const Align align_item = resolve_child_alignment(node, *child);
            if (align_item == Align::Stretch &&
                !flex_start_margin_auto(child->style, cross_axis, direction) &&
                !flex_end_margin_auto(child->style, cross_axis, direction)) {
                const Dimension cross_dim = dimension_of(cross_axis);
                if (!item_length_is_definite(*child, cross_dim, available_inner_cross_dim)) {
                    float child_main_size = calc_dim(*child, main_axis);
                    const float ratio = child->style.aspect_ratio;
                    float child_cross_size =
                        ratio > 0.0f
                            ? margin_for_axis(child->style, cross_axis, available_inner_width) +
                                  (is_main_row ? child_main_size / ratio : child_main_size * ratio)
                            : line.layout.cross_dim;
                    child_main_size +=
                        margin_for_axis(child->style, main_axis, available_inner_width);
                    SizingMode child_main_mode = SizingMode::StretchFit;
                    SizingMode child_cross_mode = SizingMode::StretchFit;
                    constrain_max_size_for_mode(*child, main_axis, available_inner_main_dim,
                                                available_inner_width, child_main_mode,
                                                child_main_size);
                    constrain_max_size_for_mode(*child, cross_axis, available_inner_cross_dim,
                                                available_inner_width, child_cross_mode,
                                                child_cross_size);
                    const float child_width = is_main_row ? child_main_size : child_cross_size;
                    const float child_height = !is_main_row ? child_main_size : child_cross_size;
                    const bool cross_axis_does_not_grow =
                        node.style.align_content != Align::Stretch && is_node_flex_wrap;
                    const SizingMode child_width_mode =
                        is_undefined(child_width) || (!is_main_row && cross_axis_does_not_grow)
                            ? SizingMode::MaxContent
                            : SizingMode::StretchFit;
                    const SizingMode child_height_mode =
                        is_undefined(child_height) || (is_main_row && cross_axis_does_not_grow)
                            ? SizingMode::MaxContent
                            : SizingMode::StretchFit;
                    (void)call_child(tree, *child, child_width, child_width_mode, child_height,
                                     child_height_mode, available_inner_width,
                                     available_inner_height, /*perform_layout=*/true);
                }
            } else {
                const float remaining_cross_dim =
                    container_cross_axis -
                    (calc_dim(*child, cross_axis) +
                     margin_for_axis(child->style, cross_axis, available_inner_width));
                if (flex_start_margin_auto(child->style, cross_axis, direction) &&
                    flex_end_margin_auto(child->style, cross_axis, direction)) {
                    leading_cross_dim += max_or_defined(0.0f, remaining_cross_dim / 2.0f);
                } else if (flex_end_margin_auto(child->style, cross_axis, direction)) {
                    // no-op
                } else if (flex_start_margin_auto(child->style, cross_axis, direction)) {
                    leading_cross_dim += max_or_defined(0.0f, remaining_cross_dim);
                } else if (align_item == Align::FlexStart) {
                    // no-op
                } else if (align_item == Align::Center) {
                    leading_cross_dim += remaining_cross_dim / 2.0f;
                } else {
                    leading_cross_dim += remaining_cross_dim;
                }
            }
            float& position = edge_position(*child, flex_start_edge(cross_axis));
            position = position + total_line_cross_dim + leading_cross_dim;
        }
    }
    (void)main_axis_overflows;
    (void)sizing_mode_cross_dim;
    const float applied_cross_gap = line_index != 0 ? cross_axis_gap : 0.0f;
    total_line_cross_dim += line.layout.cross_dim + applied_cross_gap;
    max_line_main_dim = max_or_defined(max_line_main_dim, line.layout.main_dim);
}

void align_multiline_content(LayoutTree& tree, LayoutNode& node, const LayoutArgs& args,
                             FlexDirection main_axis, FlexDirection cross_axis, Direction direction,
                             SizingMode sizing_mode_cross_dim, float padding_and_border_cross,
                             float leading_padding_and_border_cross, float owner_width,
                             float owner_height, float cross_axis_owner_size,
                             float available_inner_cross_dim, float available_inner_width,
                             float available_inner_height, float cross_axis_gap,
                             float total_line_cross_dim, std::size_t line_count) {
    (void)main_axis;
    const bool is_main_row = is_row(main_axis);
    if (!(args.perform_layout &&
          (node.style.flex_wrap != FlexWrap::NoWrap || is_baseline_layout(node)))) {
        return;
    }
    // Rebuild the visible items in layout order: lines are contiguous ranges of line_index.
    node.line.clear();
    for (LayoutNode* const child : node.items) {
        if (child->kind != ContextKind::Hidden) {
            node.line.push_back(child);
        }
    }
    float lead_per_line = 0.0f;
    float current_lead = leading_padding_and_border_cross;
    float extra_space_per_line = 0.0f;
    const Dimension cross_dim = dimension_of(cross_axis);
    const float unclamped_cross_dim =
        sizing_mode_cross_dim == SizingMode::StretchFit
            ? available_inner_cross_dim + padding_and_border_cross
        : item_length_is_definite(node, cross_dim, cross_axis_owner_size)
            ? resolved_dimension(node.style, cross_dim, cross_axis_owner_size, owner_width)
            : total_line_cross_dim + padding_and_border_cross;
    const float inner_cross_dim =
        bound_axis(node.style, cross_axis, unclamped_cross_dim, owner_height, owner_width) -
        padding_and_border_cross;
    const float remaining_align_content_dim = inner_cross_dim - total_line_cross_dim;
    const Align align_content = remaining_align_content_dim >= 0.0f
                                    ? node.style.align_content
                                    : fallback_alignment(node.style.align_content);
    switch (align_content) {
    case Align::FlexEnd:
        current_lead += remaining_align_content_dim;
        break;
    case Align::Center:
        current_lead += remaining_align_content_dim / 2.0f;
        break;
    case Align::Stretch:
        extra_space_per_line = remaining_align_content_dim / static_cast<float>(line_count);
        break;
    case Align::SpaceAround:
        current_lead += remaining_align_content_dim / (2.0f * static_cast<float>(line_count));
        lead_per_line = remaining_align_content_dim / static_cast<float>(line_count);
        break;
    case Align::SpaceEvenly:
        current_lead += remaining_align_content_dim / static_cast<float>(line_count + 1);
        lead_per_line = remaining_align_content_dim / static_cast<float>(line_count + 1);
        break;
    case Align::SpaceBetween:
        if (line_count > 1) {
            lead_per_line = remaining_align_content_dim / static_cast<float>(line_count - 1);
        }
        break;
    case Align::Auto:
    case Align::FlexStart:
    case Align::Baseline:
        break;
    }
    std::size_t cursor = 0;
    for (std::size_t i = 0; i < line_count; ++i) {
        const std::size_t start = cursor;
        float line_height = 0.0f;
        float max_ascent_for_line = 0.0f;
        float max_descent_for_line = 0.0f;
        while (cursor < node.line.size() && node.line[cursor]->line_index == i) {
            LayoutNode& child = *node.line[cursor];
            if (is_defined(calc_dim(child, cross_axis)) && calc_dim(child, cross_axis) >= 0.0f) {
                line_height =
                    max_or_defined(line_height, calc_dim(child, cross_axis) +
                                                    margin_for_axis(child.style, cross_axis,
                                                                    available_inner_width));
            }
            if (resolve_child_alignment(node, child) == Align::Baseline) {
                const float ascent =
                    calculate_baseline(child) +
                    flex_start_margin(child.style, FlexDirection::Column, available_inner_width);
                const float descent =
                    child.calc_height +
                    margin_for_axis(child.style, FlexDirection::Column, available_inner_width) -
                    ascent;
                max_ascent_for_line = max_or_defined(max_ascent_for_line, ascent);
                max_descent_for_line = max_or_defined(max_descent_for_line, descent);
                line_height =
                    max_or_defined(line_height, max_ascent_for_line + max_descent_for_line);
            }
            ++cursor;
        }
        current_lead += i != 0 ? cross_axis_gap : 0.0f;
        line_height += extra_space_per_line;
        for (std::size_t index = start; index < cursor; ++index) {
            LayoutNode& child = *node.line[index];
            switch (resolve_child_alignment(node, child)) {
            case Align::FlexStart:
                edge_position(child, flex_start_edge(cross_axis)) =
                    current_lead +
                    flex_start_position(child.style, cross_axis, available_inner_width);
                break;
            case Align::FlexEnd:
                edge_position(child, flex_start_edge(cross_axis)) =
                    current_lead + line_height -
                    flex_end_margin(child.style, cross_axis, available_inner_width) -
                    calc_dim(child, cross_axis);
                break;
            case Align::Center: {
                const float child_height = calc_dim(child, cross_axis);
                edge_position(child, flex_start_edge(cross_axis)) =
                    current_lead + (line_height - child_height) / 2.0f;
                break;
            }
            case Align::Stretch:
                edge_position(child, flex_start_edge(cross_axis)) =
                    current_lead +
                    flex_start_margin(child.style, cross_axis, available_inner_width);
                if (!item_length_is_definite(child, cross_dim, available_inner_cross_dim)) {
                    float child_width = 0.0f;
                    float child_height = 0.0f;
                    if (is_main_row) {
                        child_width = child.calc_width + margin_for_axis(child.style, main_axis,
                                                                         available_inner_width);
                        child_height = lead_per_line + line_height;
                    } else {
                        child_width = lead_per_line + line_height;
                        child_height = child.calc_height + margin_for_axis(child.style, cross_axis,
                                                                           available_inner_width);
                    }
                    if (!(inexact_equals(child_width, child.calc_width) &&
                          inexact_equals(child_height, child.calc_height))) {
                        (void)call_child(tree, child, child_width, SizingMode::StretchFit,
                                         child_height, SizingMode::StretchFit,
                                         available_inner_width, available_inner_height, true);
                    }
                }
                break;
            case Align::Baseline:
                edge_position(child, PhysicalEdge::Top) =
                    current_lead + max_ascent_for_line - calculate_baseline(child) +
                    flex_start_position(child.style, FlexDirection::Column,
                                        available_inner_cross_dim);
                break;
            case Align::Auto:
            case Align::SpaceBetween:
            case Align::SpaceAround:
            case Align::SpaceEvenly:
                break;
            }
        }
        current_lead = current_lead + lead_per_line + line_height;
    }
    (void)direction;
}

void apply_wrap_reverse_and_trailing(LayoutNode& node, FlexDirection main_axis,
                                     FlexDirection cross_axis) noexcept {
    if (node.style.flex_wrap == FlexWrap::WrapReverse) {
        for (LayoutNode* const child : node.items) {
            if (child->kind == ContextKind::Hidden || child->is_out_of_flow()) {
                continue;
            }
            float& position = edge_position(*child, flex_start_edge(cross_axis));
            position = calc_dim(node, cross_axis) - position - calc_dim(*child, cross_axis);
        }
    }
    const bool needs_main_trailing = needs_trailing_position(main_axis);
    const bool needs_cross_trailing = needs_trailing_position(cross_axis);
    if (needs_main_trailing || needs_cross_trailing) {
        for (LayoutNode* const child : node.items) {
            if (child->kind == ContextKind::Hidden || child->is_out_of_flow()) {
                continue;
            }
            if (needs_main_trailing) {
                edge_position(*child, flex_end_edge(main_axis)) =
                    calc_dim(node, main_axis) - calc_dim(*child, main_axis) -
                    edge_position(*child, flex_start_edge(main_axis));
            }
            if (needs_cross_trailing) {
                edge_position(*child, flex_end_edge(cross_axis)) =
                    calc_dim(node, cross_axis) - calc_dim(*child, cross_axis) -
                    edge_position(*child, flex_start_edge(cross_axis));
            }
        }
    }
}

} // namespace tessera::ui::layout::ctx::flex_detail
