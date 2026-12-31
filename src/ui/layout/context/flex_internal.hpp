// SPDX-License-Identifier: MIT
//
// Internal declarations of the flex formatting context (ADR-143 slice 3): the old
// engine-compatible flexbox algorithm ported onto `LayoutTree`/`LayoutNode`. Split across
// flex_context.cpp (entry, child dispatch, basis), flex_lines.cpp (line breaking and free-space
// distribution) and flex_position.cpp (justification, alignment, final dimensions).

#pragma once

#include "context/dispatcher.hpp"
#include "context/layout_tree.hpp"
#include "context/style_math.hpp"

#include <cstddef>

namespace tessera::ui::layout::ctx::flex_detail {

// Whether an item's axis is definite for sizing. A table's authored point `height` is the table
// box's, not the wrapper's: the captions sit outside it (CSS 17.4, table-layout.md section 5), so
// the flex sizing must treat that height as auto and let the table context measure the wrapper -
// the old adapter left the old engine's height unset for exactly this case.
[[nodiscard]] inline bool item_length_is_definite(const LayoutNode& node, style_math::Dimension dim,
                                                  float reference) noexcept {
    if (dim == style_math::Dimension::Height && node.kind == ContextKind::Table &&
        (node.style.height.is_points() || node.style.height.is_percent())) {
        return false;
    }
    return style_math::has_definite_length(node.style, dim, reference);
}

// The ADR sketch's available-space model maps onto the old engine's three sizing modes: an exact
// size
// (`StretchFit`), an at-most constraint (`FitContent`), or unbounded (`MaxContent`).
enum class SizingMode : std::uint8_t { StretchFit, MaxContent, FitContent };

struct LineLayout {
    float total_flex_grow_factors = 0.0f;
    float total_flex_shrink_scaled_factors = 0.0f;
    float remaining_free_space = 0.0f;
    float main_dim = 0.0f;
    float cross_dim = 0.0f;
};

struct FlexLine {
    float size_consumed = 0.0f;
    std::size_t number_of_auto_margins = 0;
    LineLayout layout;
};

struct LayoutArgs {
    LayoutTree* tree = nullptr;
    LayoutNode* node = nullptr;
    float available_width = style_math::kUndefined;
    float available_height = style_math::kUndefined;
    Direction owner_direction = Direction::Ltr;
    SizingMode width_mode = SizingMode::MaxContent;
    SizingMode height_mode = SizingMode::MaxContent;
    float owner_width = style_math::kUndefined;
    float owner_height = style_math::kUndefined;
    bool perform_layout = false;
};

[[nodiscard]] ContextOutput compute_flex(LayoutTree& tree, LayoutNode& node,
                                         const ContextInput& input);

// Automatic minimum size of a row item (flex_minimum.cpp).
[[nodiscard]] bool has_row_automatic_minimum(const LayoutNode& child) noexcept;
[[nodiscard]] float row_automatic_minimum(LayoutTree& tree, LayoutNode& child, float inner_width);
// Whether a relaid-out row item of unchanged size keeps the line's distribution valid.
[[nodiscard]] bool row_minimum_still_met(LayoutTree& tree, LayoutNode& child, float owner_width);
// Returns the space the line gained, non-zero only when the container is not `definite_main`.
[[nodiscard]] float freeze_automatic_minimums(LayoutTree& tree, LayoutNode& node, FlexLine& line,
                                              FlexDirection main_axis, float owner_width,
                                              float main_axis_owner_size, float inner_width,
                                              bool definite_main);

// the old engine's `constrainMaxSizeForMode`.
inline void constrain_max_size_for_mode(const LayoutNode& node, FlexDirection axis,
                                        float owner_axis_size, float owner_width, SizingMode& mode,
                                        float& size) noexcept {
    using namespace style_math;
    const float max_size =
        resolved_max_dimension(node.style, dimension_of(axis), owner_axis_size, owner_width) +
        margin_for_axis(node.style, axis, owner_width);
    switch (mode) {
    case SizingMode::StretchFit:
    case SizingMode::FitContent:
        size = (is_undefined(max_size) || size < max_size) ? size : max_size;
        break;
    case SizingMode::MaxContent:
        if (is_defined(max_size)) {
            mode = SizingMode::FitContent;
            size = max_size;
        }
        break;
    }
}

// the old engine's `calculateLayoutInternal`/`calculateLayoutImpl` minus the caching (the
// dispatcher's per-node cache is that cache). Sets `node.calc_width`/`calc_height` and, when laying
// out, the children's edge positions.
void calculate_layout(LayoutTree& tree, LayoutNode& node, float available_width,
                      float available_height, Direction owner_direction, SizingMode width_mode,
                      SizingMode height_mode, float owner_width, float owner_height,
                      bool perform_layout);

// Sends a child through `compute_child_layout`, translating the old engine's (available size,
// sizing mode) into a `ContextInput`, and records its measured dimensions on the child scratch
// fields.
[[nodiscard]] ContextOutput call_child(LayoutTree& tree, LayoutNode& child, float available_width,
                                       SizingMode width_mode, float available_height,
                                       SizingMode height_mode, float owner_width,
                                       float owner_height, bool perform_layout);

[[nodiscard]] float calculate_available_inner_dimension(const LayoutNode& node,
                                                        style_math::Dimension dimension,
                                                        float available_dim,
                                                        float padding_and_border, float owner_dim,
                                                        float owner_width) noexcept;

// Collects the node's layout items into `node.items`: direct children in CSS `order`, with
// `display: contents` children expanded in place, absolute/fixed children left to the dispatcher.
void collect_layout_items(LayoutNode& node);

[[nodiscard]] float compute_flex_basis_for_children(LayoutTree& tree, LayoutNode& node,
                                                    const LayoutArgs& args, float inner_width,
                                                    float inner_height, FlexDirection main_axis);

[[nodiscard]] float compute_flex_basis_for_child(LayoutTree& tree, LayoutNode& node,
                                                 LayoutNode& child, const LayoutArgs& args,
                                                 float width, SizingMode width_mode, float height,
                                                 SizingMode height_mode, float owner_width,
                                                 float owner_height);

void calculate_flex_line(LayoutTree& tree, LayoutNode& node, const LayoutArgs& args,
                         float main_axis_owner_size, float available_inner_width,
                         float available_inner_main_dim, std::size_t& cursor,
                         std::size_t line_count, FlexLine& out);

void resolve_flexible_length(LayoutTree& tree, LayoutNode& node, const LayoutArgs& args,
                             FlexLine& line, FlexDirection main_axis, FlexDirection cross_axis,
                             float owner_width, float main_axis_owner_size,
                             float available_inner_main_dim, float available_inner_cross_dim,
                             float available_inner_width, float available_inner_height,
                             bool main_axis_overflows, SizingMode sizing_mode_cross_dim,
                             bool definite_main);

[[nodiscard]] float calculate_baseline(const LayoutNode& node);
[[nodiscard]] bool is_baseline_layout(const LayoutNode& node);
[[nodiscard]] Align resolve_child_alignment(const LayoutNode& node,
                                            const LayoutNode& child) noexcept;
[[nodiscard]] Align fallback_alignment(Align align) noexcept;
[[nodiscard]] Justify fallback_alignment(Justify justify) noexcept;

// `flex_position.cpp`.
void justify_main_axis(LayoutTree& tree, LayoutNode& node, const LayoutArgs& args, FlexLine& line,
                       FlexDirection main_axis, FlexDirection cross_axis,
                       SizingMode sizing_mode_main_dim, SizingMode sizing_mode_cross_dim,
                       float main_axis_owner_size, float owner_width,
                       float available_inner_main_dim, float available_inner_cross_dim,
                       float available_inner_width);

void align_cross_axis(LayoutTree& tree, LayoutNode& node, const LayoutArgs& args, FlexLine& line,
                      FlexDirection main_axis, FlexDirection cross_axis, float owner_width,
                      float available_inner_main_dim, float available_inner_cross_dim,
                      float available_inner_width, float available_inner_height,
                      float container_cross_axis, float leading_padding_and_border_cross,
                      bool is_node_flex_wrap, bool main_axis_overflows,
                      SizingMode sizing_mode_cross_dim, std::size_t line_index,
                      float& total_line_cross_dim, float& max_line_main_dim, float cross_axis_gap);

void align_multiline_content(LayoutTree& tree, LayoutNode& node, const LayoutArgs& args,
                             FlexDirection main_axis, FlexDirection cross_axis, Direction direction,
                             SizingMode sizing_mode_cross_dim, float padding_and_border_cross,
                             float leading_padding_and_border_cross, float owner_width,
                             float owner_height, float cross_axis_owner_size,
                             float available_inner_cross_dim, float available_inner_width,
                             float available_inner_height, float cross_axis_gap,
                             float total_line_cross_dim, std::size_t line_count);

void apply_wrap_reverse_and_trailing(LayoutNode& node, FlexDirection main_axis,
                                     FlexDirection cross_axis) noexcept;

// Initial position (margins + relative offsets) that the old engine's `Node::setPosition` writes
// for a child before its flex steps run.
void set_initial_position(LayoutNode& node, Direction direction, float owner_width,
                          float owner_height) noexcept;

// The size-stable keep predicate (ADR-143 section 6.1): false for the exclusions the old engine's
// patch 14 and 17 prove (wrap, percentages against content, baseline alignment and
// space-distributing `justify-content` in a row). The dispatcher checks the dirty descendants
// themselves.
[[nodiscard]] bool can_keep_clean_children(const LayoutNode& node) noexcept;

} // namespace tessera::ui::layout::ctx::flex_detail
