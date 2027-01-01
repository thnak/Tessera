// SPDX-License-Identifier: MIT
//
// Table structure (docs/design/table-layout.md section 2): the display classification, the
// row/group/column/caption model with anonymous boxes, the header/footer reordering and the
// `colspan`/`rowspan` placement into the cell grid (ADR-143 slice 6, a port of table_model.cpp).

#include "context/style_math.hpp"
#include "context/table_internal.hpp"

#include <algorithm>
#include <cstddef>
#include <numeric>
#include <vector>

namespace tessera::ui::layout::ctx::table_detail {

namespace {

using style_math::border_value;
using style_math::PhysicalEdge;

float edge_border(const ResolvedStyle& style, int side) {
    return border_value(style, static_cast<PhysicalEdge>(side));
}

} // namespace

TableLayout::TableLayout(LayoutTree& tree, LayoutNode& node, RunMode mode, float containing_width)
    : tree_(tree),
      node_(node),
      mode_(mode),
      containing_width_(containing_width) {
    read_style();
    build_model();
}

TablePart TableLayout::part_of(const LayoutNode& node) noexcept {
    return node.table_part;
}

bool TableLayout::is_hidden(const LayoutNode& node) noexcept {
    return node.kind == ContextKind::Hidden;
}

void TableLayout::clear_flags(LayoutNode& node) noexcept {
    node.dirty = false;
    node.child_dirty = false;
    node.style_changed = false;
}

void TableLayout::read_style() {
    const ResolvedStyle& style = node_.style;
    collapse_ = (node_.table_flags & table_flags::kCollapse) != 0;
    fixed_layout_ = (node_.table_flags & table_flags::kFixedLayout) != 0;
    rtl_ = style.direction == Direction::Rtl;
    style_math::resolve_style_edges(node_, containing_width_);
    for (int side = 0; side < 4; ++side) {
        inset_[side] = node_.resolved_padding[side] + node_.resolved_border[side];
    }
    if (!collapse_) {
        // `border-spacing` (the style resolver stores it in the table's unused gap slots):
        // horizontal first, then vertical.
        if (style.column_gap.is_points()) {
            spacing_x_ = std::max(0.0f, style.column_gap.value);
        }
        if (style.row_gap.is_points()) {
            spacing_y_ = std::max(0.0f, style.row_gap.value);
        }
    } else {
        for (int side = 0; side < 4; ++side) {
            table_border_[side] = node_.resolved_border[side];
        }
    }
}

int TableLayout::add_row(LayoutNode* node, int group, int bucket) {
    Row row;
    row.node = node;
    row.group = group;
    row.bucket = bucket;
    if (node != nullptr && node->style.height.is_points()) {
        row.specified_height = node->style.height.value;
    }
    rows_.push_back(std::move(row));
    return static_cast<int>(rows_.size()) - 1;
}

void TableLayout::add_cell(LayoutNode& node, int row) {
    Cell cell;
    cell.node = &node;
    cell.row = row;
    cell.column_span = std::clamp<int>(static_cast<int>(node.col_span), 1, kMaxSpan);
    cell.row_span = std::min<int>(static_cast<int>(node.row_span), kMaxSpan);
    if (node.style.width.is_points()) {
        cell.fixed_width = std::max(0.0f, node.style.width.value);
    } else if (node.style.width.kind == Length::Kind::Percent) {
        // A math function mixing a percentage sizes a column as `auto` (CSS Tables 3).
        cell.percent_width = std::max(0.0f, node.style.width.value);
    }
    cells_.push_back(cell);
    rows_[static_cast<std::size_t>(row)].cells.push_back(static_cast<int>(cells_.size()) - 1);
}

void TableLayout::add_group(LayoutNode& node, TablePart part) {
    Group group;
    group.node = &node;
    group.part = part;
    groups_.push_back(group);
    const int group_index = static_cast<int>(groups_.size()) - 1;
    int bucket = 1;
    if (part == TablePart::HeaderGroup && !seen_header_) {
        seen_header_ = true;
        bucket = 0;
    } else if (part == TablePart::FooterGroup && !seen_footer_) {
        seen_footer_ = true;
        bucket = 2;
    }
    // A `display: contents` host inside a group is looked through, as everywhere in the layer.
    const auto visit = [this, group_index, bucket](auto& self, LayoutNode& parent) -> void {
        for (LayoutNode* const child : parent.children) {
            if (child->is_out_of_flow()) {
                continue;
            }
            if (child->style.contents) {
                self(self, *child);
                continue;
            }
            const TablePart child_part = is_hidden(*child) ? TablePart::Other : part_of(*child);
            if (is_hidden(*child)) {
                hidden_.push_back(child);
                continue;
            }
            if (child_part == TablePart::Row) {
                const int row = add_row(child, group_index, bucket);
                for (LayoutNode* const cell : child->children) {
                    if (cell->is_out_of_flow()) {
                        continue;
                    }
                    if (is_hidden(*cell)) {
                        hidden_.push_back(cell);
                    } else if (!cell->style.contents) {
                        add_cell(*cell, row);
                    }
                }
            } else {
                // A non-row child of a group is a one-cell anonymous row.
                add_cell(*child, add_row(nullptr, group_index, bucket));
            }
        }
    };
    visit(visit, node);
}

void TableLayout::add_columns(LayoutNode& node, bool group) {
    structural_.push_back(Structural{&node, static_cast<int>(column_specs_.size()), group});
    const auto spec_of = [](const LayoutNode& source) {
        ColumnSpec spec;
        if (source.style.width.is_points()) {
            spec.fixed = std::max(0.0f, source.style.width.value);
        } else if (source.style.width.kind == Length::Kind::Percent) {
            spec.percent = std::max(0.0f, source.style.width.value);
        }
        return spec;
    };
    const auto own_border = [this](ColumnSpec spec, const LayoutNode& source) {
        for (int side = 0; collapse_ && side < 4; ++side) {
            spec.border[side] = edge_border(source.style, side);
        }
        return spec;
    };
    const auto push = [this](const ColumnSpec& spec, std::uint32_t span) {
        for (int i = 0; i < std::clamp<int>(static_cast<int>(span), 1, kMaxSpan); ++i) {
            column_specs_.push_back(spec);
        }
    };
    if (!group) {
        push(own_border(spec_of(node), node), node.col_span);
        return;
    }
    const std::size_t first = column_specs_.size();
    bool has_column = false;
    for (LayoutNode* const child : node.children) {
        if (child->is_out_of_flow() || part_of(*child) != TablePart::Column) {
            continue;
        }
        has_column = true;
        push(own_border(spec_of(*child), *child), child->col_span);
    }
    if (!has_column) {
        push(spec_of(node), node.col_span);
    }
    // A column group's top and bottom borders reach every column it holds, its left and right ones
    // only the outermost (physical) columns.
    const std::size_t last = column_specs_.size();
    for (int side = 0; collapse_ && last > first && side < 4; ++side) {
        const float width = edge_border(node.style, side);
        if (width <= 0.0f) {
            continue;
        }
        if (side == 1 || side == 3) {
            for (std::size_t c = first; c < last; ++c) {
                column_specs_[c].border[side] = std::max(column_specs_[c].border[side], width);
            }
        } else {
            const bool at_first = (side == 0) != rtl_;
            ColumnSpec& edge = column_specs_[at_first ? first : last - 1];
            edge.border[side] = std::max(edge.border[side], width);
        }
    }
}

void TableLayout::add_table_child(LayoutNode& child) {
    const TablePart part = part_of(child);
    switch (part) {
    case TablePart::Caption:
        captions_.push_back(
            Caption{&child, (child.table_flags & table_flags::kCaptionBottom) != 0, 0.0f});
        break;
    case TablePart::ColumnGroup:
    case TablePart::Column:
        add_columns(child, part == TablePart::ColumnGroup);
        break;
    case TablePart::HeaderGroup:
    case TablePart::RowGroup:
    case TablePart::FooterGroup:
        add_group(child, part);
        break;
    case TablePart::Row: {
        // Consecutive loose rows share one anonymous group, as the old engine's `loose_group`.
        if (loose_group_ < 0) {
            groups_.push_back(Group{});
            loose_group_ = static_cast<int>(groups_.size()) - 1;
        }
        const int row = add_row(&child, loose_group_, 1);
        for (LayoutNode* const cell : child.children) {
            if (cell->is_out_of_flow()) {
                continue;
            }
            if (is_hidden(*cell)) {
                hidden_.push_back(cell);
            } else if (!cell->style.contents) {
                add_cell(*cell, row);
            }
        }
        break;
    }
    case TablePart::Cell:
    case TablePart::None:
    case TablePart::Other:
        add_cell(child, add_row(nullptr, -1, 1));
        break;
    case TablePart::Table:
        // A nested table is a cell of this one, exactly as an unknown display is.
        add_cell(child, add_row(nullptr, -1, 1));
        break;
    }
}

void TableLayout::build_model() {
    loose_group_ = -1;
    add_level(node_);
    finalize_order();
    place_cells();
}

// One level of the table's box tree. A `display: contents` host is looked through (ADR-136): its
// children join the table's structure in place, and the host itself gets no box.
void TableLayout::add_level(LayoutNode& parent) {
    for (LayoutNode* const child : parent.children) {
        if (child->is_out_of_flow()) {
            // ADR-143 delta D2: an absolutely positioned child of a table is out of flow; the
            // dispatcher positions it against its containing block.
            loose_group_ = -1;
            continue;
        }
        if (is_hidden(*child)) {
            hidden_.push_back(child);
            loose_group_ = -1;
            continue;
        }
        if (child->style.contents) {
            loose_group_ = -1;
            add_level(*child);
            continue;
        }
        if (part_of(*child) != TablePart::Row) {
            loose_group_ = -1;
        }
        add_table_child(*child);
    }
}

// The first `thead` is shown above and the first `tfoot` below every body, wherever they sit in
// the source (CSS 2.1 17.2). Rows keep their source order inside a bucket, which keeps a group's
// rows contiguous, so only the indices need remapping.
void TableLayout::finalize_order() {
    std::vector<int> order(rows_.size());
    std::iota(order.begin(), order.end(), 0);
    std::stable_sort(order.begin(), order.end(), [this](int lhs, int rhs) {
        return rows_[static_cast<std::size_t>(lhs)].bucket <
               rows_[static_cast<std::size_t>(rhs)].bucket;
    });
    std::vector<int> remap(rows_.size());
    std::vector<Row> sorted;
    sorted.reserve(rows_.size());
    for (std::size_t i = 0; i < order.size(); ++i) {
        remap[static_cast<std::size_t>(order[i])] = static_cast<int>(i);
        sorted.push_back(std::move(rows_[static_cast<std::size_t>(order[i])]));
    }
    rows_ = std::move(sorted);
    for (Cell& cell : cells_) {
        cell.row = remap[static_cast<std::size_t>(cell.row)];
    }
    for (Group& group : groups_) {
        group.first_row = 0;
        group.row_count = 0;
    }
    std::vector<bool> started(groups_.size(), false);
    for (std::size_t i = 0; i < rows_.size(); ++i) {
        if (rows_[i].group < 0) {
            continue;
        }
        Group& group = groups_[static_cast<std::size_t>(rows_[i].group)];
        if (!started[static_cast<std::size_t>(rows_[i].group)]) {
            started[static_cast<std::size_t>(rows_[i].group)] = true;
            group.first_row = static_cast<int>(i);
        }
        ++group.row_count;
    }
}

// CSS 2.1 17.5.2.1 cell placement: a cell takes the first free column of its row, and a rowspan
// reserves the slot in the rows below it (never past the end of its row group). A cell pushed by a
// rowspan above simply starts at the next free column.
void TableLayout::place_cells() {
    std::vector<std::vector<int>> occupied(rows_.size());
    const auto slot = [&occupied](std::size_t row, std::size_t column) -> int& {
        std::vector<int>& line = occupied[row];
        if (line.size() <= column) {
            line.resize(column + 1, -1);
        }
        return line[column];
    };
    std::size_t widest = column_specs_.size();
    for (std::size_t r = 0; r < rows_.size(); ++r) {
        std::size_t column = 0;
        for (const int index : rows_[r].cells) {
            Cell& cell = cells_[static_cast<std::size_t>(index)];
            while (slot(r, column) != -1) {
                ++column;
            }
            cell.column = static_cast<int>(column);
            // A row outside any group is alone; a grouped row can reach the end of its group.
            int last_row = static_cast<int>(r);
            if (rows_[r].group >= 0) {
                const Group& group = groups_[static_cast<std::size_t>(rows_[r].group)];
                last_row = group.first_row + group.row_count - 1;
            }
            const int available = last_row - static_cast<int>(r) + 1;
            cell.row_span = cell.row_span == 0 ? available : std::min(cell.row_span, available);
            for (int dr = 0; dr < cell.row_span; ++dr) {
                for (int dc = 0; dc < cell.column_span; ++dc) {
                    slot(r + static_cast<std::size_t>(dr), column + static_cast<std::size_t>(dc)) =
                        index;
                }
            }
            column += static_cast<std::size_t>(cell.column_span);
            widest = std::max(widest, column);
        }
    }
    column_count_ = static_cast<int>(widest);
    grid_.assign(rows_.size() * widest, -1);
    for (std::size_t r = 0; r < rows_.size(); ++r) {
        for (std::size_t c = 0; c < occupied[r].size(); ++c) {
            grid_[r * widest + c] = occupied[r][c];
        }
    }
    columns_.assign(widest, Column{});
}

} // namespace tessera::ui::layout::ctx::table_detail
