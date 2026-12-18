// SPDX-License-Identifier: MIT
//
// Wave C runtime tests, part 5: the touch sheet variants of MultiSelector, PowerSearch and
// TransferListSelector (issue #1618; docs/specs/components/{MultiSelector,PowerSearch,
// TransferListSelector}.md section 8). Each page component passes `sheet`; the same content mounts
// in a modal bottom sheet instead of the anchored popup.

#include "wavec_fixture.hpp"

namespace wavec {

namespace {

using ui::OverlayLayer;
namespace key = tessera::ui::key;

std::string text_of(const ui::Node* node) {
    return node != nullptr && node->paint_data().has_value() ? node->paint_data()->text
                                                             : std::string("<none>");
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

ui::Node* sheet_region(Fixture& f, const char* label) {
    ui::Node* layer = f.layer(OverlayLayer::Modal);
    return layer != nullptr ? f.by_role("region", label, layer) : nullptr;
}

} // namespace

void test_multiselector_sheet() {
    Fixture f;
    if (!f.ok()) {
        check(false, "multi sheet: the fixture builds");
        return;
    }
    ui::Node* trigger = f.by_role("button", "Touch tags");
    check(trigger != nullptr, "multi sheet: the trigger button exists");
    if (trigger == nullptr) {
        return;
    }
    check(aria(*trigger, "aria-haspopup") == "dialog",
          "multi sheet: the trigger advertises a dialog");
    check(f.by_role("listbox", "Touch tags") == nullptr,
          "multi sheet closed: no listbox in the tree");
    f.click(*trigger);
    check(aria(*trigger, "aria-expanded") == "true", "multi sheet: click opens the trigger");
    check(f.open_in(OverlayLayer::Overlay) == 0,
          "multi sheet: the anchored overlay-layer popup stays closed");
    check(f.open_in(OverlayLayer::Modal) == 1, "multi sheet: one modal-layer entry");
    ui::Node* region = sheet_region(f, "Touch tags");
    check(region != nullptr && has_class(*region, "tms-sheet"),
          "multi sheet: a region named by the label carries tms-sheet");
    if (region == nullptr) {
        return;
    }
    check(subtree_has_text(f, region, "Touch tags"), "multi sheet: the heading shows the label");
    ui::Node* listbox = f.by_role("listbox", "Touch tags", region);
    check(listbox != nullptr && has_class(*listbox, "tms-sheet-list"),
          "multi sheet: the listbox is inside the sheet");
    if (listbox == nullptr) {
        return;
    }
    check(f.all([](const ui::Node& n) { return n.role() == "option"; }, listbox).size() == 3,
          "multi sheet: three options");
    ui::Node* bug = f.by_role("option", "Bug", listbox);
    check(is_within(f.focused(), region), "multi sheet: focus moves into the sheet");
    check(bug != nullptr, "multi sheet: the Bug row exists");
    if (bug != nullptr) {
        f.click(*bug);
        check(f.page().sheetTags() == 1,
              "multi sheet: toggling Bug reports 1: " + std::to_string(f.page().sheetTags()));
        check(aria(*bug, "aria-selected") == "true", "multi sheet: Bug is selected");
        check(f.open_in(OverlayLayer::Modal) == 1, "multi sheet: the sheet stays open on toggle");
        check(text_of(f.by_class("tms-text", trigger)) == "1 selected",
              "multi sheet: the trigger summary counts the set");
    }
    f.key(key::kEscape);
    check(f.open_in(OverlayLayer::Modal) == 0, "multi sheet: Escape closes it");
    f.click(*trigger);
    check(f.open_in(OverlayLayer::Modal) == 1, "multi sheet: reopens");
    f.click_at(790.0f, 5.0f);
    check(f.open_in(OverlayLayer::Modal) == 0, "multi sheet: a press outside closes it");
}

void test_powersearch_sheet() {
    Fixture f;
    if (!f.ok()) {
        check(false, "powersearch sheet: the fixture builds");
        return;
    }
    ui::Node* group = f.by_role("group", "Touch filters");
    ui::Node* trigger = f.by_role("button", "Touch filters");
    check(group != nullptr && trigger != nullptr, "powersearch sheet: the group and trigger exist");
    if (group == nullptr || trigger == nullptr) {
        return;
    }
    check(aria(*trigger, "aria-haspopup") == "dialog",
          "powersearch sheet: the trigger advertises a dialog");
    check(f.find([](const ui::Node& n) { return n.element_kind() == "TextInput"; }, group) ==
              nullptr,
          "powersearch sheet closed: the inline bar is not mounted");
    check(text_of(f.by_class("tps-placeholder", trigger)) == "Search or add a filter",
          "powersearch sheet closed: the placeholder shows");
    f.click(*trigger);
    check(aria(*trigger, "aria-expanded") == "true", "powersearch sheet: click opens it");
    check(f.open_in(OverlayLayer::Overlay) == 0,
          "powersearch sheet: no overlay-layer entry is used");
    check(f.open_in(OverlayLayer::Modal) == 1, "powersearch sheet: one modal-layer entry");
    ui::Node* region = sheet_region(f, "Touch filters");
    check(region != nullptr && has_class(*region, "tps-sheet"),
          "powersearch sheet: a region named by the label carries tps-sheet");
    if (region == nullptr) {
        return;
    }
    check(subtree_has_text(f, region, "Touch filters"),
          "powersearch sheet: the heading shows the label");
    ui::Node* input =
        f.find([](const ui::Node& n) { return n.element_kind() == "TextInput"; }, region);
    check(input != nullptr && aria(*input, "aria-label") == "Touch filters",
          "powersearch sheet: a text input named by the label is inside the sheet");
    if (input != nullptr) {
        f.click(*input);
        f.edit_text("open");
        f.key(key::kEnter);
        check(f.page().filters() == 1,
              "powersearch sheet: Enter commits one token: " + std::to_string(f.page().filters()));
        check(f.all([](const ui::Node& n) { return n.role() == "listitem"; }, region).size() == 1,
              "powersearch sheet: the token is listed in the sheet");
        check(text_of(f.by_class("tps-placeholder", trigger)) == "<none>",
              "powersearch sheet: the placeholder leaves the trigger summary");
        check(subtree_has_text(f, trigger, "1 filters"),
              "powersearch sheet: the trigger summary counts the tokens");
        ui::Node* clear = f.by_role("button", "Clear all", region);
        check(clear != nullptr, "powersearch sheet: Clear all is inside the sheet");
        if (clear != nullptr) {
            f.click(*clear);
            check(f.page().filters() == 0, "powersearch sheet: Clear all reports 0");
        }
        // The typed filter editor mounts inline inside the sheet, not as another overlay.
        ui::Node* field_button = f.by_role("button", "Filter by status", region);
        check(field_button != nullptr, "powersearch sheet: the field quick button is inside");
        if (field_button != nullptr) {
            f.click(*field_button);
            ui::Node* editor = f.by_role("group", "Touch filters filter editor", region);
            check(editor != nullptr && f.open_in(OverlayLayer::Modal) == 1,
                  "powersearch sheet: the editor opens inside the same sheet");
            if (editor != nullptr) {
                f.click(*f.by_role("button", "Value open", editor));
                f.click(*f.by_role("button", "Apply", editor));
                check(f.page().filters() == 1,
                      "powersearch sheet: saving the typed filter reports 1: " +
                          std::to_string(f.page().filters()));
                check(subtree_has_text(f, region, "status is open"),
                      "powersearch sheet: the typed token is listed");
                check(subtree_has_text(f, trigger, "1 filters"),
                      "powersearch sheet: the sheet stays open and the summary updates");
                check(f.by_role("group", "Touch filters filter editor", region) == nullptr,
                      "powersearch sheet: Apply closes the inline editor");
            }
        }
    }
    f.key(key::kEscape);
    check(f.open_in(OverlayLayer::Modal) == 0, "powersearch sheet: Escape closes it");
    f.click(*trigger);
    check(f.open_in(OverlayLayer::Modal) == 1, "powersearch sheet: reopens");
    f.click_at(790.0f, 5.0f);
    check(f.open_in(OverlayLayer::Modal) == 0, "powersearch sheet: a press outside closes it");
}

void test_transferlistselector_sheet() {
    Fixture f;
    if (!f.ok()) {
        check(false, "transferlist sheet: the fixture builds");
        return;
    }
    ui::Node* trigger = f.by_role("button", "Touch members");
    check(trigger != nullptr, "transferlist sheet: the trigger button exists");
    if (trigger == nullptr) {
        return;
    }
    check(f.by_role("group", "Touch members") == nullptr,
          "transferlist sheet closed: the transfer list is not in the tree");
    f.click(*trigger);
    check(aria(*trigger, "aria-expanded") == "true", "transferlist sheet: click opens it");
    check(f.open_in(OverlayLayer::Overlay) == 0,
          "transferlist sheet: the anchored popup stays closed");
    check(f.open_in(OverlayLayer::Modal) == 1, "transferlist sheet: one modal-layer entry");
    ui::Node* region = sheet_region(f, "Touch members");
    check(region != nullptr && has_class(*region, "ttls-sheet"),
          "transferlist sheet: a region named by the label carries ttls-sheet");
    if (region == nullptr) {
        return;
    }
    check(subtree_has_text(f, region, "Touch members"),
          "transferlist sheet: the heading shows the label");
    ui::Node* body = f.by_class("ttls-sheet-body", region);
    check(body != nullptr, "transferlist sheet: the body wraps the transfer list");
    ui::Node* group = body != nullptr ? f.by_role("group", "Touch members", body) : nullptr;
    check(group != nullptr, "transferlist sheet: the TransferList is inside the sheet");
    if (group == nullptr) {
        return;
    }
    ui::Node* available = f.by_role("listbox", "Available", group);
    check(available != nullptr, "transferlist sheet: the Available column exists");
    ui::Node* bao = available != nullptr ? f.by_role("option", "Bao, add", available) : nullptr;
    check(bao != nullptr, "transferlist sheet: Bao's add row exists");
    if (bao != nullptr) {
        f.click(*bao);
        check(subtree_has_text(f, group, "1 of 3 selected"),
              "transferlist sheet: clicking moves Bao and announces the count");
    }
    ui::Node* apply = f.by_role("button", "Apply", region);
    check(apply != nullptr, "transferlist sheet: Apply is inside the sheet");
    if (apply != nullptr) {
        f.click(*apply);
        check(f.open_in(OverlayLayer::Modal) == 0, "transferlist sheet: Apply closes the sheet");
        check(f.page().members() == 1,
              "transferlist sheet: Apply reports 1: " + std::to_string(f.page().members()));
        check(subtree_has_text(f, trigger, "1 selected"),
              "transferlist sheet: the trigger summary shows 1 selected");
    }
    f.click(*trigger);
    check(f.open_in(OverlayLayer::Modal) == 1, "transferlist sheet: reopens");
    ui::Node* cancel = f.by_role("button", "Cancel", f.layer(OverlayLayer::Modal));
    check(cancel != nullptr, "transferlist sheet: Cancel is inside the reopened sheet");
    if (cancel != nullptr) {
        f.click(*cancel);
        check(f.open_in(OverlayLayer::Modal) == 0, "transferlist sheet: Cancel closes the sheet");
    }
    f.click(*trigger);
    check(f.open_in(OverlayLayer::Modal) == 1, "transferlist sheet: opens again");
    f.click_at(790.0f, 5.0f);
    check(f.open_in(OverlayLayer::Modal) == 0, "transferlist sheet: a press outside closes it");
}

} // namespace wavec
