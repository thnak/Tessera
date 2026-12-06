// SPDX-License-Identifier: MIT
//
// Table row sizing and positioning (docs/design/table-layout.md sections 3-5): row heights from the
// cells at their final column widths, `rowspan` distribution, a definite table height spread over
// the rows, captions, and the emission of every box in content-box coordinates.

#include "layout_measure.hpp"
#include "table_engine.hpp"

#include <algorithm>
#include <cstddef>
#include <utility>
#include <vector>

namespace tessera::ui::layout::detail {
namespace {

void append_shifted(std::vector<LayoutBox>& out, std::vector<LayoutBox>& local, float x, float y) {
    for (LayoutBox& box : local) {
        box.bounds.x += x;
        box.bounds.y += y;
        out.push_back(std::move(box));
    }
}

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

float TableEngine::row_chrome() const {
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

float TableEngine::row_span_gap(int first, int span) const {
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
void TableEngine::compute_row_overlaps() {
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
void TableEngine::align_baselines() {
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

void TableEngine::size_rows(const GridContentBox& content) {
    compute_row_overlaps();
    for (Cell& cell : cells_) {
        const float width = span_width(cell.column, cell.column_span);
        const GridItemLayout natural = layouter_.layout(
            *cell.input, width - cell.push[0] - cell.push[2], -1.0f, nullptr, /*fill=*/true);
        cell.height = natural.height + cell.push[1] + cell.push[3];
        // A spanning cell keeps the top alignment: its baseline would belong to the first row only.
        cell.baseline = cell.row_span == 1 && natural.baseline >= 0.0f
                            ? natural.baseline + cell.push[1]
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
        caption.height = layouter_
                             .layout(*caption.input, table_width_ + inset_[0] + inset_[2], -1.0f,
                                     nullptr, /*fill=*/true)
                             .height;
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

void TableEngine::position() {
    const auto count = static_cast<std::size_t>(column_count_);
    float cursor = collapse_ ? -column_overlap_[0] : spacing_x_;
    for (std::size_t c = 0; c < count; ++c) {
        columns_[c].x = cursor;
        cursor += columns_[c].width + (collapse_ ? -column_overlap_[c + 1] : spacing_x_);
    }
    content_width_ = count == 0 ? table_width_ : std::max(table_width_, cursor);
    const float width = content_width_;
    const float wrapper_width = width + inset_[0] + inset_[2];
    caption_top_ = 0.0f;
    caption_bottom_ = 0.0f;
    const auto mirror = [this, width](float x, float w) { return rtl_ ? width - x - w : x; };

    boxes_.clear();
    float y = 0.0f;
    for (const Caption& caption : captions_) {
        if (caption.bottom) {
            continue;
        }
        // A caption is a child of the wrapper box, outside the table box's border and padding, so
        // it is as wide as the border box and starts above the content origin by the top inset.
        std::vector<LayoutBox> local;
        (void)layouter_.layout(*caption.input, wrapper_width, caption.height, &local,
                               /*fill=*/true);
        append_shifted(boxes_, local, -inset_[0], y - inset_[1]);
        y += caption.height;
        caption_top_ += caption.height;
    }
    float row_cursor = y + (rows_.empty() ? 0.0f : (collapse_ ? -row_overlap_[0] : spacing_y_));
    for (std::size_t r = 0; r < rows_.size(); ++r) {
        rows_[r].y = row_cursor;
        row_cursor += rows_[r].height + (collapse_ ? -row_overlap_[r + 1] : spacing_y_);
    }
    y = rows_.empty() ? y : std::max(y, row_cursor);
    for (const Caption& caption : captions_) {
        if (!caption.bottom) {
            continue;
        }
        std::vector<LayoutBox> local;
        (void)layouter_.layout(*caption.input, wrapper_width, caption.height, &local,
                               /*fill=*/true);
        append_shifted(boxes_, local, -inset_[0], y + inset_[3]);
        y += caption.height;
        caption_bottom_ += caption.height;
    }
    content_height_ = y;

    for (const Group& group : groups_) {
        if (group.input == nullptr || group.row_count == 0) {
            continue;
        }
        const Row& first = rows_[static_cast<std::size_t>(group.first_row)];
        const Row& last = rows_[static_cast<std::size_t>(group.first_row + group.row_count - 1)];
        boxes_.push_back(LayoutBox{group.input->id,
                                   rhi::Rect{0.0f, first.y, width, last.y + last.height - first.y},
                                   LayoutInsets{}});
    }
    for (const Row& row : rows_) {
        if (row.input != nullptr) {
            boxes_.push_back(LayoutBox{row.input->id, rhi::Rect{0.0f, row.y, width, row.height},
                                       LayoutInsets{}});
        }
    }
    for (const Cell& cell : cells_) {
        const float cell_width = span_width(cell.column, cell.column_span);
        const Row& first = rows_[static_cast<std::size_t>(cell.row)];
        float cell_height = row_span_gap(cell.row, cell.row_span);
        for (int i = 0; i < cell.row_span; ++i) {
            cell_height += rows_[static_cast<std::size_t>(cell.row + i)].height;
        }
        std::vector<LayoutBox> local;
        (void)layouter_.layout(*cell.input, cell_width - cell.push[0] - cell.push[2],
                               cell_height - cell.push[1] - cell.push[3], &local, /*fill=*/true);
        // The cell box keeps its slot; its content moves down so the row's baselines line up.
        for (std::size_t i = 1; i < local.size() && cell.baseline_shift > 0.0f; ++i) {
            local[i].bounds.y += cell.baseline_shift;
        }
        append_shifted(boxes_, local,
                       mirror(columns_[static_cast<std::size_t>(cell.column)].x, cell_width) +
                           cell.push[0],
                       first.y + cell.push[1]);
    }
    // `display: none` takes no space: zero boxes at the origin keep every node id answered, as the
    // flex and grid paths do. `col` and `colgroup` do the same, except in the collapse model, where
    // they get the column's box so paint can resolve their borders.
    for (const Hidden& hidden : hidden_) {
        if (hidden.structural && collapse_ && !rows_.empty()) {
            emit_structural(hidden, width);
            continue;
        }
        LayoutResult zero;
        emit_zero_boxes(*hidden.input, 0.0f, 0.0f, zero);
        for (LayoutBox& box : zero.boxes) {
            boxes_.push_back(std::move(box));
        }
    }
}

namespace {
constexpr int kMaxSpan = 1000; // the model's cap on a span
} // namespace

// A column's box spans the grid from the first row to the last, a column group's its columns.
void TableEngine::emit_structural(const Hidden& hidden, float width) {
    const Row& first = rows_.front();
    const float top = first.y;
    const float height = rows_.back().y + rows_.back().height - top;
    const auto count = static_cast<int>(columns_.size());
    const auto span_box = [&](const LayoutInput& input, int from, int span) {
        float left = width;
        float right = 0.0f;
        for (int c = from; c < std::min(count, from + span); ++c) {
            const Column& column = columns_[static_cast<std::size_t>(c)];
            left = std::min(left, rtl_ ? width - column.x - column.width : column.x);
            right = std::max(right, rtl_ ? width - column.x : column.x + column.width);
        }
        const rhi::Rect bounds = right > left ? rhi::Rect{left, top, right - left, height}
                                              : rhi::Rect{0.0f, 0.0f, 0.0f, 0.0f};
        boxes_.push_back(LayoutBox{input.id, bounds, LayoutInsets{}});
        return bounds;
    };
    const auto spanned = [](const LayoutInput& input) {
        return std::clamp<int>(input.col_span(), 1, kMaxSpan);
    };
    if (classify(*hidden.input) == Kind::Column) {
        span_box(*hidden.input, hidden.first_column, spanned(*hidden.input));
        return;
    }
    int held = 0;
    for (const LayoutInput& child : hidden.input->children) {
        held += classify(child) == Kind::Column ? spanned(child) : 0;
    }
    span_box(*hidden.input, hidden.first_column, held > 0 ? held : spanned(*hidden.input));
    int next = hidden.first_column;
    for (const LayoutInput& child : hidden.input->children) {
        if (classify(child) == Kind::Column) {
            span_box(child, next, spanned(child));
            next += spanned(child);
        } else {
            LayoutResult zero;
            emit_zero_boxes(child, 0.0f, 0.0f, zero);
            for (LayoutBox& box : zero.boxes) {
                boxes_.push_back(std::move(box));
            }
        }
    }
}

void TableEngine::run(const GridContentBox& content) {
    measure_cells();
    size_columns(content);
    size_rows(content);
    position();
}

void TableEngine::emit_boxes(float origin_x, float origin_y, std::vector<LayoutBox>& boxes) const {
    for (const LayoutBox& source : boxes_) {
        LayoutBox box = source;
        box.bounds.x += origin_x;
        box.bounds.y += origin_y;
        boxes.push_back(std::move(box));
    }
}

} // namespace tessera::ui::layout::detail
