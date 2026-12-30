// SPDX-License-Identifier: MIT
//
// Headless interaction test of MenuBar, SplitButton, FloatingActionButton and StatusBar through
// the generated `ShellPage` in the window fixture: roles, names, states, pointer, keyboard, focus
// and disabled behaviour through the real input router. No GPU.

#include "wavec_fixture.hpp"

#include <iostream>
#include <string>
#include <string_view>

namespace {

namespace ui = tessera::ui;
namespace key = tessera::ui::key;
using ui::OverlayLayer;
using wavec::aria;
using wavec::check;
using wavec::is_within;
using Fixture = wavec::PageFixture<gallery::ShellPage>;

// Whether any node under the root paints exactly `text`.
bool shows(Fixture& f, std::string_view text) {
    return f.find([&](const ui::Node& node) {
        return node.paint_data().has_value() && node.paint_data()->text == text;
    }) != nullptr;
}

std::size_t open_menus(Fixture& f) {
    return f.open_in(OverlayLayer::Overlay);
}

ui::Node* menu(Fixture& f, std::string_view label) {
    return f.by_role("menu", label, f.layer(OverlayLayer::Overlay));
}

bool expanded(const ui::Node* node) {
    return node != nullptr && aria(*node, "aria-expanded") == "true";
}

bool focus_in(Fixture& f, const ui::Node* within) {
    return within != nullptr && is_within(f.focused(), within);
}

void settle(Fixture& f) {
    f.frame();
    f.frame();
}

void test_menubar(Fixture& f) {
    ui::Node* bar = f.by_role("menubar", "Application");
    ui::Node* file = f.by_role("menuitem", "File", bar);
    ui::Node* edit = f.by_role("menuitem", "Edit", bar);
    ui::Node* view = f.by_role("menuitem", "View", bar);
    check(bar != nullptr && file != nullptr && edit != nullptr && view != nullptr,
          "menubar: a bar with three titles");
    if (bar == nullptr || file == nullptr || edit == nullptr || view == nullptr) {
        return;
    }
    check(aria(*file, "aria-haspopup") == "menu" && !expanded(file), "menubar: a closed title");
    check(open_menus(f) == 0, "menubar: nothing open at first");

    f.click(*file);
    settle(f);
    check(expanded(file) && open_menus(f) == 1 && menu(f, "File") != nullptr,
          "menubar: a click opens the title's menu");
    check(focus_in(f, menu(f, "File")), "menubar: focus moves into the menu");
    ui::Node* revert = f.by_role("menuitem", "Revert", menu(f, "File"));
    check(revert != nullptr && aria(*revert, "aria-disabled") == "true",
          "menubar: a disabled item says so");
    if (revert != nullptr) {
        f.click(*revert);
        settle(f);
        check(open_menus(f) == 1 && shows(f, "Command 0"),
              "menubar: a disabled item neither acts nor closes");
    }
    ui::Node* open_item = f.by_role("menuitem", "Open", menu(f, "File"));
    if (open_item != nullptr) {
        f.click(*open_item);
    }
    settle(f);
    check(shows(f, "Command 12"), "menubar: an item reports the menu and item positions");
    check(open_menus(f) == 0 && !expanded(file), "menubar: an activation closes the menu");

    f.focus(*file);
    f.key(key::kArrowRight);
    check(f.focused() == edit, "menubar: ArrowRight roves to the next title");
    f.key(key::kArrowRight);
    f.key(key::kArrowRight);
    check(f.focused() == file, "menubar: the roving wraps");
    f.key(key::kEnd);
    check(f.focused() == view, "menubar: End jumps to the last title");
    f.key(key::kHome);
    check(f.focused() == file, "menubar: Home jumps to the first title");

    f.key(key::kArrowDown);
    settle(f);
    check(expanded(file) && focus_in(f, menu(f, "File")), "menubar: ArrowDown opens");
    f.key(key::kArrowRight);
    settle(f);
    check(expanded(edit) && !expanded(file) && open_menus(f) == 1,
          "menubar: ArrowRight in a menu opens the next one");
    check(focus_in(f, menu(f, "Edit")), "menubar: and focus follows into it");
    f.key(key::kArrowLeft);
    settle(f);
    check(expanded(file) && open_menus(f) == 1 && focus_in(f, menu(f, "File")),
          "menubar: ArrowLeft goes back");
    f.key(key::kArrowLeft);
    settle(f);
    check(expanded(view) && focus_in(f, menu(f, "View")), "menubar: ArrowLeft wraps to the last");
    f.key(key::kArrowRight);
    settle(f);
    check(expanded(file) && focus_in(f, menu(f, "File")), "menubar: ArrowRight wraps to the first");
    f.key(key::kArrowRight);
    settle(f);
    f.key(key::kEscape);
    settle(f);
    check(open_menus(f) == 0 && !expanded(edit), "menubar: Escape closes");
    check(f.focused() == edit, "menubar: Escape returns focus to the open menu's title");

    f.key(key::kEnter);
    settle(f);
    check(expanded(edit), "menubar: Enter opens");
    f.key(key::kArrowDown);
    f.key(key::kEnter);
    settle(f);
    check(shows(f, "Command 22") && open_menus(f) == 0, "menubar: Enter activates an item");
    check(f.focused() == edit, "menubar: focus returns to the title after an activation");

    f.click(*file);
    settle(f);
    f.hover(*view);
    settle(f);
    check(expanded(view) && !expanded(file) && open_menus(f) == 1,
          "menubar: hovering another title while one is open switches");
    f.click(*view);
    settle(f);
    check(open_menus(f) == 0, "menubar: a click on the open title closes it");
    f.hover(*edit);
    settle(f);
    check(open_menus(f) == 0, "menubar: hovering opens nothing while all are closed");
    f.click(*file);
    settle(f);
    f.press_at(600.0f, 20.0f);
    settle(f);
    check(open_menus(f) == 0 && !expanded(file), "menubar: a press outside closes");
}

std::string label_of(const ui::Node* node) {
    return node != nullptr ? aria(*node, "aria-label") : std::string("<none>");
}

void focus_is(Fixture& f, std::string_view label, const std::string& what) {
    check(label_of(f.focused()) == label,
          "menubar: " + what + ": focus on " + label_of(f.focused()));
}

void test_menubar_up_tab_typeahead(Fixture& f) {
    ui::Node* file = f.by_role("menuitem", "File", f.by_role("menubar", "Application"));
    if (file == nullptr) {
        check(false, "menubar: the File title");
        return;
    }
    f.focus(*file);
    f.key(key::kArrowUp);
    settle(f);
    check(open_menus(f) == 1, "menubar: ArrowUp opens");
    focus_is(f, "Open", "on the last enabled item");
    f.key(key::kTab);
    settle(f);
    check(open_menus(f) == 0, "menubar: Tab closes the menu");
    f.focus(*file);
    f.key(key::kArrowDown);
    settle(f);
    focus_is(f, "New", "ArrowDown is on the first item after an ArrowUp");
    f.key(key::kEscape);
    settle(f);
    f.text('v');
    focus_is(f, "View", "a letter moves to the title that starts with it");
    f.advance(1.5);
}

void test_menubar_activation(Fixture& f) {
    ui::Node* pin = f.by_role("button", "Pin");
    if (pin == nullptr) {
        check(false, "menubar: a button outside the bar");
        return;
    }
    for (const ui::KeyCode code : {key::kAlt, ui::KeyCode{key::kF1 + 9}}) {
        f.focus(*pin);
        f.key(code);
        focus_is(f, "File", "Alt or F10 goes to the bar");
        f.key(code);
        focus_is(f, "Pin", "and back");
        f.key(code);
        f.key(key::kEscape);
        focus_is(f, "Pin", "Escape goes back too");
        f.key(code);
        f.key(key::kArrowDown);
        settle(f);
        f.key(code);
        settle(f);
        check(open_menus(f) == 0, "menubar: Alt or F10 closes an open menu");
        focus_is(f, "File", "on its title");
        f.key(key::kEscape);
    }
}

void test_submenu(Fixture& f) {
    ui::Node* edit = f.by_role("menuitem", "Edit", f.by_role("menubar", "Application"));
    if (edit == nullptr) {
        check(false, "menubar: the Edit title");
        return;
    }
    const auto open_find = [&] {
        f.focus(*edit);
        f.key(key::kArrowDown);
        settle(f);
        f.key(key::kEnd);
    };
    open_find();
    ui::Node* find = f.by_role("menuitem", "Find", menu(f, "Edit"));
    ui::Node* undo = f.by_role("menuitem", "Undo", menu(f, "Edit"));
    check(find != nullptr && aria(*find, "aria-haspopup") == "menu" && !expanded(find),
          "submenu: a collapsed parent item");
    check(undo != nullptr && aria(*undo, "aria-expanded") != "false",
          "submenu: a leaf item is not collapsed");
    f.key(key::kArrowRight);
    settle(f);
    check(open_menus(f) == 2 && expanded(find), "submenu: ArrowRight opens it");
    focus_is(f, "Find next", "on the first item");
    f.key(key::kArrowDown);
    focus_is(f, "Replace", "Down moves inside");
    f.key(key::kArrowDown);
    focus_is(f, "Find next", "and wraps");
    f.key(key::kArrowLeft);
    settle(f);
    check(open_menus(f) == 1 && !expanded(find) && expanded(edit), "submenu: ArrowLeft closes it");
    focus_is(f, "Find", "back on the parent");
    f.key(key::kEnter);
    settle(f);
    check(open_menus(f) == 2, "submenu: Enter opens it");
    f.key(key::kEscape);
    settle(f);
    check(open_menus(f) == 1 && expanded(edit), "submenu: Escape closes one level");
    f.key(key::kArrowRight);
    settle(f);
    f.key(key::kArrowDown);
    f.key(key::kEnter);
    settle(f);
    check(shows(f, "Command 232"), "submenu: an item reports menu, item and sub-item");
    check(open_menus(f) == 0, "submenu: an activation closes every level");
    focus_is(f, "Edit", "after a submenu activation");

    open_find();
    settle(f);
    check(open_menus(f) == 1, "submenu: closed when its menu opens again");
    f.key(key::kArrowRight);
    settle(f);
    f.key(key::kArrowRight);
    settle(f);
    check(open_menus(f) == 1 && menu(f, "View") != nullptr,
          "submenu: ArrowRight on a leaf goes to the next menu");
    f.key(key::kEscape);
    settle(f);

    open_find();
    f.key(key::kArrowRight);
    settle(f);
    ui::Node* next = f.by_role("menuitem", "Find next", f.layer(OverlayLayer::Overlay));
    if (next != nullptr) {
        f.click(*next);
    }
    settle(f);
    check(shows(f, "Command 231") && open_menus(f) == 0, "submenu: a click on an item");

    open_find();
    f.key(key::kArrowRight);
    settle(f);
    f.key(ui::KeyCode{key::kF1 + 9});
    settle(f);
    check(open_menus(f) == 0, "submenu: F10 closes every level");
    focus_is(f, "Edit", "on the title");
}

void test_menubar_rtl() {
    Fixture f(700.0f);
    f.root().set_class_name(std::string(f.root().class_name()) + " g-rtl");
    f.advance(0.1);
    ui::Node* bar = f.by_role("menubar", "Application");
    ui::Node* file = f.by_role("menuitem", "File", bar);
    ui::Node* edit = f.by_role("menuitem", "Edit", bar);
    if (file == nullptr || edit == nullptr) {
        check(false, "menubar rtl: the titles");
        return;
    }
    check(file->world_bounds().x > edit->world_bounds().x, "menubar rtl: the bar is mirrored");
    f.focus(*file);
    f.key(key::kArrowLeft);
    focus_is(f, "Edit", "rtl ArrowLeft is the next title");
    f.key(key::kArrowDown);
    settle(f);
    f.key(key::kEnd);
    f.key(key::kArrowLeft);
    settle(f);
    check(open_menus(f) == 2, "menubar rtl: ArrowLeft opens a submenu");
    f.key(key::kArrowRight);
    settle(f);
    check(open_menus(f) == 1 && expanded(edit), "menubar rtl: ArrowRight closes it");
    f.key(key::kArrowRight);
    settle(f);
    check(expanded(file), "menubar rtl: ArrowRight in a menu is the previous menu");
}

void test_split_button(Fixture& f) {
    ui::Node* group = f.by_role("group", "Save");
    ui::Node* primary = f.by_role("button", "Save", group);
    ui::Node* toggle = f.by_role("button", "Save options", group);
    check(group != nullptr && primary != nullptr && toggle != nullptr,
          "split: a group of an action and a toggle");
    if (primary == nullptr || toggle == nullptr) {
        return;
    }
    check(aria(*toggle, "aria-haspopup") == "menu" && !expanded(toggle), "split: a closed toggle");
    f.click(*primary);
    check(shows(f, "Saves 1, choice none") && open_menus(f) == 0,
          "split: the action runs and opens nothing");
    f.focus(*primary);
    f.key(key::kEnter);
    f.key(key::kSpace);
    check(shows(f, "Saves 3, choice none"), "split: Enter and Space run the action");

    f.click(*toggle);
    settle(f);
    check(expanded(toggle) && menu(f, "Save options") != nullptr, "split: the toggle opens a menu");
    ui::Node* all = f.by_role("menuitem", "Save all", menu(f, "Save options"));
    if (all != nullptr) {
        f.click(*all);
    }
    settle(f);
    check(shows(f, "Saves 3, choice save all") && open_menus(f) == 0,
          "split: a choice reports and closes");

    f.focus(*toggle);
    f.key(key::kArrowDown);
    settle(f);
    check(focus_in(f, menu(f, "Save options")), "split: ArrowDown opens with focus inside");
    f.key(key::kEscape);
    settle(f);
    check(open_menus(f) == 0 && f.focused() == toggle, "split: Escape returns focus to the toggle");

    ui::Node* publish = f.by_role("group", "Publish");
    ui::Node* off = f.by_role("button", "Publish", publish);
    ui::Node* off_toggle = f.by_role("button", "More options", publish);
    check(off != nullptr && off_toggle != nullptr && aria(*off, "aria-disabled") == "true" &&
              aria(*off_toggle, "aria-disabled") == "true",
          "split: disabled disables both halves");
    if (off != nullptr && off_toggle != nullptr) {
        f.click(*off);
        f.click(*off_toggle);
        settle(f);
        check(shows(f, "Saves 3, choice save all") && open_menus(f) == 0,
              "split: a disabled one does nothing");
    }
}

void test_fab(Fixture& f) {
    ui::Node* pin = f.by_role("button", "Pin");
    ui::Node* upload = f.by_role("button", "Upload");
    ui::Node* remove = f.by_role("button", "Delete");
    ui::Node* find = f.by_role("button", "Find");
    check(pin != nullptr && upload != nullptr && remove != nullptr && find != nullptr,
          "fab: four buttons named by their labels");
    if (pin == nullptr || upload == nullptr || remove == nullptr || find == nullptr) {
        return;
    }
    check(shows(f, "Upload") && !shows(f, "Find"), "fab: only the extended one shows its label");
    f.click(*find);
    check(shows(f, "Added 1"), "fab: a click presses");
    f.focus(*pin);
    f.key(key::kEnter);
    f.key(key::kSpace);
    check(shows(f, "Added 21"), "fab: Enter and Space press");
    f.click(*upload);
    check(shows(f, "Added 121"), "fab: the extended one presses");
    check(aria(*remove, "aria-disabled") == "true", "fab: disabled says so");
    f.click(*remove);
    f.focus(*remove);
    f.key(key::kEnter);
    check(shows(f, "Added 121"), "fab: a disabled one never presses");

    ui::Node* stage = f.by_class("g-stage");
    check(stage != nullptr, "fab: the stage");
    if (stage != nullptr) {
        const auto box = stage->world_bounds();
        const auto at = find->world_bounds();
        const float right = box.x + box.width - (at.x + at.width);
        const float bottom = box.y + box.height - (at.y + at.height);
        check(right > 0.0f && right < 32.0f && bottom > 0.0f && bottom < 32.0f,
              "fab: bottom-end pins it to the corner: " + std::to_string(right) + " " +
                  std::to_string(bottom));
        check(at.width == at.height, "fab: a plain one is round");
    }
}

void test_status_bar(Fixture& f) {
    ui::Node* bar = f.by_role("group", "Editor status");
    check(bar != nullptr, "status: a named bar");
    if (bar == nullptr) {
        return;
    }
    check(f.by_role("status", "Ran 22", bar) != nullptr, "status: the message is a status region");
    check(f.by_role("group", "Line 3, column 7", bar) != nullptr,
          "status: a static item takes its label");
    check(f.by_role("group", "2 problems", bar) != nullptr, "status: else its text names it");
    ui::Node* branch = f.by_role("button", "Branch main", bar);
    ui::Node* encoding = f.by_role("button", "UTF-8", bar);
    check(branch != nullptr && encoding != nullptr, "status: pressable items are buttons");
    if (branch == nullptr || encoding == nullptr) {
        return;
    }
    f.click(*branch);
    f.focus(*branch);
    f.key(key::kEnter);
    check(shows(f, "Picks 2"), "status: pointer and keyboard press an item");
    check(aria(*encoding, "aria-disabled") == "true", "status: a disabled item says so");
    f.click(*encoding);
    check(shows(f, "Picks 2"), "status: a disabled item never presses");
}

} // namespace

int main() {
    Fixture f(700.0f);
    if (!f.ok()) {
        std::cerr << "FAIL: the fixture builds\n";
        return 1;
    }
    test_menubar(f);
    test_split_button(f);
    test_fab(f);
    test_status_bar(f);
    {
        Fixture keys(700.0f);
        test_menubar_up_tab_typeahead(keys);
        test_menubar_activation(keys);
    }
    {
        Fixture submenus(700.0f);
        test_submenu(submenus);
    }
    test_menubar_rtl();
    if (wavec::failures != 0) {
        std::cerr << wavec::failures << " check(s) failed\n";
        return 1;
    }
    std::cout << "shell_runtime: ok\n";
    return 0;
}
