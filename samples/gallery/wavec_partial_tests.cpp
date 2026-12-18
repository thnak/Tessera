// SPDX-License-Identifier: MIT
//
// Wave C runtime tests, part 6: the #1618 follow-ups through the generated `WaveCPage`:
// `defaultValue` seeds on MultiSelector and TransferListSelector, TransferList reordering with
// Apply and Cancel, and PowerSearch's typed filter editor and end-content slot
// (docs/specs/components/{MultiSelector,TransferList,TransferListSelector,PowerSearch}.md).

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

std::vector<ui::Node*> rendered_options(Fixture& f, ui::Node* listbox) {
    std::vector<ui::Node*> rows;
    if (listbox == nullptr) {
        return rows;
    }
    for (ui::Node* node : f.all([](const ui::Node& n) { return n.role() == "option"; }, listbox)) {
        if (node->rendered()) {
            rows.push_back(node);
        }
    }
    return rows;
}

std::string option_names(Fixture& f, ui::Node* listbox) {
    std::string names;
    for (const ui::Node* node : rendered_options(f, listbox)) {
        if (!names.empty()) {
            names += "|";
        }
        names += aria(*node, "aria-label");
    }
    return names;
}

// Click the row's label area, away from the nested reorder controls at its trailing edge.
void click_row(Fixture& f, ui::Node* row) {
    const auto box = row->world_bounds();
    f.click_at(box.x + box.width * 0.25f, box.y + box.height * 0.5f);
}

ui::Node* editor_of(Fixture& f, ui::Node* within, const char* label) {
    return within != nullptr ? f.by_role("group", label, within) : nullptr;
}

// A TextInput is an intrinsic element kind; its implied textbox role is not stored as node role.
ui::Node* text_input(Fixture& f, const char* label, ui::Node* within) {
    return f.find(
        [label](const ui::Node& n) {
            return n.element_kind() == "TextInput" && aria(n, "aria-label") == label;
        },
        within);
}

} // namespace

void test_multiselector_default() {
    Fixture f;
    if (!f.ok()) {
        check(false, "multi default: the fixture builds");
        return;
    }
    ui::Node* trigger = f.by_role("button", "Seeded tags");
    check(trigger != nullptr, "multi default: the trigger button exists");
    if (trigger == nullptr) {
        return;
    }
    check(text_of(f.by_class("tms-text", trigger)) == "1 selected",
          "multi default: one valid position is seeded and 99 is ignored: " +
              text_of(f.by_class("tms-text", trigger)));
    ui::Node* field = trigger->parent();
    check(field != nullptr && f.by_role("button", "Seeded tags clear", field) != nullptr,
          "multi default: the seeded set shows the clear button");
    f.click(*trigger);
    ui::Node* popup = f.by_role("listbox", "Seeded tags", f.layer(OverlayLayer::Overlay));
    check(popup != nullptr, "multi default: the listbox opens");
    if (popup == nullptr) {
        return;
    }
    ui::Node* bug = f.by_role("option", "Bug", popup);
    ui::Node* idea = f.by_role("option", "Idea", popup);
    check(bug != nullptr && aria(*bug, "aria-selected") == "true",
          "multi default: Bug starts selected");
    check(idea != nullptr && aria(*idea, "aria-selected") == "false",
          "multi default: Idea starts unselected");
    if (idea != nullptr) {
        f.click(*idea);
        check(aria(*idea, "aria-selected") == "true", "multi default: Idea toggles on");
        check(text_of(f.by_class("tms-text", trigger)) == "2 selected",
              "multi default: the seed and toggle add up to 2");
    }
    ui::Node* clear = f.by_role("button", "Seeded tags clear", field);
    if (clear != nullptr) {
        f.click(*clear);
        check(text_of(f.by_class("tms-placeholder", trigger)) == "Select",
              "multi default: Clear empties the seeded set");
    }
}

void test_transferlist_reorder() {
    Fixture f;
    if (!f.ok()) {
        check(false, "transferlist: the fixture builds");
        return;
    }
    ui::Node* group = f.by_role("group", "Team roles");
    ui::Node* available = group != nullptr ? f.by_role("listbox", "Available", group) : nullptr;
    ui::Node* selected = group != nullptr ? f.by_role("listbox", "Selected", group) : nullptr;
    check(group != nullptr && available != nullptr && selected != nullptr,
          "transferlist: the group and both listboxes exist");
    if (group == nullptr || available == nullptr || selected == nullptr) {
        return;
    }
    check(option_names(f, selected) == "Viewer, remove|Admin, remove",
          "transferlist: defaultValue seeds the Selected order: " + option_names(f, selected));
    check(option_names(f, available) == "Editor, add",
          "transferlist: Available hides the seeded rows: " + option_names(f, available));
    check(text_of(f.by_class("ttl-status", group)) == "2 of 3 selected",
          "transferlist: the seeded count is announced");
    check(f.page().rolePos() == -1 && f.page().roleCount() == -1,
          "transferlist: no callback ran on build");

    // Move down reports the new position, stops the row click and keeps the row.
    ui::Node* down = f.by_role("button", "Move down Viewer", selected);
    check(down != nullptr && aria(*down, "aria-disabled") == "false",
          "transferlist: Move down Viewer is enabled");
    if (down != nullptr) {
        f.click(*down);
    }
    check(f.page().rolePos() == 2, "transferlist: Move down Viewer reports position 2: " +
                                       std::to_string(f.page().rolePos()));
    check(option_names(f, selected) == "Admin, remove|Viewer, remove",
          "transferlist: Move down swaps Viewer and Admin: " + option_names(f, selected));
    check(f.page().roleCount() == -1, "transferlist: reordering is not an Apply");
    check(aria(*f.by_role("button", "Move up Admin", selected), "aria-disabled") == "true" &&
              aria(*f.by_role("button", "Move down Viewer", selected), "aria-disabled") == "true",
          "transferlist: first up and last down are disabled");
    f.click(*f.by_role("button", "Move up Admin", selected));
    check(f.page().rolePos() == 2 && option_names(f, selected) == "Admin, remove|Viewer, remove",
          "transferlist: a disabled reorder reports nothing");
    f.click(*f.by_role("button", "Move up Viewer", selected));
    check(f.page().rolePos() == 1 && option_names(f, selected) == "Viewer, remove|Admin, remove",
          "transferlist: Move up Viewer swaps back and reports position 1");

    // Activating a Selected row removes it; the row's label click is the move.
    click_row(f, f.by_role("option", "Admin, remove", selected));
    check(f.page().rolePos() == 2, "transferlist: removing Admin reports its position 2");
    check(option_names(f, selected) == "Viewer, remove",
          "transferlist: Admin leaves Selected: " + option_names(f, selected));
    check(text_of(f.by_class("ttl-status", group)) == "1 of 3 selected",
          "transferlist: the count follows the remove");
    check(option_names(f, available) == "Admin, add|Editor, add",
          "transferlist: Admin returns to Available: " + option_names(f, available));

    // Bulk move all places the rows in items order; bulk remove empties the list.
    f.click(*f.by_role("button", "Add all to Selected", group));
    check(f.page().rolePos() == 0 &&
              option_names(f, selected) == "Admin, remove|Editor, remove|Viewer, remove",
          "transferlist: Add all selects every item in items order");
    click_row(f, f.by_role("option", "Editor, remove", selected));
    check(f.page().rolePos() == 2 && option_names(f, selected) == "Admin, remove|Viewer, remove",
          "transferlist: removing the middle row keeps the order");
    check(f.page().roleCount() == -1, "transferlist: no Apply yet");

    // Apply commits the draft order and count; Cancel restores that applied order.
    ui::Node* apply = f.by_role("button", "Apply", group);
    check(apply != nullptr, "transferlist: the footer Apply exists");
    if (apply != nullptr) {
        f.click(*apply);
    }
    check(f.page().roleCount() == 2,
          "transferlist: Apply reports 2: " + std::to_string(f.page().roleCount()));
    click_row(f, f.by_role("option", "Admin, remove", selected));
    check(option_names(f, selected) == "Viewer, remove", "transferlist: draft changes after Apply");
    ui::Node* cancel = f.by_role("button", "Cancel", group);
    check(cancel != nullptr, "transferlist: the footer Cancel exists");
    if (cancel != nullptr) {
        f.click(*cancel);
    }
    check(f.page().roleCancel() == 1, "transferlist: Cancel reports");
    check(option_names(f, selected) == "Admin, remove|Viewer, remove",
          "transferlist: Cancel restores the applied order: " + option_names(f, selected));
    check(text_of(f.by_class("ttl-status", group)) == "2 of 3 selected",
          "transferlist: Cancel restores the applied count");

    // Search hides non-matching rows and removes the reorder controls.
    ui::Node* search = text_input(f, "Team roles search", group);
    check(search != nullptr, "transferlist: the search input exists");
    if (search != nullptr) {
        f.click(*search);
        f.edit_text("Edit");
        check(rendered_options(f, selected).empty(),
              "transferlist: search hides the Selected rows");
        check(option_names(f, available) == "Editor, add",
              "transferlist: search leaves the matching Available row");
        check(f.by_role("button", "Move up Admin", selected) == nullptr,
              "transferlist: search hides the reorder controls");
    }
}

void test_transferlist_selector_default() {
    Fixture f;
    if (!f.ok()) {
        check(false, "transferlist selector default: the fixture builds");
        return;
    }
    ui::Node* trigger = f.by_role("button", "Seeded members");
    check(trigger != nullptr, "transferlist selector default: the trigger exists");
    if (trigger == nullptr) {
        return;
    }
    check(subtree_has_text(f, trigger, "2 selected"),
          "transferlist selector default: the seeded count shows");
    check(f.page().seededMembers() == -1, "transferlist selector default: no Apply on build");
    f.click(*trigger);
    ui::Node* overlay = f.layer(OverlayLayer::Overlay);
    ui::Node* group = overlay != nullptr ? f.by_role("group", "Seeded members", overlay) : nullptr;
    check(group != nullptr, "transferlist selector default: the popup opens");
    if (group == nullptr) {
        return;
    }
    ui::Node* available = f.by_role("listbox", "Available", group);
    ui::Node* selected = f.by_role("listbox", "Selected", group);
    check(option_names(f, selected) == "Bao, remove|Ann, remove",
          "transferlist selector default: the seed order reaches Selected: " +
              option_names(f, selected));
    check(option_names(f, available) == "Chi, add",
          "transferlist selector default: Available hides the seeded rows");
    ui::Node* apply = f.by_role("button", "Apply", overlay);
    if (apply != nullptr) {
        f.click(*apply);
    }
    check(f.page().seededMembers() == 2, "transferlist selector default: Apply reports 2");
    check(f.open_in(OverlayLayer::Overlay) == 0,
          "transferlist selector default: Apply closes the popup");
    check(subtree_has_text(f, trigger, "2 selected"),
          "transferlist selector default: the trigger keeps the applied count");
}

void test_powersearch_editor() {
    Fixture f;
    if (!f.ok()) {
        check(false, "powersearch editor: the fixture builds");
        return;
    }
    ui::Node* group = f.by_role("group", "Inline filters");
    check(group != nullptr, "powersearch editor: the bar group exists");
    if (group == nullptr) {
        return;
    }
    check(subtree_has_text(f, group, "archived"),
          "powersearch editor: defaultValue seeds the token");
    check(subtree_has_text(f, group, "1 filters"), "powersearch editor: the seeded count shows");
    check(subtree_has_text(f, group, "Saved"),
          "powersearch editor: endContent draws in the inline bar");
    check(f.page().quickFilters() == -1, "powersearch editor: no change on build");

    // Edit the seeded token: field, operator and value pickers replace it in place.
    f.click(*f.by_role("button", "Edit archived", group));
    check(f.open_in(OverlayLayer::Overlay) == 1, "powersearch editor: Edit opens the popup editor");
    ui::Node* editor = editor_of(f, f.layer(OverlayLayer::Overlay), "Inline filters filter editor");
    check(editor != nullptr && has_class(*editor, "tps-editor"),
          "powersearch editor: the editor group mounts in the overlay layer");
    if (editor == nullptr) {
        return;
    }
    ui::Node* value_input = text_input(f, "Inline filters filter value", editor);
    check(value_input != nullptr && input_text(value_input) == "archived",
          "powersearch editor: the editor is prefilled with the token value: " +
              input_text(value_input));
    f.click(*f.by_role("button", "Field status", editor));
    f.click(*f.by_role("button", "Operator is not", editor));
    f.click(*f.by_role("button", "Value closed", editor));
    check(aria(*f.by_role("button", "Field status", editor), "aria-pressed") == "true" &&
              aria(*f.by_role("button", "Operator is not", editor), "aria-pressed") == "true" &&
              aria(*f.by_role("button", "Value closed", editor), "aria-pressed") == "true",
          "powersearch editor: the picked field, operator and value are pressed");
    f.click(*f.by_role("button", "Apply", editor));
    check(f.open_in(OverlayLayer::Overlay) == 0, "powersearch editor: Apply closes the editor");
    check(f.page().quickFilters() == 1, "powersearch editor: replacing reports the count 1");
    check(subtree_has_text(f, group, "status is not closed") &&
              !subtree_has_text(f, group, "archived"),
          "powersearch editor: the token is replaced by the typed filter");

    // Field quick button opens the editor for a new filter seeded with that field and the first
    // operator; Save with an empty value does nothing, a picked value appends.
    f.click(*f.by_role("button", "Filter by owner", group));
    check(f.open_in(OverlayLayer::Overlay) == 1,
          "powersearch editor: the field button opens the editor");
    editor = editor_of(f, f.layer(OverlayLayer::Overlay), "Inline filters filter editor");
    check(editor != nullptr, "powersearch editor: the new-filter editor mounts");
    if (editor == nullptr) {
        return;
    }
    check(aria(*f.by_role("button", "Field owner", editor), "aria-pressed") == "true" &&
              aria(*f.by_role("button", "Operator is", editor), "aria-pressed") == "true",
          "powersearch editor: the field button seeds the field and first operator");
    f.click(*f.by_role("button", "Apply", editor));
    check(f.open_in(OverlayLayer::Overlay) == 1 && f.page().quickFilters() == 1,
          "powersearch editor: an empty value does not save");
    f.click(*f.by_role("button", "Value open", editor));
    f.click(*f.by_role("button", "Apply", editor));
    check(f.open_in(OverlayLayer::Overlay) == 0 && f.page().quickFilters() == 2,
          "powersearch editor: a new typed filter appends and reports 2");
    check(subtree_has_text(f, group, "owner is open") &&
              subtree_has_text(f, group, "status is not closed"),
          "powersearch editor: both typed tokens are listed");

    // Cancel and Escape close without changing the token list.
    f.click(*f.by_role("button", "Edit status is not closed", group));
    editor = editor_of(f, f.layer(OverlayLayer::Overlay), "Inline filters filter editor");
    check(editor != nullptr,
          "powersearch editor: editing an existing typed token opens the editor");
    if (editor == nullptr) {
        return;
    }
    check(input_text(text_input(f, "Inline filters filter value", editor)) == "closed",
          "powersearch editor: the existing value is prefilled");
    f.click(*f.by_role("button", "Cancel", editor));
    check(f.open_in(OverlayLayer::Overlay) == 0 && f.page().quickFilters() == 2,
          "powersearch editor: Cancel closes without reporting");
    f.click(*f.by_role("button", "Edit owner is open", group));
    f.key(key::kEscape);
    check(f.open_in(OverlayLayer::Overlay) == 0 && subtree_has_text(f, group, "owner is open"),
          "powersearch editor: Escape closes and keeps the token");

    // Enter still commits raw input text as an untyped token.
    ui::Node* input = text_input(f, "Inline filters", group);
    check(input != nullptr, "powersearch editor: the main input exists");
    if (input != nullptr) {
        f.click(*input);
        f.edit_text("raw");
        f.key(key::kEnter);
        check(f.page().quickFilters() == 3, "powersearch editor: raw Enter reports 3");
        check(subtree_has_text(f, group, "raw") && subtree_has_text(f, group, "3 filters"),
              "powersearch editor: raw token appends and the count updates");
    }
    check(subtree_has_text(f, group, "Saved"), "powersearch editor: endContent remains");
}

} // namespace wavec
