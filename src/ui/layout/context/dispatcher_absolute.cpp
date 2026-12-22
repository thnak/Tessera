// SPDX-License-Identifier: MIT
//
// Absolute positioning, once, for every context (ADR-143 section 3.5). The containing block is the
// padding box of the nearest positioned ancestor (the root's padding box when there is none), which
// is the border box minus borders, matching the old engine's
// `layoutAbsoluteChild`/`positionAbsoluteChild`. The static position of an offset-less axis is the
// parent's content-box origin, or the flex alignment position when the parent is a flex container
// (`FlexContext` supplies it here).

#include "context/dispatcher.hpp"
#include "context/style_math.hpp"

#include <algorithm>
#include <optional>

namespace tessera::ui::layout::ctx {

namespace {

using namespace style_math;

struct ContainingBlock {
    float x = 0.0f; // padding box in the container's border-box coordinates
    float y = 0.0f;
    float width = 0.0f;
    float height = 0.0f;
};

float child_margin(const LayoutNode& child, PhysicalEdge edge, float block_width) noexcept {
    return margin_value(child.style, edge, block_width);
}

float child_margin_for_axis(const LayoutNode& child, FlexDirection axis,
                            float block_width) noexcept {
    return margin_for_axis(child.style, axis, block_width);
}

// The physical coordinate (left for a row axis, top for a column axis) of an offset-less absolute
// child, relative to its parent's border box, following the old engine's static-position rules.
float absolute_static_coordinate(const LayoutNode& parent, const LayoutNode& child,
                                 FlexDirection resolved_axis, bool is_main, float parent_extent,
                                 float child_extent, float block_width) noexcept {
    const PhysicalEdge flex_start = flex_start_edge(resolved_axis);
    const PhysicalEdge flex_end = flex_end_edge(resolved_axis);
    const auto parent_border = [&parent](PhysicalEdge edge) {
        // The scratch arrays were filled in physical left, top, right, bottom order.
        return parent.resolved_border[static_cast<std::size_t>(edge)];
    };
    const auto parent_padding = [&parent](PhysicalEdge edge) {
        return parent.resolved_padding[static_cast<std::size_t>(edge)];
    };
    const auto margin = [&child, block_width](PhysicalEdge edge) {
        return child_margin(child, edge, block_width);
    };

    Align align =
        child.style.align_self == Align::Auto ? parent.style.align_items : child.style.align_self;
    if (align == Align::Baseline && is_column(parent.style.flex_direction)) {
        align = Align::FlexStart;
    }
    if (!is_main && parent.style.flex_wrap == FlexWrap::WrapReverse) {
        if (align == Align::FlexEnd) {
            align = Align::FlexStart;
        } else if (align != Align::Center) {
            align = Align::FlexEnd;
        }
    }

    float pos_on_flex_start = 0.0f;
    if (is_main) {
        switch (parent.style.justify_content) {
        case Justify::FlexStart:
        case Justify::SpaceBetween:
            pos_on_flex_start =
                margin(flex_start) + parent_border(flex_start) + parent_padding(flex_start);
            break;
        case Justify::FlexEnd:
            pos_on_flex_start =
                parent_extent - child_extent -
                (parent_border(flex_end) + margin(flex_end) + parent_padding(flex_end));
            break;
        case Justify::Center:
        case Justify::SpaceAround:
        case Justify::SpaceEvenly: {
            const float content = parent_extent - parent_border(flex_start) -
                                  parent_border(flex_end) - parent_padding(flex_start) -
                                  parent_padding(flex_end);
            const float outer =
                child_extent + child_margin_for_axis(child, resolved_axis, block_width);
            pos_on_flex_start = (content - outer) / 2.0f + parent_border(flex_start) +
                                margin(flex_start) + parent_padding(flex_start);
            break;
        }
        }
    } else {
        switch (align) {
        case Align::Auto:
        case Align::FlexStart:
        case Align::Baseline:
        case Align::SpaceAround:
        case Align::SpaceBetween:
        case Align::Stretch:
        case Align::SpaceEvenly:
            pos_on_flex_start =
                margin(flex_start) + parent_border(flex_start) + parent_padding(flex_start);
            break;
        case Align::FlexEnd:
            pos_on_flex_start =
                parent_extent - child_extent -
                (parent_border(flex_end) + margin(flex_end) + parent_padding(flex_end));
            break;
        case Align::Center: {
            const float content = parent_extent - parent_border(flex_start) -
                                  parent_border(flex_end) - parent_padding(flex_start) -
                                  parent_padding(flex_end);
            const float outer =
                child_extent + child_margin_for_axis(child, resolved_axis, block_width);
            pos_on_flex_start = (content - outer) / 2.0f + parent_border(flex_start) +
                                margin(flex_start) + parent_padding(flex_start);
            break;
        }
        }
    }
    if (needs_trailing_position(resolved_axis)) {
        pos_on_flex_start = parent_extent - child_extent - pos_on_flex_start;
    }
    return pos_on_flex_start;
}

void place_absolute(LayoutTree& tree, const ContainingBlock& block, LayoutNode& child,
                    const LayoutNode& parent, Point parent_origin, Direction direction) {
    const ResolvedStyle& style = child.style;
    const float margin_row = child_margin_for_axis(child, FlexDirection::Row, block.width);
    const float margin_column = child_margin_for_axis(child, FlexDirection::Column, block.width);

    float child_width = kUndefined;
    float child_height = kUndefined;
    if (has_definite_length(style, Dimension::Width, block.width)) {
        child_width =
            resolved_dimension(style, Dimension::Width, block.width, block.width) + margin_row;
    } else {
        const bool start = inset_is_defined(style, PhysicalEdge::Left) &&
                           !inset_is_auto(style, PhysicalEdge::Left);
        const bool end = inset_is_defined(style, PhysicalEdge::Right) &&
                         !inset_is_auto(style, PhysicalEdge::Right);
        if (start && end) {
            // The old engine's containing node is the container; its border box minus borders is
            // block.width.
            const float inset_sum = inset_value(style, PhysicalEdge::Left, block.width) +
                                    inset_value(style, PhysicalEdge::Right, block.width);
            const float contained = block.width - inset_sum;
            child_width = max_or_defined(
                bound_axis(style, FlexDirection::Row, contained, block.width, block.width),
                padding_border_for_axis(style, FlexDirection::Row, direction, block.width));
        }
    }
    if (has_definite_length(style, Dimension::Height, block.height)) {
        child_height =
            resolved_dimension(style, Dimension::Height, block.height, block.width) + margin_column;
    } else {
        const bool start =
            inset_is_defined(style, PhysicalEdge::Top) && !inset_is_auto(style, PhysicalEdge::Top);
        const bool end = inset_is_defined(style, PhysicalEdge::Bottom) &&
                         !inset_is_auto(style, PhysicalEdge::Bottom);
        if (start && end) {
            const float inset_sum = inset_value(style, PhysicalEdge::Top, block.height) +
                                    inset_value(style, PhysicalEdge::Bottom, block.height);
            const float contained = block.height - inset_sum;
            child_height = max_or_defined(
                bound_axis(style, FlexDirection::Column, contained, block.height, block.width),
                padding_border_for_axis(style, FlexDirection::Column, direction, block.width));
        }
    }

    if (is_undefined(child_width) != is_undefined(child_height) && style.aspect_ratio > 0.0f) {
        if (is_undefined(child_width)) {
            child_width = margin_row + (child_height - margin_column) * style.aspect_ratio;
        } else if (is_undefined(child_height)) {
            child_height = margin_column + (child_width - margin_row) / style.aspect_ratio;
        }
    }

    const FlexDirection main_axis =
        resolve_direction(parent.style.flex_direction, parent.style.direction);
    const bool is_main_axis_row = is_row(main_axis);

    if (is_undefined(child_width) || is_undefined(child_height)) {
        // Measure the content, then size both axes exactly for the final pass.
        bool fit_content_width = false;
        if (!is_main_axis_row && is_undefined(child_width) && block.width > 0.0f) {
            child_width = block.width;
            fit_content_width = true;
        }
        ContextInput measure;
        measure.mode = RunMode::ComputeSize;
        measure.parent_size.width = block.width;
        measure.parent_size.height = block.height;
        if (is_undefined(child_width)) {
            measure.avail.width = AvailableSpace::max_content();
        } else if (fit_content_width) {
            measure.avail.width = AvailableSpace::definite(child_width);
        } else {
            measure.known.width = child_width - margin_row;
        }
        if (is_undefined(child_height)) {
            measure.avail.height = AvailableSpace::max_content();
        } else {
            measure.known.height = child_height - margin_column;
        }
        const ContextOutput measured = compute_child_layout(tree, child, measure);
        if (child.kind == ContextKind::Hidden) {
            return;
        }
        // An auto width with at most one inset is shrink-to-fit: the block's width was only the
        // limit the content was measured against.
        if (is_undefined(child_width) || fit_content_width) {
            child_width = measured.size.width + margin_row;
        }
        if (is_undefined(child_height)) {
            child_height = measured.size.height + margin_column;
        }
    }

    ContextInput layout;
    layout.mode = RunMode::PerformLayout;
    layout.parent_size.width = block.width;
    layout.parent_size.height = block.height;
    layout.known.width = child_width - margin_row;
    layout.known.height = child_height - margin_column;
    layout.avail.width = AvailableSpace::definite(std::max(0.0f, child_width - margin_row));
    layout.avail.height = AvailableSpace::definite(std::max(0.0f, child_height - margin_column));
    const ContextOutput output = compute_child_layout(tree, child, layout);
    if (child.kind == ContextKind::Hidden) {
        return;
    }

    const float child_extent_x = output.size.width;
    const float child_extent_y = output.size.height;

    float x = 0.0f;
    float y = 0.0f;
    // Inset-positioned axes are relative to the containing block's padding box coordinates
    // (container border box minus its borders): block.x is the container's left border.
    const bool left_set =
        inset_is_defined(style, PhysicalEdge::Left) && !inset_is_auto(style, PhysicalEdge::Left);
    const bool right_set =
        inset_is_defined(style, PhysicalEdge::Right) && !inset_is_auto(style, PhysicalEdge::Right);
    const bool top_set =
        inset_is_defined(style, PhysicalEdge::Top) && !inset_is_auto(style, PhysicalEdge::Top);
    const bool bottom_set = inset_is_defined(style, PhysicalEdge::Bottom) &&
                            !inset_is_auto(style, PhysicalEdge::Bottom);
    const float margin_left = child_margin(child, PhysicalEdge::Left, block.width);
    const float margin_right = child_margin(child, PhysicalEdge::Right, block.width);
    const float margin_top = child_margin(child, PhysicalEdge::Top, block.width);
    const float margin_bottom = child_margin(child, PhysicalEdge::Bottom, block.width);
    if (left_set) {
        x = block.x + inset_value(style, PhysicalEdge::Left, block.width) + margin_left;
    } else if (right_set) {
        x = block.x + block.width - inset_value(style, PhysicalEdge::Right, block.width) -
            margin_right - child_extent_x;
    } else {
        x = parent_origin.x + absolute_static_coordinate(parent, child, main_axis, /*is_main=*/true,
                                                         parent.layout.size.width, child_extent_x,
                                                         block.width);
    }
    if (top_set) {
        y = block.y + inset_value(style, PhysicalEdge::Top, block.height) + margin_top;
    } else if (bottom_set) {
        y = block.y + block.height - inset_value(style, PhysicalEdge::Bottom, block.height) -
            margin_bottom - child_extent_y;
    } else {
        const FlexDirection cross_axis =
            resolve_cross_direction(parent.style.flex_direction, parent.style.direction);
        y = parent_origin.y +
            absolute_static_coordinate(parent, child, cross_axis, /*is_main=*/false,
                                       parent.layout.size.height, child_extent_y, block.width);
    }
    child.layout.position = Point{x - parent_origin.x, y - parent_origin.y};
}

// Visits the absolute children of `parent` and of the static descendants that can hold some.
// `origin` is `parent`'s border-box origin in the container's border-box coordinates. A positioned
// descendant resolves its own absolute children when it is laid out, so the walk stops there.
void walk(LayoutTree& tree, const ContainingBlock& block, const LayoutNode& parent, Point origin,
          Direction direction) {
    const Direction own_direction = parent.style.direction;
    for (LayoutNode* const child : parent.children) {
        if (child->is_out_of_flow()) {
            place_absolute(tree, block, *child, parent, origin, direction);
            continue;
        }
        if (child->is_positioned() || child->kind == ContextKind::Hidden || child->abs_below == 0) {
            continue;
        }
        walk(tree, block, *child,
             Point{origin.x + child->layout.position.x, origin.y + child->layout.position.y},
             own_direction);
    }
}

} // namespace

void resolve_absolute_children(LayoutTree& tree, LayoutNode& container) {
    const ResolvedStyle& style = container.style;
    ContainingBlock block;
    block.x = border_value(style, PhysicalEdge::Left);
    block.y = border_value(style, PhysicalEdge::Top);
    block.width = std::max(0.0f, container.layout.size.width - block.x -
                                     border_value(style, PhysicalEdge::Right));
    block.height = std::max(0.0f, container.layout.size.height - block.y -
                                      border_value(style, PhysicalEdge::Bottom));
    walk(tree, block, container, Point{}, style.direction);
}

} // namespace tessera::ui::layout::ctx
