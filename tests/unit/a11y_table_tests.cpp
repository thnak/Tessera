// SPDX-License-Identifier: MIT
//
// Table accessibility (issue #543): the roles the `table`, `tr`, `td` and `th` aliases inject
// reach the semantics snapshot as table, row, cell and column header, in tree order with their
// text as the name and the laid-out cell rectangles as bounds.

#include "a11y_test_helpers.hpp"
#include "tessera/ui/scene/paint_data.hpp"

namespace a11y_test {
namespace {

Node& cell_of(Node& row, NodeId id, const char* role, const char* text, Rect bounds) {
    Node& cell = child(row, id);
    cell.set_element_kind("View");
    cell.set_role(role);
    cell.set_bounds(bounds);
    Node& label = child(cell, id + 100);
    label.set_element_kind("Text");
    label.set_bounds({0, 0, bounds.width, bounds.height});
    label.set_paint_data(text_payload(text));
    return cell;
}

bool table_snapshot() {
    Node root(1);
    root.set_bounds({0, 0, 300, 100});
    Node& table = child(root, 2);
    table.set_element_kind("View");
    table.set_role("table");
    table.set_bounds({0, 0, 200, 60});
    Node& header = child(table, 3);
    header.set_element_kind("View");
    header.set_role("row");
    header.set_bounds({0, 0, 200, 30});
    cell_of(header, 4, "columnheader", "Name", {0, 0, 100, 30});
    cell_of(header, 5, "columnheader", "Size", {100, 0, 100, 30});
    Node& body = child(table, 6);
    body.set_element_kind("View");
    body.set_role("row");
    body.set_bounds({0, 30, 200, 30});
    cell_of(body, 7, "cell", "tessera", {0, 0, 100, 30});
    cell_of(body, 8, "cell", "42", {100, 0, 100, 30});

    StubStyles styles;
    A11ySnapshot snapshot;
    (void)build(root, styles, snapshot);
    const auto find = [&snapshot](NodeId id) -> const A11yNode* {
        for (const A11yNode& node : snapshot.nodes) {
            if (node.id == id) {
                return &node;
            }
        }
        return nullptr;
    };
    const A11yNode* table_node = find(2);
    const A11yNode* header_row = find(3);
    const A11yNode* name_header = find(4);
    const A11yNode* data_cell = find(8);
    if (!expect(table_node != nullptr && header_row != nullptr && name_header != nullptr &&
                    data_cell != nullptr,
                "every table node is in the snapshot")) {
        return false;
    }
    return expect(table_node->role == Role::Table, "table role") &&
           expect(table_node->child_count == 2, "the table lists its two rows") &&
           expect(header_row->role == Role::Row, "row role") &&
           expect(header_row->child_count == 2, "the row lists its two cells") &&
           expect(name_header->role == Role::ColumnHeader, "columnheader role") &&
           expect(data_cell->role == Role::Cell, "cell role") &&
           expect(data_cell->bounds.x == 100.0f && data_cell->bounds.y == 30.0f &&
                      data_cell->bounds.width == 100.0f,
                  "the cell bounds are its laid-out rectangle") &&
           expect(role_from_string("columnheader") == Role::ColumnHeader,
                  "columnheader is an ARIA spelling") &&
           expect(tessera::ui::a11y::to_string(Role::Cell) == "cell", "cell has a stable name") &&
           expect(role_from_string("rowheader") == Role::RowHeader,
                  "rowheader is an ARIA spelling") &&
           expect(role_from_string("rowgroup") == Role::RowGroup, "rowgroup is an ARIA spelling") &&
           expect(tessera::ui::a11y::to_string(Role::RowHeader) == "rowheader",
                  "rowheader has a stable name");
}

// A treegrid is a table to the tree (rows, cells, counts) and keeps `aria-level` on its rows; a
// heading keeps its level too, and a value that is no number states none.
bool treegrid_snapshot() {
    Node root(1);
    root.set_bounds({0, 0, 300, 200});
    Node& grid = child(root, 2);
    grid.set_element_kind("View");
    grid.set_role("treegrid");
    grid.set_bounds({0, 0, 200, 60});
    Node& body = child(grid, 3);
    body.set_element_kind("View");
    body.set_role("rowgroup");
    body.set_bounds({0, 0, 200, 60});
    const auto row = [](Node& parent, NodeId id, const char* level, float y) {
        Node& node = child(parent, id);
        node.set_element_kind("View");
        node.set_role("row");
        node.set_aria("aria-level", level);
        node.set_bounds({0, y, 200, 30});
        cell_of(node, id + 1, "gridcell", "name", {0, 0, 100, 30});
    };
    row(body, 10, "1", 0);
    // A component host around the second row: `display: contents`, no area (ADR-136).
    Node& host = child(body, 50);
    host.set_element_kind("View");
    host.set_bounds({0, 0, 0, 0});
    row(host, 20, "2", 30);
    Node& heading = child(root, 30);
    heading.set_element_kind("Text");
    heading.set_role("heading");
    heading.set_aria("aria-level", "3");
    heading.set_bounds({0, 70, 100, 20});
    heading.set_paint_data(text_payload("Title"));
    Node& odd = child(root, 40);
    odd.set_element_kind("View");
    odd.set_role("group");
    odd.set_aria("aria-level", "deep");
    odd.set_bounds({0, 100, 100, 20});

    StubStyles styles;
    styles.set(50, styled({{"display", "contents"}}));
    A11ySnapshot snapshot;
    (void)build(root, styles, snapshot);
    const auto find = [&snapshot](NodeId id) {
        for (const A11yNode& node : snapshot.nodes) {
            if (node.id == id) {
                return node;
            }
        }
        return A11yNode{};
    };
    return expect(find(2).role == Role::TreeGrid, "treegrid role") &&
           expect(find(3).child_count == 2 && find(50).id == 0,
                  "a display: contents host is not a node; its row is the row group's child") &&
           expect(find(2).table().row_count == 2 && find(2).table().column_count == 1,
                  "a treegrid carries the table counts") &&
           expect(find(21).table().is_cell && find(21).table().row == 1, "its cells are placed") &&
           expect(find(10).level() == 1 && find(20).level() == 2, "rows keep aria-level") &&
           expect(find(11).level() == 0, "a cell states no level") &&
           expect(find(30).level() == 3, "a heading keeps its level") &&
           expect(find(40).level() == 0, "a level that is no number is none") &&
           expect(role_from_string("treegrid") == Role::TreeGrid, "treegrid is an ARIA spelling") &&
           expect(tessera::ui::a11y::to_string(Role::TreeGrid) == "treegrid",
                  "treegrid has a stable name");
}

// A `grid` is a table of its own role, and its headers carry `aria-sort`.
bool grid_snapshot() {
    Node root(1);
    root.set_bounds({0, 0, 200, 60});
    Node& grid = child(root, 2);
    grid.set_element_kind("View");
    grid.set_role("grid");
    grid.set_bounds({0, 0, 200, 60});
    Node& head = child(grid, 3);
    head.set_element_kind("View");
    head.set_role("row");
    head.set_bounds({0, 0, 200, 30});
    const auto header = [&head](NodeId id, const char* sort) {
        Node& node = child(head, id);
        node.set_element_kind("View");
        node.set_role("columnheader");
        node.set_aria("aria-sort", sort);
        node.set_bounds({0, 0, 50, 30});
    };
    header(4, "Ascending");
    header(5, "descending");
    header(6, "other");
    header(7, "none");

    StubStyles styles;
    A11ySnapshot snapshot;
    (void)build(root, styles, snapshot);
    const auto find = [&snapshot](NodeId id) {
        for (const A11yNode& node : snapshot.nodes) {
            if (node.id == id) {
                return node;
            }
        }
        return A11yNode{};
    };
    using tessera::ui::a11y::Sort;
    return expect(find(2).role == Role::Grid, "grid role") &&
           expect(find(2).table().column_count == 4, "a grid carries the table counts") &&
           expect(find(4).sort() == Sort::Ascending && find(5).sort() == Sort::Descending &&
                      find(6).sort() == Sort::Other && find(7).sort() == Sort::None,
                  "headers carry their sort state");
}

} // namespace

bool table_tests() {
    return table_snapshot() && treegrid_snapshot() && grid_snapshot();
}

} // namespace a11y_test

int main() {
    return a11y_test::table_tests() ? 0 : 1;
}
