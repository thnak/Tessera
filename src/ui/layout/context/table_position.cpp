// SPDX-License-Identifier: MIT
//
// Table positioning (ADR-143 slice 6, a port of table_layout.cpp's position pass): the caption and
// row stack in engine coordinates, the placement of every direct box (groups, rows, structural
// columns) and of every dispatched cell, and the helpers that convert an engine-coordinate box to
// the node's real parent.

#include "context/table_internal.hpp"

#include <algorithm>
#include <cstddef>

namespace tessera::ui::layout::ctx::table_detail {

Point TableLayout::parent_box_origin(const LayoutNode& node) const {
    Point origin{};
    for (const LayoutNode* parent = node.parent; parent != nullptr && parent != &node_;
         parent = parent->parent) {
        origin.x += parent->layout.position.x;
        origin.y += parent->layout.position.y;
    }
    return origin;
}

void TableLayout::place_node(LayoutNode& node, float engine_x, float engine_y, float width,
                             float height) {
    const Point parent = parent_box_origin(node);
    node.layout.position = Point{engine_x + inset_[0] - parent.x, engine_y + inset_[1] - parent.y};
    node.layout.size = Size{width, height};
    node.layout.content_size = node.layout.size;
    node.layout.first_baseline.reset();
    node.layout.inset_left = 0.0f;
    node.layout.inset_top = 0.0f;
    node.layout.inset_right = 0.0f;
    node.layout.inset_bottom = 0.0f;
    clear_flags(node);
}

void TableLayout::zero_at_content_origin(LayoutNode& node) {
    place_node(node, 0.0f, 0.0f, 0.0f, 0.0f);
}

namespace {

struct ColumnBox {
    float left = 0.0f;
    float right = 0.0f;
    bool valid = false;
};

} // namespace

// A column's box spans the grid from the first row to the last, a column group's its columns.
void TableLayout::emit_structural(const Structural& structural) {
    if (rows_.empty()) {
        zero_at_content_origin(*structural.node);
        return;
    }
    const float width = content_width_;
    const float top = rows_.front().y;
    const float height = rows_.back().y + rows_.back().height - top;
    const auto box_of = [this, width](int from, int span) {
        ColumnBox box;
        box.left = width;
        box.right = 0.0f;
        const auto count = static_cast<int>(columns_.size());
        for (int c = from; c < std::min(count, from + span); ++c) {
            const Column& column = columns_[static_cast<std::size_t>(c)];
            box.left = std::min(box.left, rtl_ ? width - column.x - column.width : column.x);
            box.right = std::max(box.right, rtl_ ? width - column.x : column.x + column.width);
        }
        box.valid = box.right > box.left;
        return box;
    };
    const auto place_span = [&](LayoutNode& node, int from, int span) {
        const ColumnBox box = box_of(from, span);
        place_node(node, box.valid ? box.left : 0.0f, box.valid ? top : 0.0f,
                   box.valid ? box.right - box.left : 0.0f, box.valid ? height : 0.0f);
    };
    const auto clamp_span = [](std::uint32_t span) {
        return std::clamp<int>(static_cast<int>(span), 1, kMaxSpan);
    };
    if (!structural.group) {
        place_span(*structural.node, structural.first_column,
                   clamp_span(structural.node->col_span));
        return;
    }
    int held = 0;
    for (LayoutNode* const child : structural.node->children) {
        held += part_of(*child) == TablePart::Column ? clamp_span(child->col_span) : 0;
    }
    place_span(*structural.node, structural.first_column,
               held > 0 ? held : clamp_span(structural.node->col_span));
    int next = structural.first_column;
    for (LayoutNode* const child : structural.node->children) {
        if (part_of(*child) != TablePart::Column) {
            zero_at_content_origin(*child);
            continue;
        }
        place_span(*child, next, clamp_span(child->col_span));
        next += clamp_span(child->col_span);
    }
}

// Row and caption stacking, needed by a measure pass too (the container's content height is the
// rows plus the captions) and reused by the position pass. Engine content coordinates.
void TableLayout::compute_row_geometry() {
    // The content width the columns add up to (the cursor includes the spacing/overlap ends).
    const auto count = static_cast<std::size_t>(column_count_);
    float cursor = collapse_ ? -column_overlap_[0] : spacing_x_;
    for (std::size_t c = 0; c < count; ++c) {
        cursor += columns_[c].width + (collapse_ ? -column_overlap_[c + 1] : spacing_x_);
    }
    content_width_ = count == 0 ? table_width_ : std::max(table_width_, cursor);

    caption_top_ = 0.0f;
    caption_bottom_ = 0.0f;
    for (const Caption& caption : captions_) {
        if (caption.bottom) {
            caption_bottom_ += caption.height;
        } else {
            caption_top_ += caption.height;
        }
    }
    float row_cursor =
        caption_top_ + (rows_.empty() ? 0.0f : (collapse_ ? -row_overlap_[0] : spacing_y_));
    for (std::size_t r = 0; r < rows_.size(); ++r) {
        rows_[r].y = row_cursor;
        row_cursor += rows_[r].height + (collapse_ ? -row_overlap_[r + 1] : spacing_y_);
    }
    rows_end_ = rows_.empty() ? caption_top_ : std::max(caption_top_, row_cursor);
    content_height_ = rows_end_ + caption_bottom_;
}

void TableLayout::position() {
    const auto count = static_cast<std::size_t>(column_count_);
    float cursor = collapse_ ? -column_overlap_[0] : spacing_x_;
    for (std::size_t c = 0; c < count; ++c) {
        columns_[c].x = cursor;
        cursor += columns_[c].width + (collapse_ ? -column_overlap_[c + 1] : spacing_x_);
    }
    const float width = content_width_;
    const float wrapper_width = width + inset_[0] + inset_[2];
    const float rows_end = rows_end_;

    // Groups and rows hold no content of their own; their boxes are the slots the model computed.
    for (const Group& group : groups_) {
        if (group.node == nullptr || group.row_count == 0) {
            continue;
        }
        const Row& first = rows_[static_cast<std::size_t>(group.first_row)];
        const Row& last = rows_[static_cast<std::size_t>(group.first_row + group.row_count - 1)];
        place_node(*group.node, 0.0f, first.y, width, last.y + last.height - first.y);
    }
    for (const Row& row : rows_) {
        if (row.node != nullptr) {
            place_node(*row.node, 0.0f, row.y, width, row.height);
        }
    }
    // Top captions, then bottom captions. A caption is a child of the wrapper box, outside the
    // table box's border and padding: a top caption starts at the table's border-box top, a bottom
    // one below the table box's bottom edge.
    float caption_y = 0.0f;
    for (const Caption& caption : captions_) {
        if (caption.bottom) {
            continue;
        }
        (void)layout_item(*caption.node, wrapper_width, caption.height, true);
        caption.node->layout.position = Point{0.0f, caption_y};
        caption_y += caption.height;
    }
    float bottom_y = rows_end;
    for (const Caption& caption : captions_) {
        if (!caption.bottom) {
            continue;
        }
        (void)layout_item(*caption.node, wrapper_width, caption.height, true);
        caption.node->layout.position = Point{0.0f, inset_[1] + bottom_y + inset_[3]};
        bottom_y += caption.height;
    }
    content_height_ = bottom_y;

    for (const Cell& cell : cells_) {
        const float cell_width = span_width(cell.column, cell.column_span);
        const Row& first = rows_[static_cast<std::size_t>(cell.row)];
        float cell_height = row_span_gap(cell.row, cell.row_span);
        for (int i = 0; i < cell.row_span; ++i) {
            cell_height += rows_[static_cast<std::size_t>(cell.row + i)].height;
        }
        (void)layout_item(*cell.node, cell_width - cell.push[0] - cell.push[2],
                          cell_height - cell.push[1] - cell.push[3], true);
        // The cell box keeps its slot; its content moves down so the row's baselines line up.
        if (cell.baseline_shift > 0.0f) {
            for (LayoutNode* const child : cell.node->children) {
                child->layout.position.y += cell.baseline_shift;
            }
        }
        const float engine_x =
            (rtl_ ? width - columns_[static_cast<std::size_t>(cell.column)].x - cell_width
                  : columns_[static_cast<std::size_t>(cell.column)].x) +
            cell.push[0];
        const Point parent = parent_box_origin(*cell.node);
        cell.node->layout.position =
            Point{engine_x + inset_[0] - parent.x, first.y + cell.push[1] + inset_[1] - parent.y};
    }
    // `col`/`colgroup`: zero boxes outside the collapse model, the column's box inside it.
    for (const Structural& structural : structural_) {
        if (collapse_) {
            emit_structural(structural);
        } else {
            zero_at_content_origin(*structural.node);
        }
    }
    // `display: none` takes no space: zero boxes at the content origin, as the flex and grid paths
    // do, so every node id stays answered.
    for (LayoutNode* const hidden : hidden_) {
        ContextInput input;
        input.mode = RunMode::PerformLayout;
        (void)compute_child_layout(tree_, *hidden, input);
        zero_at_content_origin(*hidden);
    }

    // The box walk's order (ADR-143 slice 7, table-layout.md section 5): the order the Yoga table
    // engine emitted, captions, groups, rows, cells, then structural columns and hidden subtrees.
    // Recorded on the table node's scratch list so `collect_boxes` need not guess it.
    node_.items.clear();
    for (const Caption& caption : captions_) {
        if (!caption.bottom && caption.node != nullptr) {
            node_.items.push_back(caption.node);
        }
    }
    for (const Caption& caption : captions_) {
        if (caption.bottom && caption.node != nullptr) {
            node_.items.push_back(caption.node);
        }
    }
    for (const Group& group : groups_) {
        if (group.node != nullptr) {
            node_.items.push_back(group.node);
        }
    }
    for (const Row& row : rows_) {
        if (row.node != nullptr) {
            node_.items.push_back(row.node);
        }
    }
    for (const Cell& cell : cells_) {
        if (cell.node != nullptr) {
            node_.items.push_back(cell.node);
        }
    }
    for (const Structural& structural : structural_) {
        if (structural.node == nullptr) {
            continue;
        }
        node_.items.push_back(structural.node);
        if (structural.group) {
            // A column group's own box is followed by its columns' (and any non-column child's
            // zero) boxes, as `emit_structural` places them.
            for (LayoutNode* const child : structural.node->children) {
                node_.items.push_back(child);
            }
        }
    }
    for (LayoutNode* const hidden : hidden_) {
        if (hidden != nullptr) {
            node_.items.push_back(hidden);
        }
    }
}

} // namespace tessera::ui::layout::ctx::table_detail
