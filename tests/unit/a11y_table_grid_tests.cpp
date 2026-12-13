// SPDX-License-Identifier: MIT
//
// Table grid placement in the semantics snapshot (issue #1092): counts on the table, 0-based
// position and spans on each cell by the layout engine's placement rule, the shared queries both
// platform bridges answer from, and the pattern/interface sets derived from them.

#include "a11y_test_helpers.hpp"
#include "tessera/testing/err_stream.hpp"
#include "tessera/ui/accessibility/a11y_table.hpp"
#include "tessera/ui/accessibility/atspi_mapping.hpp"
#include "tessera/ui/accessibility/uia_mapping.hpp"

#include <array>

namespace a11y_test {
namespace {

using tessera::ui::a11y::containing_table;
using tessera::ui::a11y::find_by_node_id;
using tessera::ui::a11y::HeaderAxis;
using tessera::ui::a11y::table_cell_at;
using tessera::ui::a11y::table_headers;
using tessera::ui::a11y::UiaPatterns;

// Table 2: thead(3) row(4) [th A (5), th B colspan 2 (6)], tbody(7) row(8) [td rowspan 2 (9), td
// (10), td (11)], row(12) [td (13), td (14)]; an orphan td (20) outside any table.
inline void build_grid(Node& root) {
    const auto make = [](Node& parent, NodeId id, const char* role) -> Node& {
        Node& node = child(parent, id);
        node.set_element_kind("View");
        node.set_role(role);
        return node;
    };
    Node& table = make(root, 2, "table");
    Node& head = make(table, 3, "rowgroup");
    Node& head_row = make(head, 4, "row");
    make(head_row, 5, "columnheader");
    make(head_row, 6, "columnheader").set_aria("aria-colspan", "2");
    Node& body = make(table, 7, "rowgroup");
    Node& first = make(body, 8, "row");
    make(first, 9, "cell").set_aria("aria-rowspan", "5");
    make(first, 10, "cell");
    make(first, 11, "cell");
    Node& second = make(body, 12, "row");
    make(second, 13, "cell");
    make(second, 14, "cell");
    make(root, 20, "cell");
}

bool at(const A11ySnapshot& snapshot, NodeId id, int row, int column, int row_span, int column_span,
        const char* what) {
    const A11yIndex index = find_by_node_id(snapshot, id);
    if (!expect(index != kInvalidIndex, what)) {
        return false;
    }
    const auto& cell = snapshot.nodes[index].table();
    if (cell.is_cell && cell.row == row && cell.column == column && cell.row_span == row_span &&
        cell.column_span == column_span) {
        return true;
    }
    tessera::testing::err() << "a11y_table_grid: " << what << " placed (" << cell.row << ","
                            << cell.column << ") span " << cell.row_span << "x" << cell.column_span
                            << "\n";
    return false;
}

bool placement_and_queries() {
    Node root(1);
    root.set_bounds({0, 0, 300, 100});
    build_grid(root);
    StubStyles styles;
    A11ySnapshot snapshot;
    (void)build(root, styles, snapshot);

    const A11yIndex table = find_by_node_id(snapshot, 2);
    if (!expect(table != kInvalidIndex, "the table is emitted")) {
        return false;
    }
    const A11yNode& table_node = snapshot.nodes[table];
    // A rowspan of 5 clamps to the two rows left in its group; the colspan header pushes nothing
    // right because it is the last cell of its row.
    const bool placed =
        expect(table_node.table().row_count == 3 && table_node.table().column_count == 3,
               "a 3 by 3 grid") &&
        at(snapshot, 5, 0, 0, 1, 1, "th A") && at(snapshot, 6, 0, 1, 1, 2, "th B spans 2") &&
        at(snapshot, 9, 1, 0, 2, 1, "td rowspan clamps to the group") &&
        at(snapshot, 10, 1, 1, 1, 1, "td next to it") && at(snapshot, 11, 1, 2, 1, 1, "third td") &&
        at(snapshot, 13, 2, 1, 1, 1, "row 2 skips the rowspan slot") &&
        at(snapshot, 14, 2, 2, 1, 1, "row 2 last td");
    if (!placed) {
        return false;
    }
    const A11yIndex orphan = find_by_node_id(snapshot, 20);
    if (!expect(orphan != kInvalidIndex && !snapshot.nodes[orphan].table().is_cell,
                "a td outside a table is not a table cell")) {
        return false;
    }

    const auto cell_id = [&](int row, int column) -> NodeId {
        const A11yIndex index = table_cell_at(snapshot, table, row, column);
        return index == kInvalidIndex ? 0 : snapshot.nodes[index].id;
    };
    if (!(expect(cell_id(2, 0) == 9, "the rowspan covers the slot below it") &&
          expect(cell_id(0, 2) == 6, "the colspan covers its second column") &&
          expect(cell_id(3, 0) == 0 && cell_id(0, 3) == 0 && cell_id(-1, 0) == 0,
                 "out of range is empty") &&
          expect(containing_table(snapshot, find_by_node_id(snapshot, 14)) == table,
                 "a cell finds its table through row and group"))) {
        return false;
    }

    std::array<A11yIndex, 8> headers{};
    const A11yIndex under_b = find_by_node_id(snapshot, 11);
    const std::size_t for_cell =
        table_headers(snapshot, table, HeaderAxis::Column, under_b, headers);
    const std::size_t all =
        table_headers(snapshot, table, HeaderAxis::Column, kInvalidIndex, headers);
    return expect(for_cell == 1 && all == 2, "headers: one over the cell, two in the table") &&
           expect(table_headers(snapshot, table, HeaderAxis::Row, kInvalidIndex, headers) == 0,
                  "no row headers");
}

bool mappings() {
    Node root(1);
    root.set_bounds({0, 0, 300, 100});
    build_grid(root);
    StubStyles styles;
    A11ySnapshot snapshot;
    (void)build(root, styles, snapshot);
    const A11yNode& table = snapshot.nodes[find_by_node_id(snapshot, 2)];
    const A11yNode& cell = snapshot.nodes[find_by_node_id(snapshot, 10)];
    const A11yNode& orphan = snapshot.nodes[find_by_node_id(snapshot, 20)];
    using tessera::ui::a11y::atspi_interfaces;
    using tessera::ui::a11y::has_pattern;
    using tessera::ui::a11y::patterns_for;
    return expect(has_pattern(patterns_for(table), UiaPatterns::Grid) &&
                      has_pattern(patterns_for(table), UiaPatterns::Table) &&
                      !has_pattern(patterns_for(table), UiaPatterns::GridItem),
                  "a table answers Grid and Table") &&
           expect(has_pattern(patterns_for(cell), UiaPatterns::GridItem) &&
                      has_pattern(patterns_for(cell), UiaPatterns::TableItem) &&
                      !has_pattern(patterns_for(cell), UiaPatterns::Grid),
                  "a placed cell answers GridItem and TableItem") &&
           expect(!has_pattern(patterns_for(orphan), UiaPatterns::GridItem),
                  "an orphan cell has no grid pattern") &&
           expect(atspi_interfaces(table, false).table &&
                      !atspi_interfaces(table, false).table_cell,
                  "AT-SPI Table on the table") &&
           expect(atspi_interfaces(cell, false).table_cell && !atspi_interfaces(cell, false).table,
                  "AT-SPI TableCell on the cell") &&
           expect(!atspi_interfaces(orphan, false).table_cell, "none on an orphan cell");
}

} // namespace
} // namespace a11y_test

int main() {
    return a11y_test::placement_and_queries() && a11y_test::mappings() ? 0 : 1;
}
