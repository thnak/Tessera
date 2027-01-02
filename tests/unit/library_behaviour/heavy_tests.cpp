// SPDX-License-Identifier: MIT
//
// Behaviour of the heavily used interactive components: Tabs, Menu, Select, Popover and Dialog
// (component-library.md section 4 and their docs/specs/components pages). Tree is in the content
// suite and DataGrid in `gallery_datagrid_runtime`.

#include "HeavyPage.hpp"
#include "activation.hpp"

namespace {

using namespace library_behaviour;
using Page = Fixture<libbehaviour::HeavyPage>;

Page make() {
    return Page{"button.css", "spinner.css", "tabs.css",  "menu.css",
                "select.css", "popover.css", "dialog.css"};
}

void press_outside(Page& f) {
    f.click_at(790.0f, 2390.0f);
}

std::string selected(Page& f) {
    std::string out;
    for (const char* name : {"One", "Two", "Three", "Four"}) {
        out += aria(f.by("tab", name), "aria-selected") == "true" ? name : "";
    }
    return out;
}

void test_tabs() {
    Page f = make();
    ui::Node* list = f.by("tablist", "Views");
    check_eq(aria(list, "aria-orientation"), "horizontal", "Tabs: orientation");
    check(f.by("tabpanel", "Panel") != nullptr, "TabPanel: named by label");
    check_eq(selected(f), "Two", "Tab: the caller's selection is aria-selected");
    check_eq(aria(f.by("tab", "Three"), "aria-disabled"), "true", "Tab: disabled");

    // Tab enters a roving group at its first or last-focused item, not at the selected tab: the
    // engine has no selected-item stop (docs/specs/components/Tabs.md section 9).
    f.focus(f.by("tab", "Two"));
    // Arrows move and select (the WAI-ARIA automatic activation); Home and End only move.
    f.press(key::kArrowRight);
    check_eq(f.at(), "Four", "Tabs: Right skips the disabled tab");
    check_eq(selected(f), "Four", "Tabs: an arrow selects");
    f.press(key::kArrowRight);
    check_eq(f.at(), "One", "Tabs: Right wraps");
    check_eq(selected(f), "One", "Tabs: the wrap selects");
    f.press(key::kEnd);
    check_eq(f.at(), "Four", "Tabs: End");
    check_eq(selected(f), "One", "Tabs: End does not select");
    f.press(key::kEnter);
    check_eq(selected(f), "Four", "Tabs: Enter selects");
    f.press(key::kHome);
    check_eq(f.at(), "One", "Tabs: Home");
    f.press(key::kSpace);
    check_eq(selected(f), "One", "Tabs: Space selects");
    f.tab();
    check_eq(f.at(), "Actions", "Tabs: one Tab stop");
    f.click(f.by("tab", "Two"));
    check_eq(selected(f), "Two", "Tabs: a click selects");
    f.click(f.by("tab", "Three"));
    check_eq(selected(f), "Two", "Tabs: a disabled tab does not select");
}

void test_menu() {
    Page f = make();
    ui::Node* trigger = f.by("button", "Actions");
    check_eq(aria(trigger, "aria-expanded"), "false", "Menu: starts closed");
    check_eq(aria(trigger, "aria-haspopup"), "menu", "Menu: haspopup");
    f.click(trigger);
    check(f.open_overlays() == 1 && f.by("menu", "Actions") != nullptr, "Menu: click opens");
    f.click(f.by("button", "Actions"));
    check(f.open_overlays() == 0, "Menu: a second click closes");

    f.focus(f.by("button", "Actions"));
    f.press(key::kEnter);
    check_eq(f.at(), "Open", "Menu: Enter opens with focus on the first item");
    f.press(key::kEscape);
    check_eq(f.at(), "Actions", "Menu: Escape restores focus");
    f.press(key::kArrowDown);
    check_eq(f.at(), "Open", "Menu: ArrowDown opens");
    f.press(key::kArrowDown);
    check_eq(f.at(), "Share", "Menu: Down skips the disabled item");
    f.press(key::kEnd);
    check_eq(f.at(), "Print", "Menu: End");
    f.type(U's');
    check_eq(f.at(), "Share", "Menu: typeahead");

    f.press(key::kArrowRight);
    check(f.open_overlays() == 2, "Menu: ArrowRight opens the submenu");
    check_eq(f.at(), "Email", "Menu: focus moves into the submenu");
    f.press(key::kArrowDown);
    check_eq(f.at(), "Link", "Menu: arrows rove in the submenu");
    f.press(key::kArrowLeft);
    check(f.open_overlays() == 1, "Menu: ArrowLeft closes the submenu only");
    check_eq(f.at(), "Share", "Menu: focus returns to the parent item");
    f.press(key::kEnter);
    check_eq(f.at(), "Email", "Menu: Enter opens the submenu");
    f.press(key::kEscape);
    check(f.open_overlays() == 1, "Menu: Escape closes one level");
    check_eq(f.at(), "Share", "Menu: Escape returns to the parent item");
    f.press(key::kArrowRight);
    (void)f.calls();
    f.press(key::kEnter);
    check_eq(f.calls(), "email;", "Menu: a submenu entry selects once");
    // The parent stays open: no context reaches a slot child's Menu (Menu.md section 9).
    check(f.open_overlays() == 1, "Menu: a submenu entry closes the submenu");
    check_eq(f.at(), "Share", "Menu: focus returns to the parent item");
    f.press(key::kEscape);
    check(f.open_overlays() == 0, "Menu: Escape closes the menu");
    check_eq(f.at(), "Actions", "Menu: focus returns to the trigger");

    f.press(key::kEnter);
    f.press(key::kEnter);
    check_eq(f.calls(), "open;", "Menu: Enter on an item selects once");
    check(f.open_overlays() == 0, "Menu: a selection closes");

    f.click(f.by("button", "Actions"));
    f.click(f.by("menuitem", "Delete"));
    check(f.open_overlays() == 1, "Menu: a disabled item leaves it open");
    check_eq(f.calls(), "", "Menu: a disabled item calls nothing");
    f.click(f.by("menuitem", "Print"));
    check_eq(f.calls(), "print;", "Menu: a click selects");
    f.click(f.by("button", "Actions"));
    press_outside(f);
    check(f.open_overlays() == 0, "Menu: an outside press closes");

    ui::Node* locked = f.by("button", "Locked menu");
    check_eq(aria(locked, "aria-disabled"), "true", "disabled Menu");
    f.click(locked);
    f.focus(f.by("button", "Locked menu"));
    f.press(key::kEnter);
    f.press(key::kArrowDown);
    check(f.open_overlays() == 0, "a disabled Menu never opens");
}

void test_select() {
    Page f = make();
    ui::Node* trigger = f.by("button", "Fruit");
    check_eq(aria(trigger, "aria-haspopup"), "listbox", "Select: haspopup");
    check_eq(aria(trigger, "aria-expanded"), "false", "Select: closed");
    check_eq(text_of(trigger), "Select|v", "Select: placeholder while unset");
    check_eq(text_of(trigger->parent()), "Fruit|Select|v", "Select: the label shows");
    f.focus(trigger);
    f.press(key::kArrowDown);
    check(f.open_overlays() == 1 && f.by("listbox", "Fruit") != nullptr, "Select: ArrowDown opens");
    check_eq(f.at(), "Apple", "Select: focus enters the listbox");
    f.press(key::kArrowDown);
    check_eq(f.at(), "Cherry", "Select: Down skips the disabled option");
    (void)f.calls();
    f.press(key::kEnter);
    check_eq(f.calls(), "fruit3;", "Select: onChange once with the position");
    check(f.open_overlays() == 0, "Select: choosing closes");
    check_eq(f.at(), "Fruit", "Select: focus returns");
    check_eq(text_of(f.by("button", "Fruit")), "Cherry|v", "Select: the value is shown");

    f.press(key::kArrowUp);
    check(f.open_overlays() == 1, "Select: ArrowUp opens");
    check_eq(f.at(), "Apple", "Select: focus opens on the first option (Select.md section 9)");
    check_eq(aria(f.by("option", "Cherry"), "aria-selected"), "true", "Select: aria-selected");
    f.press(key::kEscape);
    check(f.open_overlays() == 0, "Select: Escape closes");
    check_eq(f.at(), "Fruit", "Select: Escape restores focus");

    f.click(f.by("button", "Fruit"));
    f.click(f.by("option", "Banana"));
    check(f.open_overlays() == 1, "Select: a disabled option leaves it open");
    check_eq(f.calls(), "", "Select: a disabled option reports nothing");
    f.click(f.by("option", "Apple"));
    check_eq(f.calls(), "fruit1;", "Select: a click chooses");
    f.click(f.by("button", "Fruit"));
    f.click(f.by("button", "Fruit"));
    check(f.open_overlays() == 0, "Select: a second click closes");
    f.click(f.by("button", "Fruit"));
    press_outside(f);
    check(f.open_overlays() == 0, "Select: an outside press closes");

    ui::Node* locked = f.by("button", "Locked fruit");
    check_eq(aria(locked, "aria-disabled"), "true", "disabled Select");
    check_eq(text_of(locked->parent()), "Select|v", "Select: hideLabel draws no label");
    f.click(locked);
    f.focus(f.by("button", "Locked fruit"));
    f.press(key::kEnter);
    f.press(key::kArrowDown);
    check(f.open_overlays() == 0, "a disabled Select never opens");
}

void test_popover() {
    Page f = make();
    ui::Node* trigger = f.by("button", "More");
    check_eq(aria(trigger, "aria-expanded"), "false", "Popover: closed");
    check(f.by("dialog", "Details") == nullptr, "Popover: a closed panel is not built");
    f.focus(trigger);
    (void)f.calls();
    f.press(key::kEnter);
    check(f.open_overlays() == 1 && f.by("dialog", "Details") != nullptr, "Popover: Enter opens");
    check_eq(f.at(), "Details", "Popover: focus moves to the panel");
    check_eq(f.calls(), "more;", "Popover: onToggle on open");
    // Tab from the panel (tabIndex -1) restarts at the top of the window, so it is not asserted
    // (docs/specs/components/Popover.md).
    f.focus(f.by("button", "Inside"));
    f.press(key::kEscape);
    check(f.open_overlays() == 0, "Popover: Escape closes");
    check_eq(f.at(), "More", "Popover: focus returns");
    check_eq(f.calls(), "more;", "Popover: onToggle once on dismissal");
    f.press(key::kSpace);
    check(f.open_overlays() == 1, "Popover: Space opens");
    (void)f.calls();
    press_outside(f);
    check(f.open_overlays() == 0, "Popover: an outside press closes");
    check_eq(f.calls(), "more;", "Popover: onToggle once for the outside press");
    f.click(f.by("button", "More"));
    (void)f.calls();
    f.click(f.by("button", "More"));
    check(f.open_overlays() == 0, "Popover: a second trigger click closes");
    check_eq(f.calls(), "more;", "Popover: onToggle once to close");
}

void test_dialog() {
    Page f = make();
    check(f.open_modals() == 0, "Dialog: closed builds nothing");
    f.focus(f.by("button", "Delete file"));
    f.press(key::kEnter);
    check(f.open_modals() == 1, "Dialog: open");
    ui::Node* content = f.by("region", "Delete?");
    const std::string described = aria(content, "aria-describedby");
    check(!described.empty() && described != "<absent>", "Dialog: described");
    check_eq(f.at(), "Close", "Dialog: focus moves inside");
    check_eq(f.tab_walk(3), "Keep,Confirm,Close", "Dialog: Tab is trapped");
    f.back_tab();
    check_eq(f.at(), "Confirm", "Dialog: Shift+Tab is trapped");
    (void)f.calls();
    press_outside(f);
    check(f.open_modals() == 1, "Dialog: an outside press does not dismiss");
    f.click(f.by("button", "Keep"));
    check_eq(f.calls(), "keep;", "Dialog: secondary");
    f.click(f.by("button", "Confirm"));
    check_eq(f.calls(), "confirm;", "Dialog: primary");
    f.press(key::kEscape);
    check(f.open_modals() == 0, "Dialog: Escape closes");
    check_eq(f.calls(), "closed;", "Dialog: onClose once");
    check_eq(f.at(), "Delete file", "Dialog: focus returns to the opener");
    f.press(key::kEnter);
    f.click(f.by("button", "Close"));
    check(f.open_modals() == 0, "Dialog: the close button");
    check_eq(f.calls(), "closed;", "Dialog: onClose once from the button");
}

} // namespace

int main() {
    test_tabs();
    test_menu();
    test_select();
    test_popover();
    test_dialog();
    return library_behaviour::failures == 0 ? 0 : 1;
}
