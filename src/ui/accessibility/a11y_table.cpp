// SPDX-License-Identifier: MIT
//
// Table placement for the semantics snapshot and the queries both platform bridges answer from it.
// The placement rule is the layout engine's (src/ui/layout/table_model.cpp, `place_cells`): a cell
// takes the first free column of its row, and a rowspan reserves the slot in the rows below it,
// never past the end of its row group.

#include "a11y_table_build.hpp"
#include "tessera/ui/accessibility/a11y_table.hpp"

#include <algorithm>
#include <array>
#include <bitset>
#include <charconv>
#include <cstddef>
#include <system_error>

namespace tessera::ui::a11y {
namespace {

// Same ceilings the layout input packs (layout_engine.hpp).
constexpr int kMaxColSpan = 255;
constexpr int kMaxRowSpan = 127;
// The occupancy grid is bounded like the snapshot: at most one row per node, 256 columns.
constexpr std::size_t kMaxRows = kMaxNodes;
constexpr std::size_t kMaxColumns = 256;

int parse_span(std::string_view text, int fallback, int max_span) {
    int value = 0;
    const char* end = text.data() + text.size();
    // NOLINTNEXTLINE(bugprone-suspicious-stringview-data-usage)
    const auto [stop, error] = std::from_chars(text.data(), end, value);
    if (text.empty() || error != std::errc{} || stop != end || value < 0) {
        return fallback;
    }
    return std::min(value, max_span);
}

bool is_row(const A11yNode& node) {
    return node.role == Role::Row;
}

// Calls `fn(row_node_index, group_id)` for every row of a table in document order. A row outside a
// group has group id -1.
template<typename Fn>
void for_each_row(const std::vector<A11yNode>& nodes, std::size_t table, Fn&& fn) {
    const A11yNode& root = nodes[table];
    int group = 0;
    for (std::uint16_t i = 0; i < root.child_count; ++i) {
        const A11yIndex child = root.children()[i];
        if (nodes[child].role == Role::RowGroup) {
            for (std::uint16_t j = 0; j < nodes[child].child_count; ++j) {
                const A11yIndex row = nodes[child].children()[j];
                if (is_row(nodes[row])) {
                    fn(row, group);
                }
            }
            ++group;
        } else if (is_row(nodes[child])) {
            fn(child, -1);
        }
    }
}

template<typename Fn>
void for_each_cell(const std::vector<A11yNode>& nodes, std::size_t table, Fn&& fn) {
    for_each_row(nodes, table, [&](A11yIndex row, int) {
        for (std::uint16_t c = 0; c < nodes[row].child_count; ++c) {
            const A11yIndex cell = nodes[row].children()[c];
            if (nodes[cell].table().is_cell) {
                fn(cell);
            }
        }
    });
}

A11yIndex parent_in(const A11ySnapshot& snapshot, A11yIndex index) {
    for (std::size_t i = 0; i < snapshot.nodes.size(); ++i) {
        const A11yNode& node = snapshot.nodes[i];
        for (std::uint16_t c = 0; c < node.child_count; ++c) {
            if (node.children()[c] == index) {
                return static_cast<A11yIndex>(i);
            }
        }
    }
    return kInvalidIndex;
}

} // namespace

namespace detail {

bool is_cell_role(Role role) {
    return role == Role::Cell || role == Role::ColumnHeader || role == Role::RowHeader;
}

void init_cell_spans(A11yNode& node, std::string_view colspan, std::string_view rowspan) {
    node.table_mut().column_span = static_cast<std::uint16_t>(parse_span(colspan, 1, kMaxColSpan));
    if (node.table().column_span < 1) {
        node.table_mut().column_span = 1;
    }
    const int rows = parse_span(rowspan, 1, kMaxRowSpan);
    node.table_mut().row_span = rows == 0 ? kRowSpanToGroupEnd : static_cast<std::uint16_t>(rows);
}

void place_table(std::vector<A11yNode>& nodes, std::size_t table_index) {
    // Rows with the group they belong to, then each group's first row and length.
    std::array<A11yIndex, kMaxRows> rows{};
    std::array<int, kMaxRows> row_group{};
    std::size_t row_count = 0;
    for_each_row(nodes, table_index, [&](A11yIndex row, int group) {
        if (row_count < kMaxRows) {
            rows[row_count] = row;
            row_group[row_count] = group;
            ++row_count;
        }
    });
    std::array<int, kMaxRows> group_first{};
    std::array<int, kMaxRows> group_rows{};
    for (std::size_t r = 0; r < row_count; ++r) {
        const int group = row_group[r];
        if (group < 0) {
            continue;
        }
        const auto slot = static_cast<std::size_t>(group);
        if (group_rows[slot] == 0) {
            group_first[slot] = static_cast<int>(r);
        }
        ++group_rows[slot];
    }

    std::array<std::bitset<kMaxColumns>, kMaxRows> used{};
    std::size_t widest = 0;
    for (std::size_t r = 0; r < row_count; ++r) {
        int last_row = static_cast<int>(r);
        if (row_group[r] >= 0) {
            const auto group = static_cast<std::size_t>(row_group[r]);
            last_row = group_first[group] + group_rows[group] - 1;
        }
        const int available = last_row - static_cast<int>(r) + 1;
        std::size_t column = 0;
        const A11yNode& row_node = nodes[rows[r]];
        for (std::uint16_t c = 0; c < row_node.child_count; ++c) {
            A11yNode& cell = nodes[row_node.children()[c]];
            if (!is_cell_role(cell.role)) {
                continue;
            }
            while (column < kMaxColumns && used[r].test(column)) {
                ++column;
            }
            if (column >= kMaxColumns) {
                break;
            }
            const int wanted =
                cell.table().row_span == kRowSpanToGroupEnd ? available : cell.table().row_span;
            const int row_span = std::min(wanted, available);
            const std::size_t column_span =
                std::min<std::size_t>(cell.table().column_span, kMaxColumns - column);
            for (int dr = 0; dr < row_span; ++dr) {
                for (std::size_t dc = 0; dc < column_span; ++dc) {
                    used[r + static_cast<std::size_t>(dr)].set(column + dc);
                }
            }
            cell.table_mut().row = static_cast<std::uint16_t>(r);
            cell.table_mut().column = static_cast<std::uint16_t>(column);
            cell.table_mut().row_span = static_cast<std::uint16_t>(row_span);
            cell.table_mut().column_span = static_cast<std::uint16_t>(column_span);
            cell.table_mut().is_cell = true;
            column += column_span;
            widest = std::max(widest, column);
        }
    }
    nodes[table_index].table_mut().row_count = static_cast<std::uint16_t>(row_count);
    nodes[table_index].table_mut().column_count = static_cast<std::uint16_t>(widest);
}

void clear_unplaced_cells(std::vector<A11yNode>& nodes) {
    for (A11yNode& node : nodes) {
        if (is_cell_role(node.role) && !node.table().is_cell) {
            node.table_mut() = TablePosition{};
        }
    }
}

} // namespace detail

bool is_table(const A11ySnapshot& snapshot, A11yIndex index) {
    return index < snapshot.nodes.size() && snapshot.nodes[index].role == Role::Table;
}

bool is_table_cell(const A11ySnapshot& snapshot, A11yIndex index) {
    return index < snapshot.nodes.size() && snapshot.nodes[index].table().is_cell;
}

A11yIndex containing_table(const A11ySnapshot& snapshot, A11yIndex index) {
    A11yIndex current = index;
    // Bounded: a snapshot is at most kMaxNodes deep.
    for (std::size_t step = 0; step < kMaxNodes && current < snapshot.nodes.size(); ++step) {
        current = parent_in(snapshot, current);
        if (current >= snapshot.nodes.size()) {
            break;
        }
        if (snapshot.nodes[current].role == Role::Table) {
            return current;
        }
    }
    return kInvalidIndex;
}

A11yIndex table_cell_at(const A11ySnapshot& snapshot, A11yIndex table, int row, int column) {
    if (!is_table(snapshot, table) || row < 0 || column < 0) {
        return kInvalidIndex;
    }
    A11yIndex found = kInvalidIndex;
    for_each_cell(snapshot.nodes, table, [&](A11yIndex cell) {
        const TablePosition& at = snapshot.nodes[cell].table();
        if (found == kInvalidIndex && row >= at.row && row < at.row + at.row_span &&
            column >= at.column && column < at.column + at.column_span) {
            found = cell;
        }
    });
    return found;
}

std::size_t table_headers(const A11ySnapshot& snapshot, A11yIndex table, HeaderAxis axis,
                          A11yIndex item, std::span<A11yIndex> out) {
    if (!is_table(snapshot, table)) {
        return 0;
    }
    const bool filtered = is_table_cell(snapshot, item);
    const TablePosition wanted = filtered ? snapshot.nodes[item].table() : TablePosition{};
    const Role role = axis == HeaderAxis::Column ? Role::ColumnHeader : Role::RowHeader;
    std::size_t count = 0;
    for_each_cell(snapshot.nodes, table, [&](A11yIndex cell) {
        const A11yNode& node = snapshot.nodes[cell];
        if (node.role != role || count >= out.size() || cell == item) {
            return;
        }
        if (filtered) {
            const int lo = axis == HeaderAxis::Column ? node.table().column : node.table().row;
            const int span =
                axis == HeaderAxis::Column ? node.table().column_span : node.table().row_span;
            const int want_lo = axis == HeaderAxis::Column ? wanted.column : wanted.row;
            const int want_span = axis == HeaderAxis::Column ? wanted.column_span : wanted.row_span;
            if (lo + span <= want_lo || want_lo + want_span <= lo) {
                return;
            }
        }
        out[count++] = cell;
    });
    return count;
}

} // namespace tessera::ui::a11y
