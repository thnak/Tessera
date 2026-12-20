// SPDX-License-Identifier: MIT
//
// Table row sizing and positioning (docs/design/table-layout.md sections 3-5): row heights from the
// cells at their final column widths, `rowspan` distribution, a definite table height spread over
// the rows, captions, and the placement of every box through the dispatcher or, for the table's
// structural parts (groups, rows, columns), directly (ADR-143 slice 6, a port of table_layout.cpp).

#include "context/style_math.hpp"
#include "context/table_internal.hpp"
#include "tessera/ui/text/text_measure.hpp"
#include "tessera/ui/text/text_measure_cache.hpp"

#include <algorithm>
#include <cstddef>
#include <utility>
#include <vector>

namespace tessera::ui::layout::ctx::table_detail {

namespace {

using style_math::is_defined;
using style_math::is_undefined;
using style_math::kUndefined;

// Spreads `amount` over `values` in proportion to their size (equally when all are zero).
void spread(std::vector<float*>& values, float amount) {
    float total = 0.0f;
    for (const float* value : values) {
        total += *value;
    }
    for (float* value : values) {
        *value +=
            amount * (total > 0.0f ? *value / total : 1.0f / static_cast<float>(values.size()));
    }
}

} // namespace

ContextOutput TableLayout::layout_item(LayoutNode& item, float available_width,
                                       float available_height, bool fill) {
    ContextInput input;
    // The yoga table engine laid every cell and caption out fully even while the table itself was
    // only being measured (layout_cold with a box list), and the row baselines need those boxes.
    input.mode = RunMode::PerformLayout;
    const float reference_width = available_width >= 0.0f ? available_width : kUndefined;
    const float reference_height = available_height >= 0.0f ? available_height : kUndefined;
    if (available_width >= 0.0f) {
        input.parent_size.width = available_width;
    }
    if (available_height >= 0.0f) {
        input.parent_size.height = available_height;
    }
    // The table's cell rule is `fill`: an available dimension becomes the border box exactly, and
    // an authored point size on the unconstrained axis is a border-box size (the old engine set
    // `box-sizing: border-box` before its layout).
    const float definite_width =
        fill && item.style.width.is_points()
            ? item.style.width.value
            : style_math::resolved_dimension(item.style, style_math::Dimension::Width,
                                             reference_width, reference_width);
    if (available_width >= 0.0f) {
        input.known.width = available_width;
        input.avail.width = AvailableSpace::definite(available_width);
    } else if (is_defined(definite_width) && definite_width >= 0.0f) {
        input.known.width = definite_width;
        input.avail.width = AvailableSpace::definite(std::max(0.0f, definite_width));
    } else {
        const float max_width = style_math::resolved_max_dimension(
            item.style, style_math::Dimension::Width, reference_width, reference_width);
        if (is_defined(max_width)) {
            input.avail.width = AvailableSpace::definite(std::max(0.0f, max_width));
        } else {
            input.avail.width = AvailableSpace::max_content();
        }
    }
    const float definite_height =
        fill && item.style.height.is_points()
            ? item.style.height.value
            : style_math::resolved_dimension(item.style, style_math::Dimension::Height,
                                             reference_height, reference_width);
    if (available_height >= 0.0f) {
        input.known.height = available_height;
        input.avail.height = AvailableSpace::definite(available_height);
    } else if (is_defined(definite_height) && definite_height >= 0.0f) {
        input.known.height = definite_height;
        input.avail.height = AvailableSpace::definite(std::max(0.0f, definite_height));
    } else {
        const float max_height = style_math::resolved_max_dimension(
            item.style, style_math::Dimension::Height, reference_height, reference_width);
        if (is_defined(max_height)) {
            input.avail.height = AvailableSpace::definite(std::max(0.0f, max_height));
        } else {
            input.avail.height = AvailableSpace::max_content();
        }
    }
    return compute_child_layout(tree_, item, input);
}

namespace {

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

bool find_text_baseline(const LayoutNode& node, float origin_y, text::TextMeasureCache& cache,
                        float& out) {
    if (node.kind == ContextKind::Hidden) {
        return false;
    }
    if (!node.text.empty()) {
        text::TextConstraints constraints;
        constraints.max_width = std::max(0.0f, node.layout.size.width - node.layout.inset_left -
                                                   node.layout.inset_right);
        constraints.wrap = node.text_wrap && text::white_space_wraps(node.text_style.white_space);
        const text::TextMetrics metrics = cache.measure(node.text, node.text_style, constraints);
        out = origin_y + node.layout.inset_top + metrics.baseline;
        return true;
    }
    for (const LayoutNode* const child : node.children) {
        if (find_text_baseline(*child, origin_y + child->layout.position.y, cache, out)) {
            return true;
        }
    }
    return false;
}

} // namespace

float TableLayout::min_content_width(LayoutNode& item, float maximum_width, bool definite_width) {
    // A text leaf measured at zero available width reports its longest unbreakable run. A container
    // at zero width reports just its insets, so its min-content is how far its laid-out descendants
    // reach, capped by the max-content width (a fixed width stays what it is).
    if (!item.text.empty() && item.children.empty()) {
        return layout_item(item, 0.0f, -1.0f, false).size.width;
    }
    if (item.children.empty() || definite_width) {
        return maximum_width;
    }
    const ContextOutput narrow = layout_item(item, 0.0f, -1.0f, false);
    Reach reach;
    measure_reach(item, 0.0f, reach);
    const float right_inset =
        reach.first_x == kInfinity ? 0.0f : std::max(0.0f, narrow.size.width - reach.first_x);
    return std::min(reach.maximum + right_inset, maximum_width);
}

float TableLayout::cell_baseline(const LayoutNode& cell) {
    text::TextMeasureCache* const cache = tree_.text_cache();
    if (cache == nullptr) {
        return -1.0f;
    }
    float baseline = -1.0f;
    return find_text_baseline(cell, 0.0f, *cache, baseline) ? baseline : -1.0f;
}

float TableLayout::row_chrome() const {
    if (rows_.empty()) {
        return 0.0f;
    }
    if (!collapse_) {
        return (static_cast<float>(rows_.size()) + 1.0f) * spacing_y_;
    }
    float overlap = 0.0f;
    for (const float shared : row_overlap_) {
        overlap += shared;
    }
    return -overlap;
}

float TableLayout::row_span_gap(int first, int span) const {
    if (!collapse_) {
        return static_cast<float>(span - 1) * spacing_y_;
    }
    float gap = 0.0f;
    for (int i = 1; i < span; ++i) {
        gap -= row_overlap_[static_cast<std::size_t>(first + i)];
    }
    return gap;
}

// The row analogue of `compute_overlaps`: the narrower of two facing top/bottom borders is shared.
void TableLayout::compute_row_overlaps() {
    const std::size_t count = rows_.size();
    row_overlap_.assign(count + 1, 0.0f);
    if (!collapse_ || count == 0) {
        return;
    }
    std::vector<float> top_edge(count, 0.0f);
    std::vector<float> bottom_edge(count, 0.0f);
    for (const Cell& cell : cells_) {
        const auto first = static_cast<std::size_t>(cell.row);
        const auto last = first + static_cast<std::size_t>(cell.row_span) - 1;
        top_edge[first] = std::max(top_edge[first], cell.border[1]);
        bottom_edge[last] = std::max(bottom_edge[last], cell.border[3]);
    }
    row_overlap_[0] = std::min(table_border_[1], top_edge[0]);
    row_overlap_[count] = std::min(table_border_[3], bottom_edge[count - 1]);
    for (std::size_t r = 1; r < count; ++r) {
        row_overlap_[r] = std::min(bottom_edge[r - 1], top_edge[r]);
    }
}

// CSS 2.1 17.5.3: the baseline-aligned cells of a row share one baseline, the lowest of their
// first baselines; every cell moves down by the gap to it, which also grows the row.
void TableLayout::align_baselines() {
    for (Row& row : rows_) {
        row.baseline = 0.0f;
    }
    for (const Cell& cell : cells_) {
        if (cell.baseline >= 0.0f) {
            Row& row = rows_[static_cast<std::size_t>(cell.row)];
            row.baseline = std::max(row.baseline, cell.baseline);
        }
    }
    for (Cell& cell : cells_) {
        cell.baseline_shift =
            cell.baseline >= 0.0f
                ? rows_[static_cast<std::size_t>(cell.row)].baseline - cell.baseline
                : 0.0f;
    }
}

void TableLayout::size_rows(const ContentBox& content) {
    compute_row_overlaps();
    for (Cell& cell : cells_) {
        const float width = span_width(cell.column, cell.column_span);
        const ContextOutput natural =
            layout_item(*cell.node, width - cell.push[0] - cell.push[2], -1.0f, true);
        cell.height = natural.size.height + cell.push[1] + cell.push[3];
        // A spanning cell keeps the top alignment: its baseline would belong to the first row only.
        cell.baseline =
            cell.row_span == 1 && (cell.node->table_flags & table_flags::kCellBaseline) != 0
                ? cell_baseline(*cell.node) + cell.push[1]
                : -1.0f;
    }
    for (Row& row : rows_) {
        row.height = row.specified_height;
    }
    align_baselines();
    for (const Cell& cell : cells_) {
        if (cell.row_span == 1) {
            Row& row = rows_[static_cast<std::size_t>(cell.row)];
            row.height = std::max(row.height, cell.height + cell.baseline_shift);
        }
    }
    std::vector<int> spanning;
    for (std::size_t i = 0; i < cells_.size(); ++i) {
        if (cells_[i].row_span > 1) {
            spanning.push_back(static_cast<int>(i));
        }
    }
    std::stable_sort(spanning.begin(), spanning.end(), [this](int lhs, int rhs) {
        return cells_[static_cast<std::size_t>(lhs)].row_span <
               cells_[static_cast<std::size_t>(rhs)].row_span;
    });
    for (const int index : spanning) {
        const Cell& cell = cells_[static_cast<std::size_t>(index)];
        std::vector<float*> heights;
        float have = row_span_gap(cell.row, cell.row_span);
        for (int i = 0; i < cell.row_span; ++i) {
            float& height = rows_[static_cast<std::size_t>(cell.row + i)].height;
            heights.push_back(&height);
            have += height;
        }
        if (cell.height > have) {
            spread(heights, cell.height - have);
        }
    }
    for (Caption& caption : captions_) {
        caption.height =
            layout_item(*caption.node, table_width_ + inset_[0] + inset_[2], -1.0f, true)
                .size.height;
    }
    if (content.height_definite && !rows_.empty()) {
        float captions = 0.0f;
        for (const Caption& caption : captions_) {
            captions += caption.height;
        }
        float total = row_chrome() + captions;
        std::vector<float*> heights;
        for (Row& row : rows_) {
            heights.push_back(&row.height);
            total += row.height;
        }
        const float wanted = content.height + (content.height_excludes_captions ? captions : 0.0f);
        if (wanted > total) {
            spread(heights, wanted - total);
        }
    }
}

void TableLayout::run(const ContentBox& content) {
    measure_cells();
    size_columns(content);
    size_rows(content);
    compute_row_geometry();
    if (mode_ == RunMode::PerformLayout) {
        position();
    }
}

} // namespace tessera::ui::layout::ctx::table_detail
