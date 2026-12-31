// SPDX-License-Identifier: MIT
//
// Item measurement for the grid context (ADR-143 slice 5; a port of `grid_measure.cpp`). The
// max- and min-content contributions the track sizing reads, and the re-measure of an item's
// height at the width its column resolved to. Every measurement goes through the dispatcher, so a
// nested grid contributes its intrinsic size (delta D1).

#include "context/grid_internal.hpp"
#include "context/style_math.hpp"

#include <algorithm>
#include <cstddef>

namespace tessera::ui::layout::ctx::grid_detail {

namespace {

// The furthest a subtree reaches to the right of `origin_x`, and the leftmost descendant edge, for
// the min-content rule below.
struct Reach {
    float maximum = 0.0f;
    float first_x = kInfinity;
};

void measure_reach(const LayoutNode& node, float origin_x, Reach& out) {
    for (const LayoutNode* const child : node.children) {
        const float x = origin_x + child->layout.position.x;
        out.maximum = std::max(out.maximum, x + child->layout.size.width);
        out.first_x = std::min(out.first_x, x);
        measure_reach(*child, x, out);
    }
}

} // namespace

void GridLayout::measure_items() {
    bool need_width = columns_.needs_content;
    bool need_height = rows_.needs_content;
    for (const Item& item : items_) {
        if (item.justify_self != GridAlign::Stretch) {
            need_width = true;
        }
        if (item.align_self != GridAlign::Stretch) {
            need_height = true;
        }
        if (item.column_start + item.column_span - 1 >
            static_cast<int>(columns_.explicit_tracks.size())) {
            need_width = true;
        }
        if (item.row_start + item.row_span - 1 > static_cast<int>(rows_.explicit_tracks.size())) {
            need_height = true;
        }
    }
    heights_measured_ = need_height;
    for (Item& item : items_) {
        if (!need_width && !need_height) {
            continue;
        }
        const ContextOutput maximum = layout_item(*item.node, -1.0f, -1.0f, false);
        item.max_content_width = maximum.size.width;
        item.max_content_height = maximum.size.height;
        item.min_content_width = maximum.size.width;
        if (need_width) {
            if (!item.node->text.empty() && item.node->children.empty()) {
                // A text leaf at zero width reports its longest unbreakable run.
                item.min_content_width = layout_item(*item.node, 0.0f, -1.0f, false).size.width;
            } else if (!item.node->children.empty() &&
                       !has_definite_size(*item.node, style_math::Dimension::Width)) {
                // A container at zero width reports just its insets, so its min-content is how far
                // its descendants reach, capped by the max-content width.
                const ContextOutput narrow = layout_item(*item.node, 0.0f, -1.0f, true);
                Reach reach;
                measure_reach(*item.node, 0.0f, reach);
                const float right_inset = reach.first_x == kInfinity
                                              ? 0.0f
                                              : std::max(0.0f, narrow.size.width - reach.first_x);
                item.min_content_width = std::min(reach.maximum + right_inset, maximum.size.width);
            }
        }
    }
}

// As Chromium sizes a grid item with `aspect-ratio`: the default alignment does not stretch it on
// the dependent axis, the ratio applies to the `box-sizing` box, content taller than the ratio
// wins, and `min-`/`max-` sizes still bound the result. An explicit `align-self: stretch` keeps
// the stretch.
void GridLayout::apply_aspect_ratio(LayoutNode& item, float available_width, ContextInput& input) {
    using style_math::is_defined;
    using style_math::kUndefined;
    using style_math::PhysicalEdge;
    const ResolvedStyle& style = item.style;
    const float reference = available_width >= 0.0f ? available_width : kUndefined;
    const auto edges = [&](PhysicalEdge first, PhysicalEdge second) {
        return style_math::padding_value(style, first, reference) +
               style_math::padding_value(style, second, reference) +
               style_math::border_value(style, first) + style_math::border_value(style, second);
    };
    const float edges_row = edges(PhysicalEdge::Left, PhysicalEdge::Right);
    const float edges_column = edges(PhysicalEdge::Top, PhysicalEdge::Bottom);
    // The ratio relates the `box-sizing` boxes; `input` carries border boxes.
    const bool border_box = style.box_sizing == BoxSizing::BorderBox;
    const float outside_row = border_box ? 0.0f : edges_row;
    const float outside_column = border_box ? 0.0f : edges_column;
    const auto bounded = [&](float value, const Length& lower, const Length& upper, float outside) {
        const float most = style_math::resolve_length(upper, reference);
        const float least = style_math::resolve_length(lower, reference);
        if (is_defined(most)) {
            value = std::min(value, most + outside);
        }
        return is_defined(least) ? std::max(value, least + outside) : value;
    };
    const bool width_set = has_definite_size(item, style_math::Dimension::Width);
    if (has_definite_size(item, style_math::Dimension::Height)) {
        if (!width_set && input.known.height && style.justify_self != Align::Stretch) {
            const float width =
                (*input.known.height - outside_column) * style.aspect_ratio + outside_row;
            input.known.width = bounded(width, style.min_width, style.max_width, outside_row);
            input.avail.width = AvailableSpace::definite(*input.known.width);
        }
        return;
    }
    if (style.align_self == Align::Stretch) {
        return;
    }
    if (!width_set && available_width >= 0.0f) {
        input.known.width = bounded(available_width, style.min_width, style.max_width, outside_row);
        input.avail.width = AvailableSpace::definite(*input.known.width);
    }
    if (!input.known.width) {
        return; // a max-content measure: the width is what is being asked
    }
    const float ratio_height =
        (*input.known.width - outside_row) / style.aspect_ratio + outside_column;
    ContextInput measure = input;
    measure.mode = RunMode::ComputeSize;
    measure.known.height.reset();
    measure.avail.height = AvailableSpace::max_content();
    const float content_height = compute_child_layout(tree_, item, measure).size.height;
    input.known.height = bounded(std::max(ratio_height, content_height), style.min_height,
                                 style.max_height, outside_column);
    input.avail.height = AvailableSpace::definite(*input.known.height);
}

void GridLayout::remeasure_heights_at_column_widths() {
    if (!heights_measured_) {
        return;
    }
    for (Item& item : items_) {
        const bool ratio = item.node->style.aspect_ratio > 0.0f && item.height_auto;
        // A width that follows the column (`auto`, a percentage, `calc()` with one) is only known
        // now, and the content's height follows it (V-34). A length was measured at already.
        const bool length_width =
            !item.width_auto && style_math::is_defined(style_math::resolved_dimension(
                                    item.node->style, style_math::Dimension::Width,
                                    style_math::kUndefined, style_math::kUndefined));
        if (!ratio && (!item.height_auto || length_width)) {
            continue;
        }
        float cell_width = columns_.step * static_cast<float>(item.column_span - 1);
        for (int i = 0; i < item.column_span; ++i) {
            cell_width += columns_.base[static_cast<std::size_t>(item.column_start - 1 + i)];
        }
        const float inner = std::max(0.0f, cell_width - item.margin_left - item.margin_right);
        const float available = item.justify_self != GridAlign::Stretch && item.width_auto
                                    ? std::min(item.max_content_width, inner)
                                    : inner;
        // A text or empty leaf that fits keeps the lines of its max-content measure.
        if (!ratio && item.node->children.empty() && item.justify_self != GridAlign::Stretch &&
            item.width_auto && item.max_content_width <= inner) {
            continue;
        }
        item.max_content_height = layout_item(*item.node, available, -1.0f, false).size.height;
    }
}

} // namespace tessera::ui::layout::ctx::grid_detail
