// SPDX-License-Identifier: MIT

#include "context/min_content.hpp"
#include "context/style_math.hpp"
#include "tessera/ui/text/text_measure_cache.hpp"

#include <algorithm>
#include <cstddef>
#include <string_view>

namespace tessera::ui::layout::ctx {

using namespace style_math;

namespace {

// Keeps a box sized to the minimum from breaking its longest word on float rounding when the leaf
// subtracts the padding again.
constexpr float kRoundingSlack = 0.001f;

float text_min_width(LayoutTree& tree, const LayoutNode& node) {
    text::TextMeasureCache* const cache = tree.text_cache();
    if (cache == nullptr) {
        return 0.0f;
    }
    text::TextStyle style = node.text_style;
    // `break-word` breaks a word only when the box is already too narrow, so it does not lower the
    // minimum; `anywhere` (and `word-break: break-all`) does.
    if (style.overflow_wrap != text::OverflowWrap::Anywhere) {
        style.overflow_wrap = text::OverflowWrap::Normal;
    }
    style.text_wrap_balance = false;
    style.max_lines = 0;
    text::TextConstraints constraints;
    constraints.max_width = 0.0f;
    constraints.wrap = true;
    const float width = cache->measure(node.text, style, constraints).width;
    return width > 0.0f ? width + kRoundingSlack : 0.0f;
}

// The outer width one in-flow child asks of its parent's min-content.
float contribution(LayoutTree& tree, LayoutNode& child) {
    float width = resolved_dimension(child.style, Dimension::Width, kUndefined, kUndefined);
    if (is_undefined(width)) {
        width = min_content_width(tree, child);
    }
    width = bound_axis(child.style, FlexDirection::Row, width, kUndefined, kUndefined);
    return width + margin_for_axis(child.style, FlexDirection::Row, kUndefined);
}

struct Sum {
    float total = 0.0f;
    float widest = 0.0f;
    std::size_t count = 0;
};

void add_children(LayoutTree& tree, LayoutNode& owner, Sum& sum) {
    for (LayoutNode* const child : owner.children) {
        if (child->kind == ContextKind::Hidden || child->is_out_of_flow()) {
            continue;
        }
        if (child->style.contents) {
            add_children(tree, *child, sum);
            continue;
        }
        const float width = contribution(tree, *child);
        sum.total += width;
        sum.widest = std::max(sum.widest, width);
        ++sum.count;
    }
}

} // namespace

float min_content_width(LayoutTree& tree, LayoutNode& node) {
    if (node.cache.min_content_width() >= 0.0f) {
        return node.cache.min_content_width();
    }
    const float edges =
        padding_border_for_axis(node.style, FlexDirection::Row, Direction::Ltr, kUndefined);
    float content = 0.0f;
    if (node.style.overflow == Overflow::Visible) {
        if (!node.text.empty() && node.children.empty()) {
            content = text_min_width(tree, node);
        } else {
            Sum sum;
            add_children(tree, node, sum);
            const bool in_a_row = node.kind == ContextKind::Flex &&
                                  is_row(node.style.flex_direction) &&
                                  node.style.flex_wrap == FlexWrap::NoWrap;
            content = sum.widest;
            if (in_a_row && sum.count > 0) {
                content = sum.total + gap_for_axis(node.style, FlexDirection::Row, kUndefined) *
                                          static_cast<float>(sum.count - 1);
            }
        }
    }
    const float width = content + edges;
    node.cache.set_min_content_width(width);
    return width;
}

} // namespace tessera::ui::layout::ctx
