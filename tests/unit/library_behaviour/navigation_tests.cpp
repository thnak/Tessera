// SPDX-License-Identifier: MIT
//
// Behaviour of the navigation and shell components (component-library.md section 4): AppBar,
// Toolbar, IconButton, Breadcrumb, Sidebar, NavIcon, TabBarMoreList, BottomNavigation and Link.

#include "NavPage.hpp"
#include "activation.hpp"

namespace {

using namespace library_behaviour;
using Nav = Fixture<libbehaviour::NavPage>;

Nav make() {
    return Nav{"icon.css",
               "iconbutton.css",
               "safe-area.css",
               "app-bar.css",
               "toolbar.css",
               "breadcrumb.css",
               "sidebar.css",
               "nav-icon.css",
               "tab-bar-more-list.css",
               "bottom-navigation.css",
               "link.css"};
}

void test_bars() {
    Nav f = make();
    check(f.by("toolbar", "App") != nullptr, "AppBar: a toolbar named by label");
    check(f.by("toolbar", "Format") != nullptr, "Toolbar: a toolbar named by label");
    check(f.by("group", "Style") != nullptr, "ToolbarGroup: a group named by label");
    const auto headings = f.all([](const ui::Node& n) { return n.role() == "heading"; });
    check(!headings.empty() && aria(headings.front(), "aria-level") == "1" &&
              text_of(headings.front()) == "Inbox",
          "AppBar: the title is a level 1 heading");
    ui::Node* separator = f.by_class("ttb-sep");
    check(separator != nullptr && aria(separator, "aria-hidden") == "true" &&
              !separator->focusable(),
          "ToolbarSeparator: hidden from assistive technology and never focusable");

    expect_activation(f, "button", "Back", "back;");
    expect_activation(f, "button", "Search", "search;");
    expect_disabled(f, "button", "Share");
    expect_activation(f, "button", "Bold", "bold;");
    expect_disabled(f, "button", "Italic");
    expect_activation(f, "button", "Clear", "clear;");

    // One Tab stop per bar, at the item focused last; arrows rove and skip the disabled control.
    f.focus(f.by("button", "Bold"));
    f.focus(f.by("button", "Back"));
    f.press(key::kArrowRight);
    check_eq(f.at(), "Search", "AppBar: Right moves on");
    f.press(key::kArrowRight);
    check_eq(f.at(), "Help", "AppBar: Right skips the disabled action");
    f.press(key::kHome);
    check_eq(f.at(), "Back", "AppBar: Home");
    f.press(key::kEnd);
    check_eq(f.at(), "Help", "AppBar: End");
    f.tab();
    check_eq(f.at(), "Bold", "AppBar: Tab leaves the whole bar for the toolbar");
    f.press(key::kArrowRight);
    check_eq(f.at(), "Clear", "Toolbar: Right skips the disabled control and crosses the group");
    f.press(key::kArrowRight);
    check_eq(f.at(), "Bold", "Toolbar: Right wraps");
    f.tab();
    check_eq(f.at(), "Root", "Toolbar: Tab leaves the toolbar once");
}

void test_breadcrumb() {
    Nav f = make();
    check(f.by("group", "Trail") != nullptr, "Breadcrumb: a named group");
    expect_activation(f, "link", "Root", "root;");
    // An unset onFollow is skipped (docs/specs/components/Breadcrumb.md).
    (void)f.calls();
    f.click(f.by("link", "Silent"));
    check_eq(f.calls(), "", "Breadcrumb: a link without onFollow does nothing");
    check(f.by("link", "Leaf") == nullptr, "Breadcrumb: the current step is not a link");
    ui::Node* current = f.by_class("tbc-current");
    check(current != nullptr && aria(current, "aria-current") == "page" && !current->focusable() &&
              text_of(current) == "Leaf",
          "Breadcrumb: the current step is plain text with aria-current");
    const auto separators = f.all([](const ui::Node& n) { return has_class(n, "tbc-sep"); });
    check(separators.size() == 2, "Breadcrumb: no separator after the current step");
    for (const ui::Node* sep : separators) {
        check(aria(sep, "aria-hidden") == "true", "Breadcrumb: separators are hidden");
    }
}

void test_sidebar_and_nav_icons() {
    Nav f = make();
    check(f.by("navigation", "Side") != nullptr, "Sidebar: a navigation landmark");
    ui::Node* group = f.by("group", "Mail");
    check(group != nullptr && text_of(group).starts_with("Mail|"),
          "SidebarGroup: a group named and captioned by label");

    ui::Node* primary = f.by("button", "Primary");
    check_eq(aria(primary, "aria-current"), "page", "SidebarItem: selected is aria-current");
    const std::string described = aria(primary, "aria-describedby");
    check(!described.empty() && described != "<absent>",
          "SidebarItem: the count is the description");
    check_eq(aria(f.by("button", "Sent"), "aria-current"), "false", "SidebarItem: not current");
    expect_activation(f, "button", "Primary", "primary;");
    expect_disabled(f, "button", "Archived");
    expect_activation(f, "button", "Sent", "sent;");

    check_eq(aria(f.by("button", "Dashboard"), "aria-current"), "page", "NavIcon: selected");
    check_eq(aria(f.by("button", "Settings"), "aria-current"), "false", "NavIcon: not selected");
    expect_activation(f, "button", "Dashboard", "dash;");
    expect_disabled(f, "button", "Locked");
    expect_activation(f, "button", "Settings", "settings;");

    // A navigation list is not a composite: every item is a Tab stop, the disabled ones too.
    f.focus(f.by("button", "Primary"));
    check_eq(f.tab_walk(5), "Archived,Sent,Dashboard,Locked,Settings",
             "Sidebar and NavIcon: Tab visits every item in order");
    f.back_tab();
    check_eq(f.at(), "Locked", "Shift+Tab goes back");
}

void test_tab_bar_and_bottom_navigation() {
    Nav f = make();
    check(f.by("navigation", "Overflow") != nullptr, "TabBarMoreList: a navigation landmark");
    ui::Node* title = f.by_class("ttbm-title");
    check(title != nullptr && title->role() == "heading" && aria(title, "aria-level") == "2" &&
              text_of(title) == "More",
          "TabBarMoreList: the title is a level 2 heading");
    check_eq(aria(f.by("button", "Reports"), "aria-current"), "page", "TabBarMoreItem: selected");
    ui::Node* chevron = f.by_class("ttbmi-chevron");
    check_eq(aria(chevron, "aria-hidden"), "true", "TabBarMoreItem: the chevron is hidden");
    expect_activation(f, "button", "Reports", "reports;");
    expect_disabled(f, "button", "Billing");
    expect_activation(f, "button", "About", "about;");

    check(f.by("navigation", "Primary destinations") != nullptr,
          "BottomNavigation: a navigation landmark");
    check_eq(aria(f.by("button", "Home"), "aria-current"), "page", "BottomNavigation: selected");
    check_eq(aria(f.by("button", "Profile"), "aria-current"), "false",
             "BottomNavigation: not selected");
    expect_activation(f, "button", "Home", "home;");
    expect_disabled(f, "button", "Offline");
    expect_activation(f, "button", "Profile", "profile;");

    f.focus(f.by("button", "Reports"));
    check_eq(f.tab_walk(5), "Billing,About,Home,Offline,Profile",
             "TabBarMoreList and BottomNavigation: Tab visits every item in order");
}

void test_link() {
    Nav f = make();
    expect_activation(f, "link", "Terms", "terms;");
    expect_disabled(f, "link", "Draft");
}

} // namespace

int main() {
    test_bars();
    test_breadcrumb();
    test_sidebar_and_nav_icons();
    test_tab_bar_and_bottom_navigation();
    test_link();
    return library_behaviour::failures == 0 ? 0 : 1;
}
