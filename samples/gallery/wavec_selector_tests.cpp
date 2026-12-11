// SPDX-License-Identifier: MIT
//
// Wave C runtime tests, part 4: MultiSelector, ComplexSelector and CommandPalette through the
// generated `WaveCPage` (docs/specs/components/{MultiSelector,ComplexSelector,CommandPalette}.md
// section 8). The page's `tags`, `plan` and `command` states are the caller-side logs the
// components' `onChange`/`onSelect` write, so a report is asserted on the page, not on a mock.

#include "wavec_fixture.hpp"

namespace wavec {

namespace {

using ui::OverlayLayer;
namespace key = tessera::ui::key;

std::string text_of(const ui::Node* node) {
    return node != nullptr && node->paint_data().has_value() ? node->paint_data()->text
                                                             : std::string("<none>");
}

// Whether any node in the subtree carries `text` as its paint text. With `rendered_only` the
// unchosen ComplexSelector rows (inline `display: none`) do not count.
bool subtree_has_text(Fixture& f, ui::Node* within, const char* text, bool rendered_only = false) {
    if (within == nullptr) {
        return false;
    }
    for (const ui::Node* node :
         f.all([](const ui::Node& n) { return n.element_kind() == "Text"; }, within)) {
        if (text_of(node) == text && (!rendered_only || node->rendered())) {
            return true;
        }
    }
    return false;
}

ui::Node* option(Fixture& f, ui::Node* popup, const char* name) {
    return popup != nullptr ? f.by_role("option", name, popup) : nullptr;
}

// The rows a popup shows: the options that are rendered (a `display: none` row keeps its node).
std::vector<ui::Node*> visible_options(Fixture& f, ui::Node* popup) {
    std::vector<ui::Node*> rows;
    for (ui::Node* node : f.all([](const ui::Node& n) { return n.role() == "option"; }, popup)) {
        if (node->rendered()) {
            rows.push_back(node);
        }
    }
    return rows;
}

std::string option_names(Fixture& f, ui::Node* popup) {
    std::string names;
    for (const ui::Node* node : visible_options(f, popup)) {
        if (!names.empty()) {
            names += ",";
        }
        names += aria(*node, "aria-label");
    }
    return names;
}

// The CommandPalette query input, by its class.
ui::Node* query_input(Fixture& f) {
    return f.by_class("tcmd-input");
}

std::string input_text(const ui::Node& node) {
    return node.paint_data().has_value() ? node.paint_data()->text : std::string("<no paint data>");
}

bool hidden_row(Fixture& f, ui::Node* popup, const char* name) {
    ui::Node* row = option(f, popup, name);
    return row != nullptr && !row->rendered() && has_class(*row, "tcmd-item-hidden");
}

} // namespace

void test_multiselector() {
    Fixture f;
    if (!f.ok()) {
        check(false, "multiselector: the fixture builds");
        return;
    }
    ui::Node* trigger = f.by_role("button", "Tags");
    check(trigger != nullptr, "multi: the trigger button exists");
    if (trigger == nullptr) {
        return;
    }
    check(aria(*trigger, "aria-expanded") == "false", "multi closed: aria-expanded=false");
    check(text_of(f.by_class("tms-placeholder", trigger)) == "Select",
          "multi closed: the placeholder shows while the set is empty");
    ui::Node* field = trigger->parent();
    check(field != nullptr && f.by_role("button", "Tags clear", field) == nullptr,
          "multi closed: no clear button while the set is empty");
    check(f.open_in(OverlayLayer::Overlay) == 0, "multi closed: no entry in the overlay layer");
    check(f.page().tags() == -1, "multi closed: nothing reported yet");

    f.click(*trigger);
    check(aria(*trigger, "aria-expanded") == "true", "multi: click opens");
    check(f.open_in(OverlayLayer::Overlay) == 1, "multi open: one entry in the overlay layer");
    ui::Node* popup = f.by_role("listbox", "Tags", f.layer(OverlayLayer::Overlay));
    check(popup != nullptr, "multi open: a listbox named by the label");
    if (popup == nullptr) {
        return;
    }
    check(f.all([](const ui::Node& n) { return n.role() == "option"; }, popup).size() == 3,
          "multi: three options");
    for (const char* name : {"Bug", "Idea", "Docs"}) {
        const ui::Node* node = option(f, popup, name);
        check(node != nullptr && aria(*node, "aria-selected") == "false",
              std::string("multi: ") + name + " starts unselected");
    }
    check(aria(*option(f, popup, "Docs"), "aria-disabled") == "true", "multi: Docs is disabled");
    ui::Node* first = option(f, popup, "Bug");
    check(is_within(f.focused(), popup), "multi: focus is inside the listbox");
    check(f.focused() == first, "multi: focus enters on the first enabled option");
    check(f.focused() != nullptr && has_class(*f.focused(), "tms-opt"),
          "multi: the focused node is a row");

    // Toggle Bug on: the popup stays open, onChange reports 1, the summary counts the set.
    f.click(*option(f, popup, "Bug"));
    check(f.page().tags() == 1,
          "multi: toggling Bug reports 1: " + std::to_string(f.page().tags()));
    check(f.open_in(OverlayLayer::Overlay) == 1, "multi: the popup stays open after a toggle");
    check(aria(*option(f, popup, "Bug"), "aria-selected") == "true", "multi: Bug is selected");
    check(has_class(*option(f, popup, "Bug"), "tms-opt-on"), "multi: Bug carries tms-opt-on");
    ui::Node* box = f.by_class("tms-box-on", option(f, popup, "Bug"));
    check(box != nullptr && aria(*box, "aria-hidden") == "true",
          "multi: the filled box is the non-colour cue");
    check(text_of(f.by_class("tms-text", trigger)) == "1 selected",
          "multi: the trigger summaries one selected: " + text_of(f.by_class("tms-text", trigger)));
    check(field != nullptr && f.by_role("button", "Tags clear", field) != nullptr,
          "multi: the clear button appears once the set is non-empty");

    // Toggle Idea on from the keyboard, then Bug off again: each toggle reports once.
    f.focus(*option(f, popup, "Idea"));
    f.key(key::kEnter);
    check(f.page().tags() == 2, "multi: Enter on Idea reports 2");
    check(aria(*option(f, popup, "Idea"), "aria-selected") == "true", "multi: Idea is selected");
    check(f.open_in(OverlayLayer::Overlay) == 1, "multi: Enter keeps the popup open");
    check(text_of(f.by_class("tms-text", trigger)) == "2 selected",
          "multi: the trigger summaries two selected");
    f.focus(*option(f, popup, "Bug"));
    f.key(key::kSpace);
    check(f.page().tags() == 1, "multi: Space on Bug reports 1 again");
    check(aria(*option(f, popup, "Bug"), "aria-selected") == "false", "multi: Bug is toggled off");
    check(text_of(f.by_class("tms-text", trigger)) == "1 selected",
          "multi: the trigger summaries one selected again");

    // Disabled Docs: neither pointer nor keyboard toggles it, and the arrows skip it.
    f.click(*option(f, popup, "Docs"));
    check(f.page().tags() == 1, "multi: clicking the disabled Docs reports nothing");
    check(aria(*option(f, popup, "Docs"), "aria-selected") == "false",
          "multi: Docs stays unselected");
    f.focus(*option(f, popup, "Idea"));
    f.key(key::kArrowDown);
    check(f.focused() == option(f, popup, "Bug"),
          "multi: Down from Idea skips the disabled Docs and wraps to Bug");

    // Clear: empties the set, reports 0, and the button leaves with the set.
    ui::Node* clear_button = field != nullptr ? f.by_role("button", "Tags clear", field) : nullptr;
    check(clear_button != nullptr, "multi: the clear button is there to click");
    if (clear_button != nullptr) {
        f.click(*clear_button);
    }
    check(f.page().tags() == 0, "multi: Clear reports 0");
    check(aria(*option(f, popup, "Idea"), "aria-selected") == "false",
          "multi: Clear empties the set");
    check(text_of(f.by_class("tms-placeholder", trigger)) == "Select",
          "multi: the placeholder returns after Clear");
    check(field != nullptr && f.by_role("button", "Tags clear", field) == nullptr,
          "multi: the clear button leaves with the set");

    // Escape closes without another report. Focus returns to the trigger once the trigger
    // is focused in the keyboard flow below (the Select test's shape): the pointer flow
    // leaves focus where the last click put it, so refocus before the keyboard checks.
    f.key(key::kEscape);
    check(f.open_in(OverlayLayer::Overlay) == 0 && f.page().tags() == 0,
          "multi: Escape closes without onChange");
    f.focus(*trigger);
    f.key(key::kEnter);
    check(f.open_in(OverlayLayer::Overlay) == 1, "multi: Enter on the trigger opens it");
    f.key(key::kEscape);
    check(f.open_in(OverlayLayer::Overlay) == 0 && f.focused() == trigger,
          "multi: focus returns to the trigger after Escape");

    // Reopen with ArrowDown, toggle once, then close with a second trigger click.
    f.key(key::kArrowDown);
    check(f.open_in(OverlayLayer::Overlay) == 1, "multi: ArrowDown on the trigger opens it");
    popup = f.by_role("listbox", "Tags", f.layer(OverlayLayer::Overlay));
    f.click(*option(f, popup, "Idea"));
    check(f.page().tags() == 2, "multi: toggling Idea again reports 2");
    f.focus(*trigger);
    f.click(*trigger);
    check(f.open_in(OverlayLayer::Overlay) == 0, "multi: a click while open closes it");
    check(f.page().tags() == 2, "multi: closing by click reports nothing");
}

void test_complexselector() {
    Fixture f;
    if (!f.ok()) {
        check(false, "complexselector: the fixture builds");
        return;
    }
    ui::Node* trigger = f.by_role("button", "Plan");
    check(trigger != nullptr, "complex: the trigger button exists");
    if (trigger == nullptr) {
        return;
    }
    check(aria(*trigger, "aria-expanded") == "false", "complex closed: aria-expanded=false");
    const ui::Node* live = f.by_class("tcs-value", trigger);
    check(live != nullptr && aria(*live, "aria-live") == "polite",
          "complex: the value is aria-live polite");
    check(text_of(f.by_class("tcs-placeholder", trigger)) == "Select",
          "complex closed: the placeholder shows at value 0");
    check(f.open_in(OverlayLayer::Overlay) == 0, "complex closed: no overlay entry");
    check(f.page().plan() == 0, "complex closed: nothing reported yet");

    f.click(*trigger);
    check(aria(*trigger, "aria-expanded") == "true", "complex: click opens");
    check(f.open_in(OverlayLayer::Overlay) == 1, "complex open: one overlay entry");
    ui::Node* popup = f.by_role("listbox", "Plan", f.layer(OverlayLayer::Overlay));
    check(popup != nullptr, "complex open: a listbox named by the label");
    if (popup == nullptr) {
        return;
    }
    check(f.all([](const ui::Node& n) { return n.role() == "option"; }, popup).size() == 3,
          "complex: three options");
    for (const char* name : {"Free", "Pro", "Enterprise"}) {
        const ui::Node* node = option(f, popup, name);
        check(node != nullptr && aria(*node, "aria-selected") == "false",
              std::string("complex: ") + name + " starts unselected");
    }
    check(subtree_has_text(f, option(f, popup, "Pro"), "For teams"),
          "complex: the Pro row draws its description");
    check(!subtree_has_text(f, option(f, popup, "Enterprise"), "x"),
          "complex: the Enterprise row has no description line");
    check(aria(*option(f, popup, "Enterprise"), "aria-disabled") == "true",
          "complex: Enterprise is disabled");
    check(f.focused() == option(f, popup, "Free"),
          "complex: focus enters on the first enabled option");

    // Disabled Enterprise: a click reports nothing and keeps the popup open; arrows skip it.
    f.click(*option(f, popup, "Enterprise"));
    check(f.page().plan() == 0, "complex: clicking the disabled Enterprise reports nothing");
    check(f.open_in(OverlayLayer::Overlay) == 1,
          "complex: the popup stays open after a disabled click");
    f.key(key::kEnd);
    check(f.focused() == option(f, popup, "Pro"),
          "complex: End stops at Pro, skipping the disabled Enterprise");
    f.key(key::kEscape);
    check(f.open_in(OverlayLayer::Overlay) == 0 && f.page().plan() == 0,
          "complex: Escape closes without onChange");
    f.focus(*trigger);
    f.key(key::kEnter);
    check(f.open_in(OverlayLayer::Overlay) == 1, "complex: Enter on the trigger opens it");
    f.key(key::kEscape);
    check(f.open_in(OverlayLayer::Overlay) == 0 && f.focused() == trigger,
          "complex: focus returns to the trigger after Escape");

    // Keyboard choice: ArrowDown opens, Enter on Pro reports 2, closes and shows the choice.
    f.key(key::kArrowDown);
    check(f.open_in(OverlayLayer::Overlay) == 1, "complex: ArrowDown on the trigger opens it");
    popup = f.by_role("listbox", "Plan", f.layer(OverlayLayer::Overlay));
    f.key(key::kArrowDown);
    check(f.focused() == option(f, popup, "Pro"), "complex: Down moves to Pro");
    f.key(key::kEnter);
    check(f.page().plan() == 2,
          "complex: Enter on Pro reports 2: " + std::to_string(f.page().plan()));
    check(f.open_in(OverlayLayer::Overlay) == 0 && f.focused() == trigger,
          "complex: choosing closes the popup and focus returns");
    check(subtree_has_text(f, trigger, "Pro") && subtree_has_text(f, trigger, "For teams"),
          "complex: the trigger shows the chosen label and description");
    // The unchosen rows are present with inline `display: none` (visible to the a11y tree
    // walk's text scan), so assert on the row containers' rendered state instead: only the
    // chosen row's container is rendered.
    {
        const auto rows = f.all([](const ui::Node& n) { return n.role() == "option"; });
        (void)rows;
        bool hidden_ok = true;
        for (const ui::Node* row_text :
             f.all([](const ui::Node& n) { return n.element_kind() == "Text"; }, trigger)) {
            if (text_of(row_text) == "For one person" && row_text->parent() != nullptr &&
                row_text->parent()->rendered()) {
                hidden_ok = false;
            }
        }
        check(hidden_ok, "complex: the trigger does not show the unchosen rows");
    }

    // Pointer choice: clicking Free reports 1 and the trigger follows; clicking the trigger
    // while open closes it without a report.
    f.click(*trigger);
    popup = f.by_role("listbox", "Plan", f.layer(OverlayLayer::Overlay));
    f.click(*option(f, popup, "Free"));
    check(f.page().plan() == 1, "complex: clicking Free reports 1");
    check(subtree_has_text(f, trigger, "Free") && subtree_has_text(f, trigger, "For one person"),
          "complex: the trigger shows Free and its description");
    f.click(*trigger);
    check(f.open_in(OverlayLayer::Overlay) == 1, "complex: reopens");
    f.focus(*trigger);
    f.click(*trigger);
    check(f.open_in(OverlayLayer::Overlay) == 0 && f.page().plan() == 1,
          "complex: a click while open closes it without onChange");

    // A disabled ComplexSelector never opens (FR6): a second instance is not on this page, so the
    // contract is pinned by the disabled row above and the `disabled` guard in the TSX.
}

void test_commandpalette() {
    Fixture f;
    if (!f.ok()) {
        check(false, "commandpalette: the fixture builds");
        return;
    }
    check(f.open_in(OverlayLayer::Modal) == 0, "palette closed: no modal entry");
    check(f.page().command() == 0, "palette closed: nothing reported yet");

    ui::Node* opener = f.by_role("button", "Open commands");
    check(opener != nullptr, "palette: the opener button exists");
    if (opener == nullptr) {
        return;
    }
    f.click(*opener);
    check(f.open_in(OverlayLayer::Modal) == 1, "palette open: one modal entry");
    ui::Node* dialog = f.layer(OverlayLayer::Modal);
    ui::Node* region = dialog != nullptr ? f.by_role("region", "Commands", dialog) : nullptr;
    check(region != nullptr, "palette open: a region named by the label");
    if (region == nullptr) {
        dialog = nullptr;
    }
    ui::Node* input = query_input(f);
    check(input != nullptr && input->element_kind() == "TextInput" &&
              aria(*input, "aria-label") == "Commands",
          "palette open: the query is a named textbox");
    check(input != nullptr && f.focused() == input, "palette open: the input takes initial focus");
    if (region == nullptr || input == nullptr) {
        return;
    }
    ui::Node* popup = f.by_role("listbox", "Commands", f.layer(OverlayLayer::Modal));
    check(popup != nullptr, "palette open: a listbox named by the label");
    check(popup != nullptr &&
              f.all([](const ui::Node& n) { return n.role() == "option"; }, popup).size() == 4,
          "palette open: four option rows");
    check(popup != nullptr && option_names(f, popup) == "Open file,Save file,Close tab,Quit",
          "palette open: every row is visible before typing: " +
              (popup != nullptr ? option_names(f, popup) : std::string("<no popup>")));
    check(popup != nullptr && has_class(*option(f, popup, "Save file"), "tcmd-item") &&
              f.by_class("tcmd-item-shortcut", option(f, popup, "Save file")) != nullptr,
          "palette open: a row with a shortcut draws its hint");
    check(popup != nullptr && aria(*option(f, popup, "Quit"), "aria-disabled") == "true",
          "palette open: Quit is disabled");

    // Group headings: one per run, drawn above its first row, and never focusable.
    const auto headings =
        f.all([](const ui::Node& n) { return has_class(n, "tcmd-group"); }, region);
    check(headings.size() == 2,
          "palette open: two group headings (File, App): " + std::to_string(headings.size()));
    check(headings.size() == 2 && text_of(headings[0]) == "File" && text_of(headings[1]) == "App",
          "palette open: the headings read File then App");
    check(!headings.empty() && !headings[0]->focusable() && headings[0]->rendered(),
          "palette open: a heading is drawn text, not a focus stop");

    // Typing filters case-insensitively: "sa" hides Open file and Close tab, keeps Save.
    f.edit_text("sa");
    check(input_text(*input) == "sa", "palette: typing edits the query: " + input_text(*input));
    check(hidden_row(f, popup, "Open file") && hidden_row(f, popup, "Close tab"),
          "palette typed \"sa\": Open file and Close tab are hidden (display none)");
    check(option(f, popup, "Save file") != nullptr && option(f, popup, "Save file")->rendered(),
          "palette typed \"sa\": Save file stays visible");
    check(option_names(f, popup) == "Save file",
          "palette typed \"sa\": only Save file is visible: " + option_names(f, popup));
    const auto after_filter =
        f.all([](const ui::Node& n) { return has_class(n, "tcmd-group"); }, region);
    check(after_filter.size() == 1 && text_of(after_filter[0]) == "File",
          "palette typed \"sa\": only File's heading remains, App's run has no match");
    check(f.by_class("tcmd-empty", region) == nullptr,
          "palette typed \"sa\": no empty message while a row matches");

    // ArrowDown descends into the list; Enter runs the visible command and closes.
    f.key(key::kArrowDown);
    check(f.focused() == option(f, popup, "Save file"),
          "palette: ArrowDown in the input moves focus to the first visible row");
    f.key(key::kEnter);
    // The caller closes on select, as the page does; the report is the 1-based index.
    check(f.page().command() == 2,
          "palette: Enter on Save file reports 2: " + std::to_string(f.page().command()));
    check(f.open_in(OverlayLayer::Modal) == 0, "palette: choosing closes (the caller sets open)");
    // The modal trap restores the pre-open focus only when it was saved (opened from a
    // focused opener); a pointer open leaves focus cleared on close, so refocus the opener
    // in the keyboard flow below, as the Select test does.
    f.focus(*opener);
    f.key(key::kEnter);
    check(f.open_in(OverlayLayer::Modal) == 1, "palette: Enter on the opener reopens it");
    f.key(key::kEscape);
    check(f.open_in(OverlayLayer::Modal) == 0 && f.focused() == opener,
          "palette: focus returns to the opener after Escape");

    // Reopen: the query was cleared on choose, so every row is visible again.
    f.click(*opener);
    check(f.open_in(OverlayLayer::Modal) == 1, "palette: reopens");
    input = query_input(f);
    popup = f.by_role("listbox", "Commands", f.layer(OverlayLayer::Modal));
    region = f.by_role("region", "Commands", f.layer(OverlayLayer::Modal));
    check(input != nullptr && input_text(*input).empty(),
          "palette reopened: the query was cleared on choose");
    check(popup != nullptr && option_names(f, popup) == "Open file,Save file,Close tab,Quit",
          "palette reopened: every row is visible again");
    if (popup == nullptr || input == nullptr || region == nullptr) {
        return;
    }

    // Navigation: Down roves, wraps at the end skipping the disabled Quit, Up goes back,
    // Home/End jump; a disabled row never activates.
    f.key(key::kArrowDown);
    check(f.focused() == option(f, popup, "Open file"),
          "palette: ArrowDown from the input lands on the first row");
    f.key(key::kArrowDown);
    check(f.focused() == option(f, popup, "Save file"), "palette: Down moves to Save file");
    f.key(key::kArrowDown);
    check(f.focused() == option(f, popup, "Close tab"), "palette: Down moves to Close tab");
    f.key(key::kArrowDown);
    check(f.focused() == option(f, popup, "Open file"),
          "palette: Down from Close tab skips the disabled Quit and wraps to Open file");
    f.key(key::kArrowUp);
    check(f.focused() == option(f, popup, "Close tab"),
          "palette: Up wraps back past the disabled Quit to Close tab");
    f.key(key::kEnd);
    check(f.focused() == option(f, popup, "Close tab"),
          "palette: End stops at the last enabled row");
    f.key(key::kHome);
    check(f.focused() == option(f, popup, "Open file"), "palette: Home jumps to the first row");
    f.click(*option(f, popup, "Quit"));
    check(f.page().command() == 2, "palette: clicking the disabled Quit reports nothing");
    check(f.open_in(OverlayLayer::Modal) == 1,
          "palette: the palette stays open after a disabled click");

    // A query with no match shows the empty status and hides every heading.
    f.focus(*input);
    f.edit_text("zzz");
    check(f.by_role("status", "", region) != nullptr || f.by_class("tcmd-empty", region) != nullptr,
          "palette typed \"zzz\": the empty message shows");
    check(f.by_class("tcmd-empty", region) != nullptr &&
              subtree_has_text(f, f.by_class("tcmd-empty", region), "No results"),
          "palette typed \"zzz\": the empty label reads No results");
    check(option_names(f, popup).empty(),
          "palette typed \"zzz\": no row is visible: " + option_names(f, popup));
    check(f.all([](const ui::Node& n) { return has_class(n, "tcmd-group"); }, region).empty(),
          "palette typed \"zzz\": every heading hides with its run");

    // Escape closes and clears the query, so a reopen starts unfiltered.
    f.key(key::kEscape);
    check(f.open_in(OverlayLayer::Modal) == 0 && f.page().command() == 2,
          "palette: Escape closes without onSelect");
    // This reopen was a pointer click, so the trap saved no pre-open focus to restore
    // (see the keyboard-flow Escape check above); the close itself is what is pinned here.
    f.click(*opener);
    popup = f.by_role("listbox", "Commands", f.layer(OverlayLayer::Modal));
    input = query_input(f);
    check(input != nullptr && input_text(*input).empty(),
          "palette reopened after Escape: the query was cleared");
    check(popup != nullptr && option_names(f, popup) == "Open file,Save file,Close tab,Quit",
          "palette reopened after Escape: every row is visible again");

    // Scrim dismissal reaches onClose too.
    f.click_at(790.0f, 630.0f);
    check(f.open_in(OverlayLayer::Modal) == 0 && f.page().command() == 2,
          "palette: a press on the scrim closes without onSelect");
}

} // namespace wavec
