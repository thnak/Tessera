// SPDX-License-Identifier: MIT
//
// Parent-fill rules (ADR-143 slice 4), ported from `layout_block_fill.cpp`:
// `apply_block_auto_margin_fill`, `apply_block_child_style` and the flex-column containment undo of
// `apply_parent_fill_style`. The block context lays its children out through the column-flex core,
// so the child's ResolvedStyle must carry exactly the values the old adapter wrote onto the old
// engine node.

#include "context/style_fill.hpp"
#include "context/style_math.hpp"

#include <algorithm>

namespace tessera::ui::layout::ctx {

namespace {

using style_math::border_value;
using style_math::PhysicalEdge;

bool is_unset_or_zero(const Length& length) noexcept {
    return length.kind == Length::Kind::Invalid ||
           (length.kind == Length::Kind::Points && length.value == 0.0f);
}

// Points of padding plus border on the left and right, or false when either padding is a
// percentage (which cannot be folded into a point constraint).
bool horizontal_insets(const ResolvedStyle& style, float& insets) noexcept {
    insets = 0.0f;
    for (const Length* padding : {&style.padding.left, &style.padding.right}) {
        if (padding->is_percent()) {
            return false;
        }
        if (padding->is_points()) {
            insets += std::max(0.0f, padding->value);
        }
    }
    insets += border_value(style, PhysicalEdge::Left) + border_value(style, PhysicalEdge::Right);
    return true;
}

void widen_limit(Length& limit, float insets) noexcept {
    if (limit.is_points()) {
        limit.value += insets;
    }
}

// `apply_block_auto_margin_fill(node, false)`: a block box with `width: auto`, an auto side margin
// and a zero/unset other side fills its container. The old engine would shrink such an item to its
// content, so the fill is made explicit.
void apply_block_auto_margin_fill(ResolvedStyle& child) noexcept {
    if (child.position == Position::Absolute || !child.width.is_auto()) {
        return;
    }
    const bool any_auto = child.margin.left.is_auto() || child.margin.right.is_auto();
    const bool others_zero = (child.margin.left.is_auto() || is_unset_or_zero(child.margin.left)) &&
                             (child.margin.right.is_auto() || is_unset_or_zero(child.margin.right));
    float insets = 0.0f;
    if (!any_auto || !others_zero || !horizontal_insets(child, insets)) {
        return;
    }
    // The padding is inside the percentage, so the box is border-box and the limits grow by the
    // insets they were authored without.
    if (child.box_sizing == BoxSizing::ContentBox) {
        widen_limit(child.max_width, insets);
        widen_limit(child.min_width, insets);
        child.box_sizing = BoxSizing::BorderBox;
    }
    child.width = Length::percent(100.0f);
}

} // namespace

ParentFill parent_fill_of(DisplayKind display, const ResolvedStyle& parent) noexcept {
    if (display == DisplayKind::Block) {
        return ParentFill::Block;
    }
    if (display == DisplayKind::Flex &&
        (parent.flex_direction == FlexDirection::Column ||
         parent.flex_direction == FlexDirection::ColumnReverse) &&
        parent.align_items == Align::Stretch) {
        return ParentFill::FlexColumn;
    }
    return ParentFill::None;
}

void apply_parent_fill(ResolvedStyle& child, ParentFill fill) noexcept {
    if (fill == ParentFill::Block) {
        // A size-contained child's zero width is for shrink-to-fit; a block child is stretched,
        // so it fills its parent like any block (issue #1018).
        if (child.contains_inline_auto) {
            child.width = Length::auto_value();
            child.contains_inline_auto = false;
        }
        apply_block_auto_margin_fill(child);
        // A block child is not a flex item: a short container never squeezes it (it overflows).
        child.flex_shrink = 0.0f;
        if (child.inline_align_self) {
            child.align_self = Align::FlexStart;
        }
        return;
    }
    if (fill == ParentFill::FlexColumn && child.contains_inline_auto &&
        (child.align_self == Align::Auto || child.align_self == Align::Stretch)) {
        // A stretched flex item takes the column's width; only a child whose own `align-self` is
        // not auto or stretch stays shrink-to-fit.
        child.width = Length::auto_value();
        child.contains_inline_auto = false;
    }
}

} // namespace tessera::ui::layout::ctx
