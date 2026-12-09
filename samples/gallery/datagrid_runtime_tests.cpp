// SPDX-License-Identifier: MIT

// Headless behavior test of the DataGrid components (issue #1531, ADR-109,
// docs/specs/components/DataGrid.md section 8), through the generated `DataGridPage` and the real
// `InputRouter`: roles and counts, the sort cycle and its effect on the rows, client paging, row
// selection and the header check state, column resize by key, the realized VirtualList window and
// the loading and empty overlays. Focus and keys only (no pointer), so no layout is needed. No GPU.

#include "DataGridPage.hpp"
#include "tessera/ui/input.hpp"
#include "tessera/ui/key_code.hpp"
#include "tessera/ui/scene/input_dispatch.hpp"
#include "tessera/ui/scene/node.hpp"
#include "tessera/ui/scene/update_scheduler.hpp"

#include <iostream>
#include <string>
#include <string_view>
#include <vector>

namespace {

namespace ui = tessera::ui;
namespace key = tessera::ui::key;

int failures = 0;

void check(bool condition, const std::string& message) {
    if (!condition) {
        std::cerr << "FAIL: " << message << "\n";
        ++failures;
    }
}

std::string aria(const ui::Node& node, std::string_view name) {
    for (const ui::AriaAttribute& attribute : node.aria_attributes()) {
        if (attribute.name == name) {
            return std::string(attribute.value);
        }
    }
    return "<absent>";
}

bool has_class(const ui::Node& node, std::string_view name) {
    std::string_view rest = node.class_name();
    while (!rest.empty()) {
        const std::size_t end = rest.find(' ');
        if (rest.substr(0, end) == name) {
            return true;
        }
        rest = end == std::string_view::npos ? std::string_view{} : rest.substr(end + 1);
    }
    return false;
}

void walk(ui::Node& node, std::vector<ui::Node*>& out) {
    out.push_back(&node);
    for (const auto& child : node.children()) {
        walk(*child, out);
    }
}

std::string text_of(const ui::Node& node) {
    if (node.paint_data().has_value() && !node.paint_data()->text.empty()) {
        return node.paint_data()->text;
    }
    for (const auto& child : node.children()) {
        const std::string inner = text_of(*child);
        if (!inner.empty()) {
            return inner;
        }
    }
    return {};
}

ui::InputEvent keyboard(ui::InputEventType type, ui::KeyCode code,
                        ui::Modifier modifiers = ui::Modifier::None) {
    ui::InputEvent event;
    event.type = type;
    event.key = code;
    event.modifiers = modifiers;
    return event;
}

struct Fixture {
    Fixture() {
        page.build(root);
        page.attach_scheduler(scheduler);
        page.apply_props();
        scheduler.flush();
        router.focus_manager().set_root(root);
    }

    std::vector<ui::Node*> nodes() {
        std::vector<ui::Node*> out;
        walk(root, out);
        return out;
    }

    // The `n`-th (0-based) node with this role and aria-label, optionally under `within`.
    ui::Node* find(std::string_view role, std::string_view label, ui::Node* within = nullptr,
                   std::size_t n = 0) {
        std::vector<ui::Node*> all;
        walk(within != nullptr ? *within : root, all);
        for (ui::Node* node : all) {
            if (node->role() == role && aria(*node, "aria-label") == label && n-- == 0) {
                return node;
            }
        }
        return nullptr;
    }

    // The text input (the engine gives a TextInput its textbox role through its kind) with a name.
    ui::Node* find_input(std::string_view label, ui::Node* within) {
        std::vector<ui::Node*> all;
        walk(*within, all);
        for (ui::Node* node : all) {
            if (node->element_kind() == ui::ElementKind::TextInput &&
                aria(*node, "aria-label") == label) {
                return node;
            }
        }
        return nullptr;
    }

    std::vector<ui::Node*> by_role(std::string_view role, ui::Node* within) {
        std::vector<ui::Node*> all;
        std::vector<ui::Node*> out;
        walk(*within, all);
        for (ui::Node* node : all) {
            if (node->role() == role) {
                out.push_back(node);
            }
        }
        return out;
    }

    void press(ui::Node& target, ui::KeyCode code) {
        check(router.focus_manager().request_focus(&target), "the node takes focus");
        send(code);
    }

    // A key to whatever has focus now.
    void send(ui::KeyCode code, ui::Modifier modifiers = ui::Modifier::None) {
        router.dispatch(root, keyboard(ui::InputEventType::KeyDown, code, modifiers));
        router.dispatch(root, keyboard(ui::InputEventType::KeyUp, code, modifiers));
        scheduler.flush();
    }

    std::string focused_label() {
        ui::Node* node = router.focus_manager().focused();
        return node == nullptr ? std::string("<none>") : aria(*node, "aria-label");
    }

    ui::Node root{1000};
    ui::UpdateScheduler scheduler;
    gallery::DataGridPage page;
    ui::InputRouter router;
};

// The body rows (role row without the header class) of a table.
std::vector<ui::Node*> body_rows(Fixture& f, ui::Node* table) {
    std::vector<ui::Node*> rows;
    for (ui::Node* row : f.by_role("row", table)) {
        if (!has_class(*row, "tdg-head")) {
            rows.push_back(row);
        }
    }
    return rows;
}

} // namespace

int main() {
    Fixture f;
    ui::Node* grid = f.find("grid", "Accounts");
    ui::Node* longer = f.find("grid", "Long list");
    ui::Node* none = f.find("grid", "No results");
    ui::Node* busy = f.find("grid", "Fetching");
    check(grid != nullptr && longer != nullptr && none != nullptr && busy != nullptr,
          "four grids named by their labels");
    if (grid == nullptr || longer == nullptr || none == nullptr || busy == nullptr) {
        return 1;
    }

    // Roles, counts and state.
    check(aria(*grid, "aria-rowcount") == "13" && aria(*grid, "aria-colcount") == "4",
          "the grid reports 12 rows plus the header and 4 columns");
    check(aria(*grid, "aria-multiselectable") == "true" &&
              aria(*longer, "aria-multiselectable") == "false",
          "multiple vs single selection is reported");
    check(aria(*grid, "aria-busy") == "false" && aria(*busy, "aria-busy") == "true",
          "only the loading grid is busy");
    std::vector<ui::Node*> rows = body_rows(f, grid);
    check(rows.size() == 5, "page 1 realizes five body rows: " + std::to_string(rows.size()));
    check(f.by_role("columnheader", grid).size() == 4, "a check header and three column headers");
    if (rows.size() == 5) {
        check(aria(*rows[0], "aria-label") == "Account 1" && aria(*rows[0], "aria-rowindex") == "2",
              "the first body row is Account 1 at aria-rowindex 2");
        check(aria(*rows[0], "aria-selected") == "false" && rows[0]->focusable(),
              "a row is focusable and not selected");
    }
    check(f.by_role("gridcell", rows.empty() ? grid : rows[0]).size() >= 3,
          "a row holds its cells");

    // Footer: summary and pagination.
    ui::Node* summary = nullptr;
    for (ui::Node* node : f.nodes()) {
        if (has_class(*node, "tdg-summary")) {
            summary = summary == nullptr ? node : summary;
        }
    }
    check(summary != nullptr && text_of(*summary) == "1-5 of 12",
          "the summary reads 1-5 of 12: " +
              (summary != nullptr ? text_of(*summary) : std::string("<none>")));
    ui::Node* page3 = f.find("button", "Page 3");
    check(page3 != nullptr, "a Page 3 button");
    if (page3 != nullptr) {
        f.press(*page3, key::kEnter);
        rows = body_rows(f, grid);
        check(rows.size() == 2, "page 3 holds the last two rows: " + std::to_string(rows.size()));
        check(summary != nullptr && text_of(*summary) == "11-12 of 12",
              "the summary follows the page: " +
                  (summary != nullptr ? text_of(*summary) : "<none>"));
        if (!rows.empty()) {
            check(aria(*rows[0], "aria-label") == "Account 11" &&
                      aria(*rows[0], "aria-rowindex") == "12",
                  "page 3 starts at Account 11, row index 12");
        }
    }
    if (ui::Node* first = f.find("button", "Page 1"); first != nullptr) {
        f.press(*first, key::kEnter);
    }

    // Sort cycle: ascending by score reverses the ids, descending restores them, a third click
    // clears.
    ui::Node* sort = f.find("button", "Score", grid);
    check(sort != nullptr, "the Score header is a sort button");
    if (sort != nullptr) {
        f.press(*sort, key::kEnter);
        check(f.find("button", "Score, sorted ascending", grid) != nullptr,
              "the first click sorts ascending (the state is in the name)");
        rows = body_rows(f, grid);
        check(!rows.empty() && aria(*rows[0], "aria-label") == "Account 12",
              "ascending score puts Account 12 first");
        if (ui::Node* again = f.find("button", "Score, sorted ascending", grid)) {
            f.press(*again, key::kEnter);
            check(f.find("button", "Score, sorted descending", grid) != nullptr,
                  "the second click sorts descending");
            rows = body_rows(f, grid);
            check(!rows.empty() && aria(*rows[0], "aria-label") == "Account 1",
                  "descending score puts Account 1 first");
        }
    }

    // Selection by key and the select-all header state.
    rows = body_rows(f, grid);
    ui::Node* all = f.find("checkbox", "Select all rows", grid);
    check(all != nullptr && aria(*all, "aria-checked") == "false", "select all starts unchecked");
    if (!rows.empty()) {
        f.press(*rows[1], key::kSpace);
        rows = body_rows(f, grid);
        check(rows.size() > 1 && aria(*rows[1], "aria-selected") == "true",
              "Space selects the focused row");
        all = f.find("checkbox", "Select all rows", grid);
        check(all != nullptr && aria(*all, "aria-checked") == "mixed",
              "one selected row makes the header mixed");
    }

    // Resize by key: the separator is a named slider-like control with its width.
    ui::Node* grip = f.find("separator", "Resize Name", grid);
    check(grip != nullptr && aria(*grip, "aria-valuenow") == "160", "the Name handle reports 160");
    if (grip != nullptr) {
        f.press(*grip, key::kArrowRight);
        grip = f.find("separator", "Resize Name", grid);
        check(grip != nullptr && aria(*grip, "aria-valuenow") == "176",
              "ArrowRight widens the column by 16 px");
    }
    check(f.find("separator", "Resize Status", grid) == nullptr,
          "a column without resizable has no handle");

    // The virtual list realizes a window, not all 24 rows.
    const std::size_t long_rows = body_rows(f, longer).size();
    check(long_rows < 24,
          "the VirtualList realizes fewer than all 24 rows: " + std::to_string(long_rows));

    // Cell navigation, pinned column, move handle, inline editing and the fixed header of the
    // editable grid (ADR-109).
    ui::Node* edit_grid = f.find("grid", "Editable");
    check(edit_grid != nullptr, "an editable grid");
    if (edit_grid != nullptr) {
        check(aria(*edit_grid, "aria-rowcount") == "7" && aria(*edit_grid, "aria-colcount") == "3",
              "six rows plus the header, three columns");
        check(has_class(*edit_grid->parent()->parent(), "tdg-scroll"),
              "the scroll frame class is set");
        ui::Node* body = nullptr;
        for (ui::Node* node : f.by_role("rowgroup", edit_grid)) {
            body = node;
        }
        check(body != nullptr && body->focus_group() == ui::FocusGroup::Grid,
              "the body is a two-dimensional focus group");
        const auto heads = f.by_role("columnheader", edit_grid);
        check(heads.size() == 3 && aria(*heads[0], "aria-colindex") == "1", "three head cells");
        bool header_in_body = false;
        for (ui::Node* head : heads) {
            for (ui::Node* up = head->parent(); up != nullptr; up = up->parent()) {
                header_in_body = header_in_body || up == body;
            }
        }
        check(!header_in_body, "the header is outside the scrolling body (it stays put)");
        check(has_class(*heads[0], "tdg-pin-start"), "the first column is pinned to the start");
        const auto cells = body != nullptr ? f.by_role("gridcell", body) : std::vector<ui::Node*>{};
        check(cells.size() == 18, "six rows of three cells: " + std::to_string(cells.size()));
        bool all_focusable = !cells.empty();
        for (ui::Node* cell : cells) {
            all_focusable = all_focusable && cell->focusable();
        }
        check(all_focusable, "every cell is a focus stop");
        check(f.by_role("row", body).size() == 6 && !f.by_role("row", body)[0]->focusable(),
              "the rows themselves take no focus");

        ui::Node* first = f.find("gridcell", "Ada, editable", edit_grid);
        check(first != nullptr, "the Ada name cell");
        if (first != nullptr) {
            check(f.router.focus_manager().request_focus(first), "focus the first cell");
            f.send(key::kArrowRight);
            check(f.focused_label() == "Team of Ada",
                  "Right moves within the row: " + f.focused_label());
            f.send(key::kArrowDown);
            check(f.focused_label() == "Team of Grace",
                  "Down keeps the column: " + f.focused_label());
            f.send(key::kEnd);
            check(f.focused_label() == "Score of Grace",
                  "End is the row end: " + f.focused_label());
            f.send(key::kArrowRight);
            check(f.focused_label() == "Score of Grace", "Right stops at the row end (no wrap)");
            f.send(key::kHome);
            check(f.focused_label() == "Grace, editable",
                  "Home is the row start: " + f.focused_label());
            f.send(key::kArrowUp);
            f.send(key::kArrowUp);
            check(f.focused_label() == "Ada, editable",
                  "Up stops at the first row: " + f.focused_label());
            f.send(key::kEnd, ui::Modifier::Control);
            check(f.focused_label() == "Score of Barbara",
                  "Ctrl+End is the last cell: " + f.focused_label());
            f.send(key::kHome, ui::Modifier::Control);
            check(f.focused_label() == "Ada, editable",
                  "Ctrl+Home is the first cell: " + f.focused_label());

            // Inline editing: Enter opens a named text box, Escape closes it with no change.
            f.send(key::kEnter);
            ui::Node* editor = f.find_input("Name", edit_grid);
            check(editor != nullptr, "Enter opens the cell editor");
            check(f.find("gridcell", "Ada, editable", edit_grid) == nullptr,
                  "the cell is not a stop while its editor is open");
            if (editor != nullptr) {
                check(f.router.focus_manager().request_focus(editor), "the editor takes focus");
                f.send(key::kArrowRight);
                check(f.router.focus_manager().focused() == editor,
                      "an arrow key stays in the text box (no cell movement)");
                f.send(key::kEscape);
                check(f.find_input("Name", edit_grid) == nullptr, "Escape closes the editor");
                check(f.find("gridcell", "Ada, editable", edit_grid) != nullptr,
                      "and the cell is back with its text");
            }
        }

        // The move handle swaps the Team and Score columns.
        ui::Node* mover = f.find("button", "Move column Team", edit_grid);
        check(mover != nullptr, "a move handle on Team");
        if (mover != nullptr) {
            f.press(*mover, key::kArrowRight);
            const auto moved = f.by_role("columnheader", edit_grid);
            check(moved.size() == 3 && aria(*moved[1], "aria-label") == "Score" &&
                      aria(*moved[2], "aria-label") == "Team" &&
                      aria(*moved[2], "aria-colindex") == "3",
                  "Team moved after Score and the column index follows");
        }
    }

    // Overlays are siblings of the table inside the frame, so search the table's parent.
    ui::Node* none_frame = none->parent();
    ui::Node* busy_frame = busy->parent();
    ui::Node* grid_frame = grid->parent();
    check(f.find("status", "No accounts match", none_frame) != nullptr,
          "the empty grid shows its overlay");
    check(f.find("status", "Loading accounts", busy_frame) != nullptr,
          "the loading grid shows its overlay");
    check(f.find("status", "Loading accounts", none_frame) == nullptr &&
              f.find("status", "No accounts match", busy_frame) == nullptr,
          "each overlay only where it applies");
    check(f.find("status", "Loading", grid_frame) == nullptr &&
              f.find("status", "No rows", grid_frame) == nullptr,
          "a loaded grid with rows has no overlay");

    if (failures != 0) {
        std::cerr << failures << " check(s) failed\n";
        return 1;
    }
    std::cout << "datagrid_runtime: ok\n";
    return 0;
}