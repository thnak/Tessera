// SPDX-License-Identifier: MIT

// Headless behavior test of TreeTable, PropertyGrid and Masonry
// (docs/specs/components/{TreeTable,PropertyGrid,Masonry}.md), through the generated
// `DataViewsPage`: roles and states, expand and collapse by pointer and key, selection and roving
// focus, the windowed long tree, editors with reset and collapsible categories, and the shortest
// lane placement. Laid out over the gallery sheets; input through the real `InputRouter`. No GPU.

#include "tessera/ui/accessibility/a11y_tree.hpp"
#include "tessera/ui/paint/paint_pass.hpp"
#include "wavec_fixture.hpp"

#include <iostream>
#include <string>
#include <string_view>

namespace {

namespace ui = wavec::ui;
namespace key = tessera::ui::key;
using wavec::aria;
using wavec::check;
using Fixture = wavec::PageFixture<gallery::DataViewsPage>;

std::string rows_of(Fixture& f, std::string_view grid) {
    std::string names;
    ui::Node* table = f.by_role("treegrid", grid);
    for (ui::Node* node : f.all([](const ui::Node& n) { return n.role() == "row"; }, table)) {
        const std::string name = aria(*node, "aria-label");
        if (name != "<absent>") {
            names += name + " ";
        }
    }
    return names;
}

// The named row, re-read after every step: a re-render may replace nodes. Missing rows count as a
// failure and yield the root so the following checks fail instead of crashing.
ui::Node& row(Fixture& f, std::string_view name) {
    ui::Node* found = f.by_role("row", name);
    check(found != nullptr, "a row named " + std::string(name));
    return found != nullptr ? *found : f.root();
}

void check_tree(Fixture& f) {
    check(rows_of(f, "Project files") == "src ui main.cpp docs README.md ",
          "the visible rows: " + rows_of(f, "Project files"));
    check(aria(row(f, "src"), "aria-expanded") == "true" &&
              aria(row(f, "src"), "aria-level") == "1",
          "src is an open level 1 row");
    check(aria(row(f, "ui"), "aria-level") == "2" && aria(row(f, "ui"), "aria-expanded") == "false",
          "ui is a closed level 2 row");
    check(aria(row(f, "main.cpp"), "aria-expanded") == "<absent>", "a leaf has no aria-expanded");

    // Right opens a closed row, Left closes it, and neither does anything twice.
    f.focus(row(f, "ui"));
    f.key(key::kArrowRight);
    check(f.by_role("row", "view.cpp") != nullptr && aria(row(f, "view.cpp"), "aria-level") == "3",
          "ArrowRight opens ui");
    f.key(key::kArrowRight);
    check(aria(row(f, "ui"), "aria-expanded") == "true", "a second ArrowRight keeps it open");
    f.key(key::kArrowDown);
    check(f.focused() == &row(f, "view.cpp"), "ArrowDown moves to the child");
    f.key(key::kArrowUp);
    f.key(key::kArrowLeft);
    check(f.by_role("row", "view.cpp") == nullptr, "ArrowLeft closes ui");

    f.key(key::kSpace);
    check(aria(row(f, "ui"), "aria-selected") == "true", "Space selects the focused row");
    f.key(key::kEnter);
    check(f.find([](const ui::Node& n) {
        return n.paint_data().has_value() && n.paint_data()->text == "Opened row 2";
    }) != nullptr,
          "Enter activates the row");

    // The twisty toggles without selecting; a click on the row selects without toggling.
    ui::Node* twisty = f.by_role("button", "Expand docs");
    check(twisty != nullptr && !twisty->focusable(), "the twisty is named and not a tab stop");
    if (twisty != nullptr) {
        f.click(*twisty);
        check(f.by_role("row", "index.md") != nullptr, "the twisty opens docs");
        check(aria(row(f, "docs"), "aria-selected") == "false", "and does not select it");
        check(f.by_role("button", "Collapse docs") != nullptr, "the twisty renames");
    }
    f.click(row(f, "docs"));
    check(aria(row(f, "docs"), "aria-selected") == "true" &&
              aria(row(f, "docs"), "aria-expanded") == "true",
          "a row click selects and keeps expansion");

    const auto long_rows = f.all(
        [](const ui::Node& n) {
            return n.role() == "row" && aria(n, "aria-label").starts_with("entry-");
        },
        f.by_role("treegrid", "Build output"));
    check(!long_rows.empty() && long_rows.size() < 40,
          "the long tree is windowed: " + std::to_string(long_rows.size()));
}

class WindowStyles final : public tessera::ui::a11y::StyleProvider {
public:
    explicit WindowStyles(Fixture& fixture)
        : styles_(fixture.styles()) {}
    [[nodiscard]] tessera::ui::style::ComputedStyle compute(const ui::Node& node) override {
        return styles_.compute(node);
    }

private:
    tessera::ui::paint::StyleProvider& styles_;
};

// What a platform bridge is given for the generated TreeTable: the treegrid with its table counts
// and each row's depth.
void check_snapshot(Fixture& f) {
    namespace a11y = tessera::ui::a11y;
    ui::Node* table = f.by_role("treegrid", "Project files");
    check(table != nullptr, "a treegrid named Project files");
    if (table == nullptr) {
        return;
    }
    WindowStyles styles(f);
    a11y::A11ySnapshot snapshot;
    (void)a11y::build_a11y_tree(*table, styles, snapshot);
    check(!snapshot.nodes.empty() && snapshot.nodes.front().role == a11y::Role::TreeGrid,
          "the snapshot root is a treegrid");
    std::string levels;
    for (const a11y::A11yNode& node : snapshot.nodes) {
        if (node.role == a11y::Role::Row && node.level() != 0) {
            levels += std::string(a11y::name_of(node)) + ":" + std::to_string(node.level()) + " ";
        }
    }
    check(levels == "src:1 ui:2 main.cpp:2 docs:1 index.md:2 README.md:1 ",
          "the rows carry their depth: " + levels);
    check(!snapshot.nodes.empty() && snapshot.nodes.front().table().column_count == 3,
          "three columns");
}

void check_properties(Fixture& f) {
    ui::Node* grid = f.by_role("group", "Inspector");
    check(grid != nullptr, "the grid is a named group");
    ui::Node* general = f.by_role("button", "General", grid);
    check(general != nullptr && aria(*general, "aria-expanded") == "true", "General is open");
    ui::Node* layout = f.by_role("button", "Layout", grid);
    check(layout != nullptr && aria(*layout, "aria-expanded") == "false", "Layout starts closed");

    check(f.by_role("button", "Reset Visible", grid) == nullptr, "no reset on a default value");
    ui::Node* toggle = f.by_role("switch", "Visible", grid);
    check(toggle != nullptr, "the editor is named as the property");
    if (toggle != nullptr) {
        f.focus(*toggle);
        f.key(key::kSpace);
        check(aria(*toggle, "aria-checked") == "false", "Space flips the switch");
        ui::Node* reset = f.by_role("button", "Reset Visible", grid);
        check(reset != nullptr, "a changed property offers reset");
        if (reset != nullptr) {
            f.focus(*reset);
            f.key(key::kEnter);
            check(aria(*toggle, "aria-checked") == "true", "reset restores the value");
        }
    }
    ui::Node* title = f.find(
        [](const ui::Node& n) { return n.focusable() && aria(n, "aria-label") == "Title"; }, grid);
    check(title != nullptr, "a text editor named Title");
    if (title != nullptr) {
        f.focus(*title);
        f.edit_text("X");
        check(f.by_role("button", "Reset Title", grid) != nullptr, "typing marks Title");
    }
    if (layout != nullptr) {
        f.focus(*layout);
        f.key(key::kEnter);
        check(aria(*layout, "aria-expanded") == "true", "Enter opens Layout");
        ui::Node* center = f.by_role("radio", "Center", grid);
        check(center != nullptr, "the segmented editor is shown");
        if (center != nullptr) {
            f.click(*center);
            check(aria(*center, "aria-checked") == "true", "a click picks Center");
        }
    }
    if (general != nullptr) {
        f.click(*general);
        check(aria(*general, "aria-expanded") == "false", "a click closes General");
        check(title == nullptr || f.focused() != title, "and its editors are left");
    }
}

void check_masonry(Fixture& f) {
    ui::Node* wall = f.by_class("tmas");
    check(wall != nullptr, "a masonry box");
    if (wall == nullptr) {
        return;
    }
    const auto cards = f.all([](const ui::Node& n) { return wavec::has_class(n, "tcard"); }, wall);
    check(cards.size() == 5, "five cards: " + std::to_string(cards.size()));
    if (cards.size() != 5) {
        return;
    }
    const auto box = [](const ui::Node* n) { return n->bounds(); };
    check(box(cards[0]).y == box(cards[1]).y && box(cards[1]).y == box(cards[2]).y &&
              box(cards[0]).x < box(cards[1]).x && box(cards[1]).x < box(cards[2]).x,
          "the first three cards open the three lanes");
    // The fourth takes the shortest lane (the first, one line tall), not the next one in order.
    check(box(cards[3]).x == box(cards[0]).x && box(cards[3]).y > box(cards[0]).y &&
              box(cards[3]).y < box(cards[1]).y + box(cards[1]).height,
          "the fourth card stacks under the shortest lane");
    check(box(cards[4]).x == box(cards[2]).x, "the fifth card takes the next shortest lane");
}

} // namespace

int main() {
    Fixture f(1400.0f);
    check(f.ok(), "the page mounts with the gallery sheets");
    if (f.ok()) {
        check_tree(f);
        check_snapshot(f);
        check_properties(f);
        check_masonry(f);
    }
    if (wavec::failures != 0) {
        std::cerr << wavec::failures << " failure(s)\n";
        return 1;
    }
    std::cout << "data views ok\n";
    return 0;
}
