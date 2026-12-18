// SPDX-License-Identifier: MIT
//
// Wave C runtime tests, part 7: MultiSelector popup search / controlled value /
// aria-multiselectable, PowerSearch record token list / controlled value, TransferList controlled
// value / per-row disabled / icons from data (issue #1618; docs/specs/components/{MultiSelector,
// PowerSearch,TransferList}.md).

#include "wavec_fixture.hpp"

namespace wavec {

namespace {

using ui::OverlayLayer;
namespace key = tessera::ui::key;

std::string text_of(const ui::Node* node) {
    return node != nullptr && node->paint_data().has_value() ? node->paint_data()->text
                                                             : std::string("<none>");
}

std::string input_text(const ui::Node* node) {
    return node != nullptr && node->paint_data().has_value() ? node->paint_data()->text
                                                             : std::string("<no paint data>");
}

bool subtree_has_text(Fixture& f, ui::Node* within, const char* text) {
    if (within == nullptr) {
        return false;
    }
    for (const ui::Node* node :
         f.all([](const ui::Node& n) { return n.element_kind() == "Text"; }, within)) {
        if (text_of(node) == text) {
            return true;
        }
    }
    return false;
}

std::string option_names(Fixture& f, ui::Node* listbox) {
    std::string names;
    for (const ui::Node* node :
         f.all([](const ui::Node& n) { return n.role() == "option"; }, listbox)) {
        if (!node->rendered()) {
            continue;
        }
        if (!names.empty()) {
            names += "|";
        }
        names += aria(*node, "aria-label");
    }
    return names;
}

ui::Node* search_input(Fixture& f, const char* label, ui::Node* within) {
    return f.find(
        [label](const ui::Node& n) {
            return n.element_kind() == "TextInput" && aria(n, "aria-label") == label;
        },
        within);
}

void click_row(Fixture& f, ui::Node* row) {
    const auto box = row->world_bounds();
    f.click_at(box.x + box.width * 0.25f, box.y + box.height * 0.5f);
}

} // namespace

void test_multiselector_search() {
    Fixture f;
    if (!f.ok()) {
        check(false, "multi search: the fixture builds");
        return;
    }
    ui::Node* trigger = f.by_role("button", "Search tags");
    check(trigger != nullptr, "multi search: the trigger exists");
    if (trigger == nullptr) {
        return;
    }
    f.click(*trigger);
    ui::Node* overlay = f.layer(OverlayLayer::Overlay);
    ui::Node* popup = overlay != nullptr ? f.by_role("listbox", "Search tags", overlay) : nullptr;
    check(popup != nullptr, "multi search: the listbox opens");
    if (popup == nullptr) {
        return;
    }
    check(aria(*popup, "aria-multiselectable") == "true",
          "multi search: the listbox is aria-multiselectable");
    ui::Node* search = search_input(f, "Search tags search", overlay);
    check(search != nullptr, "multi search: the search input is inside the popup");
    check(is_within(search, popup->parent()),
          "multi search: the search row and the listbox share the popup panel");
    check(f.focused() == search, "multi search: focus enters the search input");
    if (search == nullptr) {
        return;
    }
    f.edit_text("Ide");
    ui::Node* idea = f.by_role("option", "Idea", popup);
    ui::Node* bug = f.by_role("option", "Bug", popup);
    ui::Node* docs = f.by_role("option", "Docs", popup);
    check(option_names(f, popup) == "Idea",
          "multi search: only the matching row is rendered: " + option_names(f, popup));
    check(bug != nullptr && !bug->rendered() && has_class(*bug, "tms-opt-hidden"),
          "multi search: a non-matching row carries tms-opt-hidden");
    check(docs != nullptr && !docs->rendered(), "multi search: Docs is hidden too");
    check(idea != nullptr && idea->rendered(), "multi search: Idea stays rendered");
    f.key(key::kArrowDown);
    check(is_within(f.focused(), popup), "multi search: ArrowDown moves focus into the listbox");
    if (idea != nullptr) {
        f.click(*idea);
    }
    check(f.page().searchTags() == 2, "multi search: toggling Idea reports position 2");
    check(aria(*idea, "aria-selected") == "true", "multi search: Idea toggles on");
    check(f.open_in(OverlayLayer::Overlay) == 1, "multi search: the popup stays open");
    f.key(key::kEscape);
    check(f.open_in(OverlayLayer::Overlay) == 0, "multi search: Escape closes the popup");
    f.click(*trigger);
    overlay = f.layer(OverlayLayer::Overlay);
    popup = overlay != nullptr ? f.by_role("listbox", "Search tags", overlay) : nullptr;
    search = search_input(f, "Search tags search", overlay);
    check(search != nullptr && input_text(search) == "",
          "multi search: reopening clears the query: " + input_text(search));
    check(option_names(f, popup) == "Bug|Idea|Docs",
          "multi search: all rows are rendered after reopening: " + option_names(f, popup));

    ui::Node* controlled = f.by_role("button", "Controlled tags");
    check(controlled != nullptr, "multi controlled: the trigger exists");
    if (controlled != nullptr) {
        check(text_of(f.by_class("tms-text", controlled)) == "1 selected",
              "multi controlled: value seeds the summary");
        f.click(*controlled);
        ui::Node* controlled_popup =
            f.by_role("listbox", "Controlled tags", f.layer(OverlayLayer::Overlay));
        check(controlled_popup != nullptr, "multi controlled: the popup opens");
        ui::Node* controlled_bug =
            controlled_popup != nullptr ? f.by_role("option", "Bug", controlled_popup) : nullptr;
        ui::Node* controlled_idea =
            controlled_popup != nullptr ? f.by_role("option", "Idea", controlled_popup) : nullptr;
        check(controlled_bug != nullptr && aria(*controlled_bug, "aria-selected") == "true",
              "multi controlled: value selects Bug");
        if (controlled_idea != nullptr) {
            f.click(*controlled_idea);
        }
        check(f.page().controlledLast() == 2, "multi controlled: a toggle reports 2");
        check(controlled_idea != nullptr && aria(*controlled_idea, "aria-selected") == "false",
              "multi controlled: the component does not mutate the caller's value");
        check(text_of(f.by_class("tms-text", controlled)) == "1 selected",
              "multi controlled: the summary still shows the caller's value");
        ui::Node* clear = f.by_role("button", "Controlled tags clear", controlled->parent());
        if (clear != nullptr) {
            f.click(*clear);
        }
        check(f.page().controlledLast() == 0, "multi controlled: Clear reports 0");
        check(text_of(f.by_class("tms-text", controlled)) == "1 selected",
              "multi controlled: Clear leaves the caller's value untouched");
    }
}

void test_powersearch_owned() {
    Fixture f;
    if (!f.ok()) {
        check(false, "powersearch owned: the fixture builds");
        return;
    }
    ui::Node* group = f.by_role("group", "Owned filters");
    check(group != nullptr, "powersearch owned: the bar group exists");
    if (group == nullptr) {
        return;
    }
    check(subtree_has_text(f, group, "archived"),
          "powersearch owned: the controlled record list draws its token");
    check(subtree_has_text(f, group, "1 filters"),
          "powersearch owned: the count reads the controlled list");
    f.click(*f.by_role("button", "Remove archived", group));
    check(f.page().ownedPos() == 1, "powersearch owned: Remove reports position 1");
    check(f.page().ownedCount() == 0, "powersearch owned: Remove reports count 0");
    check(!subtree_has_text(f, group, "archived"),
          "powersearch owned: the caller's record list removal empties the bar");
    ui::Node* input = search_input(f, "Owned filters", group);
    check(input != nullptr, "powersearch owned: the input exists");
    if (input != nullptr) {
        f.click(*input);
        f.edit_text("raw");
        f.key(key::kEnter);
        check(f.page().ownedCount() == 1, "powersearch owned: raw Enter reports count 1");
        check(!subtree_has_text(f, group, "raw"),
              "powersearch owned: the component does not append to the controlled list");
    }
}

void test_transferlist_locked_and_controlled() {
    Fixture f;
    if (!f.ok()) {
        check(false, "transferlist extra: the fixture builds");
        return;
    }
    ui::Node* locked = f.by_role("group", "Locked roles");
    ui::Node* locked_available =
        locked != nullptr ? f.by_role("listbox", "Available", locked) : nullptr;
    ui::Node* locked_selected =
        locked != nullptr ? f.by_role("listbox", "Selected", locked) : nullptr;
    check(locked != nullptr && locked_available != nullptr && locked_selected != nullptr,
          "transfer locked: the group and both listboxes exist");
    if (locked != nullptr && locked_available != nullptr && locked_selected != nullptr) {
        check(option_names(f, locked_selected) == "Viewer, remove|Admin, remove",
              "transfer locked: the seeded order is Viewer then Admin");
        check(option_names(f, locked_available) == "Editor, add",
              "transfer locked: only the enabled item is available");
        ui::Node* viewer = f.by_role("option", "Viewer, remove", locked_selected);
        check(viewer != nullptr && aria(*viewer, "aria-disabled") == "true",
              "transfer locked: a disabled selected row is disabled");
        if (viewer != nullptr) {
            click_row(f, viewer);
        }
        check(option_names(f, locked_selected) == "Viewer, remove|Admin, remove",
              "transfer locked: clicking a disabled row does not move it");
        f.click(*f.by_role("button", "Add all to Selected", locked));
        check(option_names(f, locked_selected) == "Admin, remove|Editor, remove|Viewer, remove",
              "transfer locked: Add all adds the enabled item and keeps disabled chosen rows");
        ui::Node* editor = f.by_role("option", "Editor, remove", locked_selected);
        check(editor != nullptr && aria(*editor, "aria-disabled") == "false",
              "transfer locked: the enabled row stays enabled");
        check(aria(*f.by_role("button", "Move up Editor", locked_selected), "aria-disabled") ==
                      "true" &&
                  aria(*f.by_role("button", "Move down Editor", locked_selected),
                       "aria-disabled") == "true",
              "transfer locked: reorder refuses disabled neighbours");
        if (editor != nullptr) {
            click_row(f, editor);
        }
        check(option_names(f, locked_selected) == "Admin, remove|Viewer, remove",
              "transfer locked: the enabled row moves out, disabled rows stay");
        f.click(*f.by_role("button", "Remove all from Selected", locked));
        check(option_names(f, locked_selected) == "Admin, remove|Viewer, remove",
              "transfer locked: Remove all keeps the disabled chosen rows");
        check(text_of(f.by_class("xfl-status", locked)) == "2 of 3 selected",
              "transfer locked: the count reflects the remaining rows");
    }
    ui::Node* controlled = f.by_role("group", "Controlled roles");
    ui::Node* controlled_selected =
        controlled != nullptr ? f.by_role("listbox", "Selected", controlled) : nullptr;
    check(controlled != nullptr && controlled_selected != nullptr,
          "transfer controlled: the group and Selected listbox exist");
    if (controlled != nullptr && controlled_selected != nullptr) {
        check(option_names(f, controlled_selected) == "Viewer, remove",
              "transfer controlled: value seeds the draft: " +
                  option_names(f, controlled_selected));
        ui::Node* viewer = f.by_role("option", "Viewer, remove", controlled_selected);
        if (viewer != nullptr) {
            click_row(f, viewer);
        }
        check(option_names(f, controlled_selected) == "",
              "transfer controlled: the draft is edited internally");
        ui::Node* cancel = f.by_role("button", "Cancel", controlled);
        if (cancel != nullptr) {
            f.click(*cancel);
        }
        check(option_names(f, controlled_selected) == "Viewer, remove",
              "transfer controlled: Cancel restores the controlled applied value");
        f.click(*f.by_role("button", "Add all to Selected", controlled));
        ui::Node* apply = f.by_role("button", "Apply", controlled);
        if (apply != nullptr) {
            f.click(*apply);
        }
        check(f.page().ownedRolesApplied() == 3,
              "transfer controlled: Apply reports the chosen count 3");
    }
    ui::Node* icons = f.by_role("group", "Icon roles");
    ui::Node* icons_available =
        icons != nullptr ? f.by_role("listbox", "Available", icons) : nullptr;
    ui::Node* icons_selected = icons != nullptr ? f.by_role("listbox", "Selected", icons) : nullptr;
    check(icons != nullptr && icons_available != nullptr && icons_selected != nullptr,
          "transfer icons: the group and both listboxes exist");
    if (icons_available != nullptr && icons_selected != nullptr) {
        ui::Node* admin = f.by_role("option", "Admin, add", icons_available);
        ui::Node* editor = f.by_role("option", "Editor, remove", icons_selected);
        check(admin != nullptr &&
                  f.by_class("ticon-path", f.by_class("xfl-row-action", admin)) != nullptr,
              "transfer icons: the Available action draws the add icon from data");
        check(editor != nullptr &&
                  f.by_class("ticon-path", f.by_class("xfl-row-action", editor)) != nullptr,
              "transfer icons: the Selected action draws the remove icon from data");
        check(editor != nullptr && f.by_class("ticon-path", f.by_role("button", "Move up Editor",
                                                                      editor)) != nullptr,
              "transfer icons: a reorder button draws its move icon from data");
    }
}

} // namespace wavec
