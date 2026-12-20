// SPDX-License-Identifier: MIT
//
// Item measurement for the grid context (ADR-143 slice 5; a port of `grid_measure.cpp`). The
// max- and min-content contributions the track sizing reads, and the re-measure of an item's
// height at the width its column resolved to. Every measurement goes through the dispatcher, so a
// nested grid contributes its intrinsic size (delta D1).

#include "context/grid_internal.hpp"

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

void GridLayout::remeasure_heights_at_column_widths() {
    if (!heights_measured_) {
        return;
    }
    for (Item& item : items_) {
        if (item.justify_self != GridAlign::Stretch || !item.width_auto || !item.height_auto) {
            continue;
        }
        float cell_width = columns_.step * static_cast<float>(item.column_span - 1);
        for (int i = 0; i < item.column_span; ++i) {
            cell_width += columns_.base[static_cast<std::size_t>(item.column_start - 1 + i)];
        }
        const float inner = std::max(0.0f, cell_width - item.margin_left - item.margin_right);
        item.max_content_height = layout_item(*item.node, inner, -1.0f, false).size.height;
    }
}

} // namespace tessera::ui::layout::ctx::grid_detail
