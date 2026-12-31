// SPDX-License-Identifier: MIT
//
// Flex line collection and free-space distribution (ADR-143 slice 3): a native port of the old
// engine's `calculateFlexLine`, `resolveFlexibleLength`, `distributeFreeSpaceFirstPass` and
// `distributeFreeSpaceSecondPass`. Operation order and single-precision arithmetic match the old
// engine so the corpus snapshots stay byte-identical (ADR-143 section 6.2).

#include "context/flex_internal.hpp"

#include <algorithm>
#include <cmath>

namespace tessera::ui::layout::ctx::flex_detail {

using namespace style_math;

namespace {

void distribute_free_space_first_pass(const LayoutNode& node, FlexLine& line,
                                      FlexDirection main_axis, float owner_width,
                                      float main_axis_owner_size, float available_inner_main_dim,
                                      float available_inner_width) {
    float delta_free_space = 0.0f;
    for (LayoutNode* const child : node.line) {
        if (child->flex_frozen()) {
            continue;
        }
        const float child_flex_basis = bound_axis_within_min_and_max(
            child->style, dimension_of(main_axis), child->computed_flex_basis, main_axis_owner_size,
            owner_width);
        if (line.layout.remaining_free_space < 0.0f) {
            const float shrink_scaled = -resolve_flex_shrink(*child) * child_flex_basis;
            if (is_defined(shrink_scaled) && shrink_scaled != 0.0f) {
                const float base_main =
                    child_flex_basis + line.layout.remaining_free_space /
                                           line.layout.total_flex_shrink_scaled_factors *
                                           shrink_scaled;
                const float bound_main =
                    bound_axis(child->style, main_axis, base_main, available_inner_main_dim,
                               available_inner_width);
                if (is_defined(base_main) && is_defined(bound_main) && base_main != bound_main) {
                    delta_free_space += bound_main - child_flex_basis;
                    line.layout.total_flex_shrink_scaled_factors -=
                        (-resolve_flex_shrink(*child) * child->computed_flex_basis);
                }
            }
        } else if (line.layout.remaining_free_space > 0.0f) {
            const float grow = resolve_flex_grow(*child);
            if (is_defined(grow) && grow != 0.0f) {
                const float base_main = child_flex_basis + line.layout.remaining_free_space /
                                                               line.layout.total_flex_grow_factors *
                                                               grow;
                const float bound_main =
                    bound_axis(child->style, main_axis, base_main, available_inner_main_dim,
                               available_inner_width);
                if (is_defined(base_main) && is_defined(bound_main) && base_main != bound_main) {
                    delta_free_space += bound_main - child_flex_basis;
                    line.layout.total_flex_grow_factors -= grow;
                }
            }
        }
    }
    line.layout.remaining_free_space -= delta_free_space;
}

float distribute_free_space_second_pass(LayoutTree& tree, LayoutNode& node, FlexLine& line,
                                        FlexDirection main_axis, FlexDirection cross_axis,
                                        Direction direction, float owner_width,
                                        float main_axis_owner_size, float available_inner_main_dim,
                                        float available_inner_cross_dim,
                                        float available_inner_width, float available_inner_height,
                                        bool main_axis_overflows, SizingMode sizing_mode_cross_dim,
                                        bool perform_layout) {
    float delta_free_space = 0.0f;
    const bool is_main_axis_row = is_row(main_axis);
    const bool is_node_flex_wrap = node.style.flex_wrap != FlexWrap::NoWrap;

    for (LayoutNode* const child : node.line) {
        const float child_flex_basis = bound_axis_within_min_and_max(
            child->style, dimension_of(main_axis), child->computed_flex_basis, main_axis_owner_size,
            owner_width);
        float updated_main_size = child_flex_basis;
        if (child->flex_frozen()) {
            updated_main_size = row_automatic_minimum(tree, *child, available_inner_width);
        } else if (is_defined(line.layout.remaining_free_space) &&
                   line.layout.remaining_free_space < 0.0f) {
            const float shrink_scaled = -resolve_flex_shrink(*child) * child_flex_basis;
            if (shrink_scaled != 0.0f) {
                float child_size = kUndefined;
                if (is_defined(line.layout.total_flex_shrink_scaled_factors) &&
                    line.layout.total_flex_shrink_scaled_factors == 0.0f) {
                    child_size = child_flex_basis + shrink_scaled;
                } else {
                    child_size = child_flex_basis + (line.layout.remaining_free_space /
                                                     line.layout.total_flex_shrink_scaled_factors) *
                                                        shrink_scaled;
                }
                updated_main_size = bound_axis(child->style, main_axis, child_size,
                                               available_inner_main_dim, available_inner_width);
            }
        } else if (is_defined(line.layout.remaining_free_space) &&
                   line.layout.remaining_free_space > 0.0f) {
            const float grow = resolve_flex_grow(*child);
            if (is_defined(grow) && grow != 0.0f) {
                updated_main_size =
                    bound_axis(child->style, main_axis,
                               child_flex_basis + line.layout.remaining_free_space /
                                                      line.layout.total_flex_grow_factors * grow,
                               available_inner_main_dim, available_inner_width);
            }
        }
        delta_free_space += updated_main_size - child_flex_basis;

        const float margin_main = margin_for_axis(child->style, main_axis, available_inner_width);
        const float margin_cross = margin_for_axis(child->style, cross_axis, available_inner_width);
        float child_cross_size = kUndefined;
        float child_main_size = updated_main_size + margin_main;
        SizingMode child_cross_mode = SizingMode::MaxContent;
        SizingMode child_main_mode = SizingMode::StretchFit;

        const float ratio = child->style.aspect_ratio;
        const Dimension cross_dim = dimension_of(cross_axis);
        if (ratio > 0.0f) {
            child_cross_size = is_main_axis_row ? (child_main_size - margin_main) / ratio
                                                : (child_main_size - margin_main) * ratio;
            child_cross_mode = SizingMode::StretchFit;
            child_cross_size += margin_cross;
        } else if (is_defined(available_inner_cross_dim) &&
                   !item_length_is_definite(*child, cross_dim, available_inner_cross_dim) &&
                   sizing_mode_cross_dim == SizingMode::StretchFit &&
                   !(is_node_flex_wrap && main_axis_overflows) &&
                   resolve_child_alignment(node, *child) == Align::Stretch &&
                   !flex_start_margin_auto(child->style, cross_axis, direction) &&
                   !flex_end_margin_auto(child->style, cross_axis, direction)) {
            child_cross_size = available_inner_cross_dim;
            child_cross_mode = SizingMode::StretchFit;
        } else if (!item_length_is_definite(*child, cross_dim, available_inner_cross_dim)) {
            child_cross_size = available_inner_cross_dim;
            child_cross_mode =
                is_undefined(child_cross_size) ? SizingMode::MaxContent : SizingMode::FitContent;
        } else {
            child_cross_size =
                resolved_dimension(child->style, cross_dim, available_inner_cross_dim,
                                   available_inner_width) +
                margin_cross;
            const bool loose_percentage =
                processed_dimension(child->style, cross_dim).is_percent() &&
                sizing_mode_cross_dim != SizingMode::StretchFit;
            child_cross_mode = is_undefined(child_cross_size) || loose_percentage
                                   ? SizingMode::MaxContent
                                   : SizingMode::StretchFit;
        }
        constrain_max_size_for_mode(*child, main_axis, available_inner_main_dim,
                                    available_inner_width, child_main_mode, child_main_size);
        constrain_max_size_for_mode(*child, cross_axis, available_inner_cross_dim,
                                    available_inner_width, child_cross_mode, child_cross_size);

        const bool requires_stretch_layout =
            !item_length_is_definite(*child, cross_dim, available_inner_cross_dim) &&
            resolve_child_alignment(node, *child) == Align::Stretch &&
            !flex_start_margin_auto(child->style, cross_axis, direction) &&
            !flex_end_margin_auto(child->style, cross_axis, direction);
        const float child_width = is_main_axis_row ? child_main_size : child_cross_size;
        const float child_height = !is_main_axis_row ? child_main_size : child_cross_size;
        const SizingMode child_width_mode = is_main_axis_row ? child_main_mode : child_cross_mode;
        const SizingMode child_height_mode = !is_main_axis_row ? child_main_mode : child_cross_mode;
        const bool is_layout_pass = perform_layout && !requires_stretch_layout;
        (void)call_child(tree, *child, child_width, child_width_mode, child_height,
                         child_height_mode, available_inner_width, available_inner_height,
                         is_layout_pass);
    }
    return delta_free_space;
}

} // namespace

void calculate_flex_line(LayoutTree& tree, LayoutNode& node, const LayoutArgs& args,
                         float main_axis_owner_size, float available_inner_width,
                         float available_inner_main_dim, std::size_t& cursor,
                         std::size_t line_count, FlexLine& out) {
    (void)args;
    node.line.clear();
    out = FlexLine{};
    const Direction direction = node.style.direction;
    const FlexDirection main_axis = resolve_direction(node.style.flex_direction, direction);
    const bool is_node_flex_wrap = node.style.flex_wrap != FlexWrap::NoWrap;
    const float gap = gap_for_axis(node.style, main_axis, available_inner_main_dim);
    LayoutNode* first_element = nullptr;
    float size_consumed_including_min = 0.0f;

    for (; cursor < node.items.size(); ++cursor) {
        LayoutNode* const child = node.items[cursor];
        if (child->kind == ContextKind::Hidden) {
            continue;
        }
        if (first_element == nullptr) {
            first_element = child;
        }
        if (flex_start_margin_auto(child->style, main_axis, direction)) {
            ++out.number_of_auto_margins;
        }
        if (flex_end_margin_auto(child->style, main_axis, direction)) {
            ++out.number_of_auto_margins;
        }
        child->line_index = static_cast<std::uint32_t>(line_count);
        child->set_flex_frozen(false);
        const float child_margin_main =
            margin_for_axis(child->style, main_axis, available_inner_width);
        const float leading_gap = child == first_element ? 0.0f : gap;
        const float flex_basis_with_min_max = bound_axis_within_min_and_max(
            child->style, dimension_of(main_axis), child->computed_flex_basis, main_axis_owner_size,
            available_inner_width);
        // A line breaks on the hypothetical size, which includes the automatic minimum; only a
        // basis that does not come from the content can be below it.
        float hypothetical = flex_basis_with_min_max;
        if (is_node_flex_wrap && is_row(main_axis) && child->style.flex_basis.is_defined() &&
            has_row_automatic_minimum(*child)) {
            hypothetical =
                std::max(hypothetical, row_automatic_minimum(tree, *child, available_inner_width));
        }
        if (size_consumed_including_min + hypothetical + child_margin_main + leading_gap >
                available_inner_main_dim &&
            is_node_flex_wrap && !node.line.empty()) {
            break;
        }
        size_consumed_including_min += hypothetical + child_margin_main + leading_gap;
        out.size_consumed += flex_basis_with_min_max + child_margin_main + leading_gap;
        if (is_node_flexible(*child)) {
            out.layout.total_flex_grow_factors += resolve_flex_grow(*child);
            out.layout.total_flex_shrink_scaled_factors +=
                -resolve_flex_shrink(*child) * child->computed_flex_basis;
        }
        node.line.push_back(child);
    }
    if (out.layout.total_flex_grow_factors > 0.0f && out.layout.total_flex_grow_factors < 1.0f) {
        out.layout.total_flex_grow_factors = 1.0f;
    }
    if (out.layout.total_flex_shrink_scaled_factors > 0.0f &&
        out.layout.total_flex_shrink_scaled_factors < 1.0f) {
        out.layout.total_flex_shrink_scaled_factors = 1.0f;
    }
}

void resolve_flexible_length(LayoutTree& tree, LayoutNode& node, const LayoutArgs& args,
                             FlexLine& line, FlexDirection main_axis, FlexDirection cross_axis,
                             float owner_width, float main_axis_owner_size,
                             float available_inner_main_dim, float available_inner_cross_dim,
                             float available_inner_width, float available_inner_height,
                             bool main_axis_overflows, SizingMode sizing_mode_cross_dim,
                             bool definite_main) {
    // Items raised to their minimum in a content-sized container grow it rather than use up space.
    const float original_free_space =
        line.layout.remaining_free_space +
        freeze_automatic_minimums(tree, node, line, main_axis, owner_width, main_axis_owner_size,
                                  available_inner_width, definite_main);
    distribute_free_space_first_pass(node, line, main_axis, owner_width, main_axis_owner_size,
                                     available_inner_main_dim, available_inner_width);
    const float distributed = distribute_free_space_second_pass(
        tree, node, line, main_axis, cross_axis, node.style.direction, owner_width,
        main_axis_owner_size, available_inner_main_dim, available_inner_cross_dim,
        available_inner_width, available_inner_height, main_axis_overflows, sizing_mode_cross_dim,
        args.perform_layout);
    line.layout.remaining_free_space = original_free_space - distributed;
}

} // namespace tessera::ui::layout::ctx::flex_detail
