// SPDX-License-Identifier: MIT
//
// The grid lanes context (ADR-143 section 7, slice 9): the fourth formatting context. The lane
// axis is `grid-template-columns`; its track sizing is `GridLayout::size_axis`, shared with the
// grid context. Each item is measured once with a known width equal to its lane and placed in the
// lane whose end is smallest (ties: the earliest), in `order` then source order. The container's
// block size is the tallest lane end: there is no row axis, no settle loop and no second layout
// pass. Item spanning, subgrid and dense packing are out of scope; a `grid-column: span n` above
// one is placed as a single lane (the style layer has no layout-time diagnostic channel).

#include "context/flex_internal.hpp"
#include "context/grid_internal.hpp"
#include "context/grid_lanes_context.hpp"
#include "context/style_math.hpp"

#include <algorithm>
#include <cstddef>
#include <vector>

namespace tessera::ui::layout::ctx::grid_detail {

namespace {

// The offset of an item inside its lane from the lane's visual start edge. Vertical alignment is
// always the lane top (masonry stacks), so only the inline axis needs this.
float justify_offset(GridAlign align, float space, float item_size, bool rtl) {
    const float free = std::max(0.0f, space - item_size);
    switch (align) {
    case GridAlign::Start:
        return rtl ? free : 0.0f;
    case GridAlign::End:
        return rtl ? 0.0f : free;
    case GridAlign::Center:
        return free / 2.0f;
    case GridAlign::Left:
        return 0.0f;
    case GridAlign::Right:
        return free;
    case GridAlign::Stretch:
        return 0.0f;
    }
    return 0.0f;
}

} // namespace

void GridLayout::run_lanes(const ContentBox& content) {
    columns_.gap = resolve_gap(node_.style.column_gap, content.width);
    expand_auto_repeat(columns_, content.width, content.width_definite);
    columns_.explicit_count = static_cast<int>(columns_.explicit_tracks.size());
    columns_.count = std::max(columns_.explicit_count, 1);
    columns_.needs_content = tracks_need_content(columns_.explicit_tracks);
    // Lane widths come from the track list alone (no item contributions), so the one measure per
    // item can happen after the widths are known.
    size_axis(columns_, content.width, content.width_definite, true, GridContentAlign::Start,
              /*use_item_contributions=*/false);

    const float row_gap =
        resolve_gap(node_.style.row_gap, content.height_definite ? content.height : 0.0f);

    // Measures every item once at its lane's width and places it in the shortest lane, writing the
    // size and the outer-box top into the item. The caller re-runs it only when an auto-fit
    // collapse changes the lane count.
    std::vector<float> lane_end;
    const auto place = [&](std::vector<float>& ends) {
        std::vector<Item*> ordered;
        ordered.reserve(items_.size());
        for (Item& item : items_) {
            ordered.push_back(&item);
        }
        // `order`, then source order: the constructor pushed the items in pre-order, and the sort
        // is stable, so ties keep it.
        std::stable_sort(ordered.begin(), ordered.end(), [](const Item* a, const Item* b) {
            return a->node->style.order < b->node->style.order;
        });
        ends.assign(static_cast<std::size_t>(std::max(columns_.count, 1)), 0.0f);
        for (Item* item : ordered) {
            std::size_t lane = 0;
            for (std::size_t candidate = 1; candidate < ends.size(); ++candidate) {
                if (ends[candidate] < ends[lane]) {
                    lane = candidate;
                }
            }
            item->column_start = static_cast<int>(lane) + 1;
            item->column_span = 1;
            const float lane_width = columns_.base[lane];
            const float inner_width =
                std::max(0.0f, lane_width - item->margin_left - item->margin_right);
            const ContextOutput placed =
                layout_item(*item->node, inner_width, -1.0f, mode_ == RunMode::PerformLayout);
            item->width = placed.size.width;
            item->height = placed.size.height;
            item->y = ends[lane];
            ends[lane] += item->margin_top + placed.size.height + item->margin_bottom + row_gap;
        }
    };
    place(lane_end);

    // `repeat(auto-fit, ...)` collapses the repetitions no item occupies. Auto-placement fills the
    // lanes as a prefix, so the unused repetitions are the trailing ones; the lane axis is then
    // sized again for the smaller count (the only second pass, and only for auto-fit).
    if (columns_.collapse_empty && columns_.repeat_count > 0) {
        int used = 0;
        for (const Item& item : items_) {
            used = std::max(used, item.column_start);
        }
        const int keep = std::max({used, static_cast<int>(columns_.repeat_first), 1});
        if (keep < columns_.count) {
            columns_.count = keep;
            const auto keep_count = static_cast<std::size_t>(keep);
            if (columns_.explicit_tracks.size() > keep_count) {
                columns_.explicit_tracks.resize(keep_count);
            }
            size_axis(columns_, content.width, content.width_definite, true,
                      GridContentAlign::Start, /*use_item_contributions=*/false);
            place(lane_end);
        }
    }

    float tallest = 0.0f;
    for (const float end : lane_end) {
        tallest = std::max(tallest, end);
    }
    content_height_ = items_.empty() ? 0.0f : std::max(0.0f, tallest - row_gap);
    content_width_ = columns_.total;

    const float mirror_width = content.width_definite ? content.width : columns_.total;
    const float origin_x = node_.layout.inset_left;
    const float origin_y = node_.layout.inset_top;
    for (Item& item : items_) {
        const auto lane = static_cast<std::size_t>(item.column_start - 1);
        float lane_x = columns_.offsets[lane];
        if (rtl_) {
            lane_x = mirror_width - lane_x - columns_.base[lane];
        }
        const float inner_width =
            std::max(0.0f, columns_.base[lane] - item.margin_left - item.margin_right);
        item.x = lane_x + item.margin_left +
                 justify_offset(item.justify_self, inner_width, item.width, rtl_);
        if (mode_ == RunMode::PerformLayout) {
            item.node->layout.position =
                Point{origin_x + item.x, origin_y + item.y + item.margin_top};
        }
    }
}

ContextOutput compute_grid_lanes(LayoutTree& tree, LayoutNode& node, const ContextInput& input) {
    using namespace style_math;
    const float owner_width = input.parent_size.width.value_or(kUndefined);
    const float owner_height = input.parent_size.height.value_or(kUndefined);
    resolve_style_edges(node, owner_width);
    const float margin_row = margin_for_axis(node.style, FlexDirection::Row, owner_width);
    const float margin_column = margin_for_axis(node.style, FlexDirection::Column, owner_width);

    float available_width = kUndefined;
    flex_detail::SizingMode width_mode = flex_detail::SizingMode::MaxContent;
    if (input.known.width.has_value()) {
        available_width = *input.known.width + margin_row;
        width_mode = flex_detail::SizingMode::StretchFit;
    } else if (input.avail.width.kind == AvailableSpace::Kind::Definite) {
        available_width = input.avail.width.value;
        width_mode = flex_detail::SizingMode::FitContent;
    }
    float available_height = kUndefined;
    flex_detail::SizingMode height_mode = flex_detail::SizingMode::MaxContent;
    if (input.known.height.has_value()) {
        available_height = *input.known.height + margin_column;
        height_mode = flex_detail::SizingMode::StretchFit;
    } else if (input.avail.height.kind == AvailableSpace::Kind::Definite) {
        available_height = input.avail.height.value;
        height_mode = flex_detail::SizingMode::FitContent;
    }

    const float padding_border_row =
        padding_border_for_dimension(node.style, Dimension::Width, owner_width);
    const float padding_border_column =
        padding_border_for_dimension(node.style, Dimension::Height, owner_width);
    const float inner_width =
        is_defined(available_width)
            ? std::max(0.0f, available_width - margin_row - padding_border_row)
            : kUndefined;
    const float inner_height =
        is_defined(available_height)
            ? std::max(0.0f, available_height - margin_column - padding_border_column)
            : kUndefined;

    ContentBox content;
    content.width_definite = width_mode == flex_detail::SizingMode::StretchFit;
    content.width = content.width_definite ? inner_width : 0.0f;
    content.height_definite = height_mode == flex_detail::SizingMode::StretchFit;
    content.height = content.height_definite ? inner_height : 0.0f;
    if (width_mode == flex_detail::SizingMode::FitContent) {
        content.max_width = std::max(0.0f, inner_width);
    }

    GridLayout layout(tree, node, input.mode);
    layout.run_lanes(content);

    // Same border-box rule as the grid context (measureNodeWithMeasureFunc): an exact axis keeps
    // the available size, a fit-content or max-content axis takes the measured content plus the
    // padding and border, then the style's min/max bounds apply.
    float width = kUndefined;
    if (width_mode == flex_detail::SizingMode::StretchFit) {
        width = bound_axis(node.style, FlexDirection::Row, available_width - margin_row,
                           owner_width, owner_width);
    } else {
        float measured = layout.content_width();
        if (width_mode == flex_detail::SizingMode::FitContent) {
            measured = std::min(measured, content.max_width);
        }
        width = bound_axis(node.style, FlexDirection::Row, measured + padding_border_row,
                           owner_width, owner_width);
    }
    float height = kUndefined;
    if (height_mode == flex_detail::SizingMode::StretchFit) {
        height = bound_axis(node.style, FlexDirection::Column, available_height - margin_column,
                            owner_height, owner_width);
    } else {
        float measured = layout.content_height();
        if (height_mode == flex_detail::SizingMode::FitContent) {
            measured = std::min(measured, std::max(0.0f, inner_height));
        }
        height = bound_axis(node.style, FlexDirection::Column, measured + padding_border_column,
                            owner_height, owner_width);
    }

    ContextOutput out;
    out.size = Size{width, height};
    out.content_size = Size{layout.content_width(), layout.content_height()};
    return out;
}

} // namespace tessera::ui::layout::ctx::grid_detail

namespace tessera::ui::layout::ctx {

ContextOutput compute_grid_lanes(LayoutTree& tree, LayoutNode& node, const ContextInput& input) {
    return grid_detail::compute_grid_lanes(tree, node, input);
}

} // namespace tessera::ui::layout::ctx
