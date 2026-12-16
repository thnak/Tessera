// SPDX-License-Identifier: MIT
//
// Absolute positioning, once, for every context (ADR-143 section 3.5). The containing block is the
// padding box of the nearest positioned ancestor (the root's padding box when there is none).
// The static position of an offset-less axis is the parent's content-box origin; a context that
// knows better (flex's alignment of an absolute child) supplies it in a later slice.

#include "context/dispatcher.hpp"

#include <algorithm>
#include <optional>

namespace tessera::ui::layout::ctx {

namespace {

struct ContainingBlock {
    float x = 0.0f; // padding box in the container's border-box coordinates
    float y = 0.0f;
    float width = 0.0f;
    float height = 0.0f;
};

// The size an absolute child is given on one axis: its own, or what two insets leave.
std::optional<float> known_extent(const std::optional<float>& size,
                                  const std::optional<float>& inset_start,
                                  const std::optional<float>& inset_end, float extent,
                                  float margins) noexcept {
    if (size.has_value()) {
        return size;
    }
    if (inset_start.has_value() && inset_end.has_value()) {
        return std::max(0.0f, extent - *inset_start - *inset_end - margins);
    }
    return std::nullopt;
}

// Start coordinate of the child's margin edge's inner box on one axis, in the container's
// border-box coordinates.
float start_coordinate(const std::optional<float>& inset_start,
                       const std::optional<float>& inset_end, float block_start, float block_extent,
                       float margin_start, float margin_end, float child_extent,
                       float static_start) noexcept {
    if (inset_start.has_value()) {
        return block_start + *inset_start + margin_start;
    }
    if (inset_end.has_value()) {
        return block_start + block_extent - *inset_end - margin_end - child_extent;
    }
    return static_start + margin_start;
}

void place_absolute(LayoutTree& tree, const ContainingBlock& block, LayoutNode& child,
                    const LayoutNode& parent, Point parent_origin) {
    const ResolvedStyle& style = child.style;
    const float margin_x = style.margin.left + style.margin.right;
    const float margin_y = style.margin.top + style.margin.bottom;

    ContextInput input;
    input.mode = RunMode::PerformLayout;
    input.known.width =
        known_extent(style.width, style.inset_left, style.inset_right, block.width, margin_x);
    input.known.height =
        known_extent(style.height, style.inset_top, style.inset_bottom, block.height, margin_y);
    input.parent_size.width = block.width;
    input.parent_size.height = block.height;
    input.avail.width =
        AvailableSpace::definite(std::max(0.0f, block.width - style.inset_left.value_or(0.0f) -
                                                    style.inset_right.value_or(0.0f) - margin_x));
    input.avail.height =
        AvailableSpace::definite(std::max(0.0f, block.height - style.inset_top.value_or(0.0f) -
                                                    style.inset_bottom.value_or(0.0f) - margin_y));

    const ContextOutput output = compute_child_layout(tree, child, input);
    if (child.kind == ContextKind::Hidden) {
        return;
    }

    const float static_x = parent_origin.x + parent.style.border.left + parent.style.padding.left;
    const float static_y = parent_origin.y + parent.style.border.top + parent.style.padding.top;
    const float x =
        start_coordinate(style.inset_left, style.inset_right, block.x, block.width,
                         style.margin.left, style.margin.right, output.size.width, static_x);
    const float y =
        start_coordinate(style.inset_top, style.inset_bottom, block.y, block.height,
                         style.margin.top, style.margin.bottom, output.size.height, static_y);
    child.layout.position = Point{x - parent_origin.x, y - parent_origin.y};
}

// Visits the absolute children of `parent` and of the static descendants that can hold some.
// `origin` is `parent`'s border-box origin in the container's border-box coordinates. A positioned
// descendant resolves its own absolute children when it is laid out, so the walk stops there.
void walk(LayoutTree& tree, const ContainingBlock& block, const LayoutNode& parent, Point origin) {
    for (LayoutNode* const child : parent.children) {
        if (child->is_out_of_flow()) {
            place_absolute(tree, block, *child, parent, origin);
            continue;
        }
        if (child->is_positioned() || child->kind == ContextKind::Hidden || child->abs_below == 0) {
            continue;
        }
        walk(tree, block, *child,
             Point{origin.x + child->layout.position.x, origin.y + child->layout.position.y});
    }
}

} // namespace

void resolve_absolute_children(LayoutTree& tree, LayoutNode& container) {
    const ResolvedStyle& style = container.style;
    ContainingBlock block;
    block.x = style.border.left;
    block.y = style.border.top;
    block.width =
        std::max(0.0f, container.layout.size.width - style.border.left - style.border.right);
    block.height =
        std::max(0.0f, container.layout.size.height - style.border.top - style.border.bottom);
    walk(tree, block, container, Point{});
}

} // namespace tessera::ui::layout::ctx
