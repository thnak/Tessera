// SPDX-License-Identifier: MIT
//
// `Sortable` and `Kanban` through the real input router, on the gallery's SortablePage: names and
// disabled states, a pointer drag, the keyboard lift (Space, arrows, Space, Escape), the move
// buttons, the announcement text and the focus of a card moved to another column.

#include "SortablePage.hpp"
#include "harness.hpp"

#include <string>
#include <string_view>

namespace {

namespace ui = tessera::ui;
namespace key = tessera::ui::key;
using library_behaviour::aria;
using library_behaviour::check;
using library_behaviour::check_eq;
using library_behaviour::has_class;
using library_behaviour::text_of;
using Fixture = library_behaviour::Fixture<librarysortable::SortablePage>;

// The names of the items of the list called `label`, in order.
std::string order(Fixture& f, std::string_view label) {
    ui::Node* const list = f.by("list", label);
    std::string out;
    if (list == nullptr) {
        return "<no list>";
    }
    for (ui::Node* item : f.all([&](const ui::Node& at) {
             for (const ui::Node* up = at.parent(); up != nullptr; up = up->parent()) {
                 if (up == list) {
                     return at.role() == "listitem";
                 }
             }
             return false;
         })) {
        out += (out.empty() ? "" : ",") + aria(item, "aria-label");
    }
    return out;
}

bool shows(Fixture& f, std::string_view text) {
    return !f.all([&](const ui::Node& at) {
                 return at.paint_data().has_value() && at.paint_data()->text == text;
             }).empty();
}

void pointer(Fixture& f, ui::InputEventType type, float x, float y) {
    ui::InputEvent event;
    event.type = type;
    event.x = x;
    event.y = y;
    event.pointer_id = 1;
    event.button = ui::PointerButton::Left;
    event.is_primary = true;
    f.send(event);
}

// A mouse drag from the left part of `from` (clear of the buttons) to the left part of `to`.
void drag(Fixture& f, ui::Node* from, ui::Node* to) {
    check(from != nullptr && to != nullptr, "drag: both ends exist");
    if (from == nullptr || to == nullptr) {
        return;
    }
    const auto a = from->world_bounds();
    const auto b = to->world_bounds();
    pointer(f, ui::InputEventType::PointerDown, a.x + 12.0f, a.y + 8.0f);
    pointer(f, ui::InputEventType::PointerMove, b.x + 12.0f, b.y + 8.0f);
    pointer(f, ui::InputEventType::PointerUp, b.x + 12.0f, b.y + 8.0f);
    f.settle();
}

ui::Node* row(Fixture& f, std::string_view label) {
    return f.by("listitem", label);
}

void test_sortable_contract(Fixture& f) {
    check_eq(order(f, "Release steps"),
             "Plan the release,Build the installer,Run the tests,Ship it", "sortable: the order");
    check_eq(aria(f.by("button", "Move up Plan the release"), "aria-disabled"), "true",
             "sortable: the first row cannot move up");
    check_eq(aria(f.by("button", "Move down Ship it"), "aria-disabled"), "true",
             "sortable: the last row cannot move down");
    check(row(f, "Plan the release") != nullptr && row(f, "Plan the release")->focusable(),
          "sortable: a row is a Tab stop");
    check_eq(order(f, "Empty list"), "", "sortable: an empty list");
    check(shows(f, "No items yet"), "sortable: the empty state");
}

void test_sortable_pointer(Fixture& f) {
    ui::Node* const plan = row(f, "Plan the release");
    drag(f, plan, row(f, "Run the tests"));
    check_eq(order(f, "Release steps"),
             "Build the installer,Run the tests,Plan the release,Ship it",
             "sortable: a dragged row takes the target's place");
    check(row(f, "Plan the release") == plan, "sortable: the keyed row kept its node");
    check(shows(f, "Last move: row 1 to 3"), "sortable: onMove reports the positions");
    check(!has_class(*plan, "tsrt-drag"), "sortable: the drop ends the lifted look");
    check(shows(f, "Moved Plan the release to position 3 of 4"), "sortable: the announcement");
    drag(f, row(f, "Ship it"), row(f, "Build the installer"));
    check_eq(order(f, "Release steps"),
             "Ship it,Build the installer,Run the tests,Plan the release", "sortable: and upwards");
}

// The looks of a drag in progress: the lifted row and the place under the pointer.
void test_sortable_mid_drag(Fixture& f) {
    ui::Node* const from = row(f, "Ship it");
    ui::Node* const to = row(f, "Run the tests");
    check(from != nullptr && to != nullptr, "sortable: both rows");
    if (from == nullptr || to == nullptr) {
        return;
    }
    const auto a = from->world_bounds();
    const auto b = to->world_bounds();
    pointer(f, ui::InputEventType::PointerDown, a.x + 12.0f, a.y + 8.0f);
    pointer(f, ui::InputEventType::PointerMove, b.x + 12.0f, b.y + 8.0f);
    f.settle();
    check(has_class(*from, "tsrt-drag"), "sortable: the lifted row is marked");
    check(has_class(*to, "tsrt-over"), "sortable: the place under the pointer is marked");
    pointer(f, ui::InputEventType::PointerCancel, b.x + 12.0f, b.y + 8.0f);
    f.settle();
    check(!has_class(*from, "tsrt-drag") && !has_class(*to, "tsrt-over"),
          "sortable: a cancel clears both marks");
}

void test_sortable_keyboard(Fixture& f) {
    ui::Node* const ship = row(f, "Ship it");
    f.focus(ship);
    f.press(key::kSpace);
    check(ship != nullptr && has_class(*ship, "tsrt-drag"),
          "sortable: Space lifts the row: " +
              std::string(ship == nullptr ? "" : ship->class_name()));
    f.press(key::kArrowDown);
    f.press(key::kArrowDown);
    f.press(key::kSpace);
    check_eq(order(f, "Release steps"),
             "Build the installer,Run the tests,Ship it,Plan the release",
             "sortable: Space, two arrows, Space moves two places");
    check(f.focused() == ship, "sortable: the moved row keeps the focus");
    f.press(key::kSpace);
    f.press(key::kArrowUp);
    f.press(key::kEnter);
    check_eq(order(f, "Release steps"),
             "Build the installer,Ship it,Run the tests,Plan the release",
             "sortable: an arrow up and Enter move one place up");
    f.press(key::kSpace);
    f.press(key::kArrowDown);
    f.press(key::kEscape);
    check_eq(order(f, "Release steps"),
             "Build the installer,Ship it,Run the tests,Plan the release",
             "sortable: Escape cancels");
    check(ship != nullptr && !has_class(*ship, "tsrt-drag"), "sortable: and ends the lift");
}

void test_sortable_buttons(Fixture& f) {
    f.click(f.by("button", "Move down Build the installer"));
    check_eq(order(f, "Release steps"),
             "Ship it,Build the installer,Run the tests,Plan the release",
             "sortable: a button moves one place");
    ui::Node* const up = f.by("button", "Move up Run the tests");
    f.focus(up);
    f.press(key::kSpace);
    check_eq(order(f, "Release steps"),
             "Ship it,Run the tests,Build the installer,Plan the release",
             "sortable: Space on a button presses it instead of lifting the row");
    f.click(f.by("button", "Move up Ship it"));
    check_eq(order(f, "Release steps"),
             "Ship it,Run the tests,Build the installer,Plan the release",
             "sortable: a disabled button moves nothing");
    check(shows(f, "Moved Run the tests to position 2 of 4"), "sortable: a button announces");
}

void test_sortable_disabled(Fixture& f) {
    ui::Node* const sign = row(f, "Sign the build");
    drag(f, sign, row(f, "Tag the commit"));
    f.click(f.by("button", "Move down Sign the build"));
    f.focus(sign);
    f.press(key::kSpace);
    f.press(key::kArrowDown);
    f.press(key::kSpace);
    check_eq(order(f, "Locked steps"), "Sign the build,Tag the commit",
             "sortable: a disabled list cannot be reordered");
}

void test_kanban_pointer(Fixture& f) {
    check_eq(order(f, "To do"), "Write docs,Fix login", "kanban: the first column");
    check_eq(order(f, "Doing"), "Add search", "kanban: the second column");
    check(shows(f, "No cards") && shows(f, "To do (2)"), "kanban: counts and the empty column");
    check_eq(aria(f.by("button", "Move Write docs to previous column"), "aria-disabled"), "true",
             "kanban: no column before the first");

    drag(f, row(f, "Write docs"), row(f, "Fix login"));
    check_eq(order(f, "To do"), "Fix login,Write docs",
             "kanban: a card dragged down its column takes the target's place");
    drag(f, row(f, "Write docs"), row(f, "Add search"));
    check_eq(order(f, "Doing"), "Write docs,Add search",
             "kanban: a card dropped on another column's card goes before it");
    check_eq(order(f, "To do"), "Fix login", "kanban: and leaves its column");
    check(shows(f, "Last move: a to doing before c"), "kanban: onMove names card, column, before");
    check(shows(f, "Moved Write docs to Doing"), "kanban: the announcement");

    ui::Node* const done_end =
        f.all([](const ui::Node& at) { return aria(&at, "aria-label") == "End of Done"; }).front();
    drag(f, row(f, "Add search"), done_end);
    check_eq(order(f, "Done"), "Add search",
             "kanban: the end zone takes a card into an empty column");
}

void test_kanban_keyboard(Fixture& f) {
    // To do: Fix login; Doing: Write docs; Done: Add search.
    f.focus(row(f, "Fix login"));
    f.press(key::kSpace);
    f.press(key::kArrowDown); // the end of its own column
    f.press(key::kArrowDown); // before "Write docs"
    f.press(key::kSpace);
    check_eq(order(f, "Doing"), "Fix login,Write docs", "kanban: the keyboard crosses columns");
    check_eq(f.at(), "Fix login", "kanban: the moved card keeps the focus in its new column");

    f.press(key::kSpace);
    f.press(key::kArrowDown);
    f.press(key::kEscape);
    check_eq(order(f, "Doing"), "Fix login,Write docs", "kanban: Escape cancels");
}

void test_kanban_buttons(Fixture& f) {
    f.click(f.by("button", "Move Fix login down"));
    check_eq(order(f, "Doing"), "Write docs,Fix login", "kanban: down one place");
    f.click(f.by("button", "Move Fix login up"));
    check_eq(order(f, "Doing"), "Fix login,Write docs", "kanban: up one place");
    ui::Node* next = f.by("button", "Move Write docs to next column");
    f.focus(next);
    f.press(key::kEnter);
    check_eq(order(f, "Done"), "Add search,Write docs", "kanban: to the next column, at the end");
    check_eq(f.at(), "Write docs", "kanban: focus follows the card");
    f.click(f.by("button", "Move Write docs to previous column"));
    check_eq(order(f, "Doing"), "Fix login,Write docs", "kanban: and back");
    f.click(f.by("button", "Move Write docs down"));
    check_eq(order(f, "Doing"), "Fix login,Write docs", "kanban: the last card cannot go down");
}

} // namespace

int main() {
    Fixture f{"sortable.css", "kanban.css", "visually-hidden.css"};
    test_sortable_contract(f);
    test_sortable_pointer(f);
    test_sortable_mid_drag(f);
    test_sortable_keyboard(f);
    test_sortable_buttons(f);
    test_sortable_disabled(f);
    test_kanban_pointer(f);
    test_kanban_keyboard(f);
    test_kanban_buttons(f);
    return library_behaviour::failures == 0 ? 0 : 1;
}
