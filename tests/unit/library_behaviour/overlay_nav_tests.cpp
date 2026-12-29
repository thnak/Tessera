// SPDX-License-Identifier: MIT
//
// Behaviour of the navigation components that open an overlay: InfoTip, MobileNav and
// NavHeadingMenu (their docs/specs/components pages). Dismissal, focus moves and focus restore run
// through the real `InputRouter` and `OverlayHost`.

#include "OverlayNavPage.hpp"
#include "activation.hpp"

#include <utility>

namespace {

using namespace library_behaviour;
using Page = Fixture<libbehaviour::OverlayNavPage>;

Page make() {
    return Page{"icon.css",
                "iconbutton.css",
                "button.css",
                "info-tip.css",
                "mobile-nav.css",
                "sidebar.css",
                "nav-heading-menu.css",
                "safe-area.css",
                "spinner.css",
                "nav-icon.css",
                "tab-bar-more-list.css",
                "bottom-navigation.css",
                "tree.css",
                "link.css",
                "item.css"};
}

// How many times the Site drawer asked to toggle.
std::size_t toggles(Page& f) {
    const auto found = f.all([](const ui::Node& n) { return n.role() == "note"; });
    const std::string record = found.empty() ? "" : aria(found.front(), "aria-label");
    return record == "<absent>" ? 0 : record.size();
}

// A press on the empty lower right of the window, outside every surface.
void press_outside(Page& f) {
    f.click_at(790.0f, 2390.0f);
}

void test_info_tip() {
    Page f = make();
    ui::Node* trigger = f.by("button", "About fees");
    check_eq(aria(trigger, "aria-expanded"), "false", "InfoTip: starts closed");
    check(f.by("region", "About fees") == nullptr && f.open_overlays() == 0,
          "InfoTip: a closed tip has no layer node");
    f.click(trigger);
    check_eq(aria(f.by("button", "About fees"), "aria-expanded"), "true", "InfoTip: click opens");
    ui::Node* surface = f.by("region", "About fees");
    check_eq(text_of(surface), "Fees|Charged monthly", "InfoTip: title and text");
    const std::string described = aria(f.by("button", "About fees"), "aria-describedby");
    check(!described.empty() && described != "<absent>", "InfoTip: aria-describedby is set");
    check_eq(f.at(), "About fees", "InfoTip: focus stays on the trigger");
    f.press(key::kEscape);
    check_eq(aria(f.by("button", "About fees"), "aria-expanded"), "false", "InfoTip: Escape");
    check_eq(f.at(), "About fees", "InfoTip: focus stays after Escape");
    f.press(key::kEnter);
    check(f.open_overlays() == 1, "InfoTip: Enter opens");
    f.press(key::kSpace);
    check(f.open_overlays() == 0, "InfoTip: Space closes");
    f.click(f.by("button", "About fees"));
    press_outside(f);
    check(f.open_overlays() == 0, "InfoTip: an outside press closes");
    f.click(f.by("button", "About fees"));
    f.click(f.by("button", "About fees"));
    check(f.open_overlays() == 0, "InfoTip: a second trigger click closes");

    (void)f.calls();
    f.click(f.by("button", "About taxes"));
    check(f.open_overlays() == 1, "controlled InfoTip: opens from the caller's state");
    check_eq(f.calls(), "taxes;", "controlled InfoTip: one onToggle to open");
    f.press(key::kEscape);
    check(f.open_overlays() == 0, "controlled InfoTip: Escape closes");
    check_eq(f.calls(), "taxes;", "controlled InfoTip: one onToggle per dismissal");
    f.click(f.by("button", "About taxes"));
    (void)f.calls();
    f.click(f.by("button", "About taxes"));
    check(f.open_overlays() == 0, "controlled InfoTip: a second trigger click closes");
    check_eq(f.calls(), "taxes;", "controlled InfoTip: one onToggle to close");
}

void test_mobile_nav() {
    Page f = make();
    ui::Node* toggle = f.by("button", "Open menu");
    check_eq(aria(toggle, "aria-expanded"), "false", "MobileNav: starts closed");
    check_eq(aria(toggle, "aria-haspopup"), "dialog", "MobileNav: haspopup dialog");
    check(f.open_modals() == 0 && f.by("dialog", "Site") == nullptr, "MobileNav: nothing built");

    f.focus(toggle);
    f.press(key::kEnter);
    check(f.open_modals() == 1, "MobileNav: Enter opens a modal drawer");
    check_eq(aria(f.by("button", "Open menu"), "aria-expanded"), "true", "MobileNav: expanded");
    check(f.by("dialog", "Site") != nullptr, "MobileNav: a dialog named by label");
    check(f.by("navigation", "Site links") != nullptr, "MobileNav: a navigation landmark");
    check_eq(f.at(), "Close menu", "MobileNav: focus moves into the drawer");
    check_eq(f.tab_walk(4), "Start,Soon,Pricing,Close menu", "MobileNav: Tab is trapped");
    f.back_tab();
    check_eq(f.at(), "Pricing", "MobileNav: Shift+Tab is trapped");

    std::size_t before = toggles(f);
    f.press(key::kEscape);
    check(f.open_modals() == 0, "MobileNav: Escape closes");
    check_eq(f.at(), "Open menu", "MobileNav: focus returns to the toggle");
    check(toggles(f) == before + 1, "MobileNav: one onToggle for Escape");

    f.press(key::kSpace);
    check(f.open_modals() == 1, "MobileNav: Space opens");
    (void)f.calls();
    f.click(f.by("button", "Soon"));
    check(f.open_modals() == 1, "MobileNav: a disabled destination does not close the drawer");
    check_eq(f.calls(), "", "MobileNav: a disabled destination calls nothing");
    f.focus(f.by("button", "Soon"));
    f.press(key::kEnter);
    check(f.open_modals() == 1, "MobileNav: Enter on a disabled destination keeps it open");
    f.click(f.by("button", "Start"));
    check(f.open_modals() == 0, "MobileNav: an activation in the content closes it");
    check_eq(f.calls(), "start;", "MobileNav: the destination's callback runs");
    check_eq(f.at(), "Open menu", "MobileNav: focus returns after a selection");

    f.press(key::kEnter);
    before = toggles(f);
    f.click(f.by("button", "Close menu"));
    check(f.open_modals() == 0, "MobileNav: the close button closes");
    check(toggles(f) == before + 1, "MobileNav: one onToggle for the close button");

    f.click(f.by("button", "Open menu"));
    before = toggles(f);
    press_outside(f);
    check(f.open_modals() == 0, "MobileNav: a press on the scrim closes");
    check(toggles(f) == before + 1, "MobileNav: one onToggle for the scrim");

    f.click(f.by("button", "Open admin"));
    check(f.open_modals() == 1, "controlled MobileNav: opens from the caller's state");
    check_eq(f.calls(), "admin;", "controlled MobileNav: onToggle");
    f.press(key::kEscape);
    check(f.open_modals() == 0, "controlled MobileNav: Escape closes");
    check_eq(f.calls(), "admin;", "controlled MobileNav: one onToggle per dismissal");
}

// Every library destination that can sit in the drawer: disabled, its click stays with it.
void test_disabled_in_drawer() {
    Page f = make();
    f.click(f.by("button", "Open inert"));
    (void)f.calls();
    for (const auto& [role, label] : {std::pair{"button", "Off icon"},
                                      {"button", "Off row"},
                                      {"button", "Off tab"},
                                      {"button", "Off leaf"},
                                      {"button", "Off branch"},
                                      {"button", "Off button"},
                                      {"button", "Off action"},
                                      {"button", "Busy action"},
                                      {"link", "Off link"},
                                      {"listitem", "Off item"}}) {
        ui::Node* target = f.by(role, label);
        f.click(target);
        check(f.open_modals() == 1,
              std::string(label) + ": a disabled click leaves the drawer open");
        if (f.open_modals() != 1) {
            f.click(f.by("button", "Open inert"));
        }
    }
    check_eq(f.calls(), "", "disabled destinations call nothing");
}

void test_nav_heading_menu() {
    Page f = make();
    ui::Node* trigger = f.by("button", "Products");
    check_eq(aria(trigger, "aria-expanded"), "false", "NavHeadingMenu: starts closed");
    check_eq(aria(trigger, "aria-haspopup"), "menu", "NavHeadingMenu: haspopup menu");

    f.click(trigger);
    check(f.open_overlays() == 1, "NavHeadingMenu: click opens");
    check(f.by("menu", "Products") != nullptr, "NavHeadingMenu: a menu named by heading");
    ui::Node* editor = f.by("menuitem", "Editor");
    check_eq(aria(editor, "aria-current"), "page", "item: current");
    check_eq(aria(f.by("menuitem", "Cloud"), "aria-current"), "false", "item: not current");
    const std::string described = aria(editor, "aria-describedby");
    check(!described.empty() && described != "<absent>", "item: the description describes");
    check_eq(text_of(f.by("menuitem", "Cloud")), "Cloud (beta)",
             "item: customLabel draws the children in place of the label");
    f.click(f.by("button", "Products"));
    check(f.open_overlays() == 0, "NavHeadingMenu: a second trigger click closes");

    f.focus(f.by("button", "Products"));
    f.press(key::kArrowDown);
    check(f.open_overlays() == 1, "NavHeadingMenu: ArrowDown opens");
    check_eq(f.at(), "Editor", "NavHeadingMenu: focus moves to the first item");
    f.press(key::kArrowDown);
    check_eq(f.at(), "Cloud", "NavHeadingMenu: Down skips the disabled item");
    f.press(key::kArrowDown);
    check_eq(f.at(), "Editor", "NavHeadingMenu: Down wraps");
    f.press(key::kEnd);
    check_eq(f.at(), "Cloud", "NavHeadingMenu: End");
    f.press(key::kHome);
    check_eq(f.at(), "Editor", "NavHeadingMenu: Home");
    f.type(U'c');
    check_eq(f.at(), "Cloud", "NavHeadingMenu: typeahead");

    (void)f.calls();
    f.press(key::kEnter);
    check_eq(f.calls(), "cloud;", "NavHeadingMenu: Enter selects once");
    check(f.open_overlays() == 0, "NavHeadingMenu: a selection closes");
    check_eq(f.at(), "Products", "NavHeadingMenu: focus returns to the trigger");

    f.press(key::kEnter);
    f.press(key::kEscape);
    check(f.open_overlays() == 0, "NavHeadingMenu: Escape closes");
    check_eq(f.at(), "Products", "NavHeadingMenu: Escape returns focus");

    f.click(f.by("button", "Products"));
    (void)f.calls();
    f.click(f.by("menuitem", "Legacy"));
    check(f.open_overlays() == 1, "NavHeadingMenu: a disabled item leaves the menu open");
    check_eq(f.calls(), "", "NavHeadingMenu: a disabled item calls nothing");
    f.click(f.by("menuitem", "Editor"));
    check_eq(f.calls(), "editor;", "NavHeadingMenu: a click selects");
    check(f.open_overlays() == 0, "NavHeadingMenu: and closes");
    f.click(f.by("button", "Products"));
    press_outside(f);
    check(f.open_overlays() == 0, "NavHeadingMenu: an outside press closes");

    ui::Node* archive = f.by("button", "Archive");
    check_eq(aria(archive, "aria-disabled"), "true", "disabled NavHeadingMenu");
    f.click(archive);
    f.focus(f.by("button", "Archive"));
    f.press(key::kEnter);
    f.press(key::kArrowDown);
    check(f.open_overlays() == 0, "a disabled NavHeadingMenu never opens");
}

} // namespace

int main() {
    test_info_tip();
    test_mobile_nav();
    test_disabled_in_drawer();
    test_nav_heading_menu();
    return library_behaviour::failures == 0 ? 0 : 1;
}
