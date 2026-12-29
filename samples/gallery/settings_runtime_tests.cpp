// SPDX-License-Identifier: MIT

// Headless interaction test of the Settings starter template (issues #240, #527 and #1064), through
// the generated `SettingsPage` in the window fixture (real layout, hit testing, overlay host and
// InputRouter): pointer and keyboard reach the page state through library Switch, Checkbox, Radio,
// Select, Details, Button and Tooltip, Save commits the edits, and the accessibility contract
// (role, name, `aria-checked`, `aria-expanded`, `aria-valuenow`) follows the state. Building this
// file is also the codegen compile test of the template. No GPU, no wall clock.

#include "wavec_fixture.hpp"

#include <iostream>
#include <string>
#include <string_view>
#include <vector>

namespace {

namespace ui = tessera::ui;
namespace key = tessera::ui::key;
using wavec::aria;
using wavec::check;
using wavec::has_class;
using Fixture = wavec::PageFixture<gallery::SettingsPage>;

std::size_t count_class(Fixture& f, std::string_view name) {
    return f.all([&](const ui::Node& node) { return has_class(node, name); }).size();
}

void test_structure(Fixture& f) {
    // The page is built from the stage-1 library components (#1063): one Card, eight Stacks, six
    // Headings, six Dividers and the footer Spacer.
    check(count_class(f, "tcard") == 1, "the page sits in one Card");
    check(count_class(f, "tstk") == 8, "eight Stacks arrange the sections and footer");
    check(count_class(f, "thd") == 6, "six Headings title the sections");
    check(count_class(f, "tdiv") == 6, "six Dividers separate the sections");
    check(count_class(f, "tspc") == 1, "one Spacer pushes the Save button to the end");
    std::string levels;
    for (const ui::Node* node : f.all([](const ui::Node& n) { return has_class(n, "thd"); })) {
        check(node->role() == "heading", "a Settings Heading is a heading");
        levels += aria(*node, "aria-level");
    }
    check(levels == "122222", "the Settings headings outline: " + levels);

    ui::Node* bar = f.find([](const ui::Node& n) { return n.role() == "progressbar"; });
    check(bar != nullptr && aria(*bar, "aria-valuenow") == "62" &&
              aria(*bar, "aria-valuemax") == "100",
          "storage exposes 62 of 100");

    // The display name is the library TextField (#1064): one focusable textbox named by its label.
    const auto fields = f.all([](const ui::Node& n) { return n.element_kind() == "TextInput"; });
    check(fields.size() == 1, "one text field: " + std::to_string(fields.size()));
    if (fields.size() == 1) {
        check(aria(*fields[0], "aria-label") == "Display name", "the label names the textbox");
        f.focus(*fields[0]);
        check(f.focused() == fields[0], "focus moves to the textbox");
    }
}

void test_toggles(Fixture& f) {
    ui::Node* email = f.by_role("switch", "Email notifications");
    ui::Node* push = f.by_role("switch", "Push notifications");
    ui::Node* digest = f.by_role("checkbox", "Weekly digest");
    ui::Node* comfortable = f.by_role("radio", "Comfortable");
    ui::Node* compact = f.by_role("radio", "Compact");
    ui::Node* motion = f.by_role("switch", "Reduce motion");
    ui::Node* save = f.by_role("button", "Save");
    check(email != nullptr && push != nullptr && digest != nullptr && comfortable != nullptr &&
              compact != nullptr && motion != nullptr && save != nullptr,
          "the controls carry their role and name");
    if (wavec::failures != 0) {
        return;
    }
    check(aria(*email, "aria-checked") == "true", "email starts on");
    check(aria(*push, "aria-checked") == "false", "push starts off");
    check(aria(*comfortable, "aria-checked") == "true", "Comfortable starts selected");
    check(f.page().edits() == 0 && f.page().saves() == 0, "no edits and no saves yet");

    f.click(*push);
    check(aria(*push, "aria-checked") == "true" && f.page().edits() == 1, "a click turns push on");
    f.focus(*email);
    f.key(key::kSpace);
    check(aria(*email, "aria-checked") == "false" && f.page().edits() == 2,
          "Space turns email off");
    f.focus(*motion);
    f.key(key::kEnter);
    check(aria(*motion, "aria-checked") == "true" && f.page().edits() == 3,
          "Enter turns motion on");
    f.click(*digest);
    check(aria(*digest, "aria-checked") == "false", "a click clears the digest checkbox");
    f.click(*compact);
    check(aria(*compact, "aria-checked") == "true" && aria(*comfortable, "aria-checked") == "false",
          "choosing Compact moves the selection");
    f.focus(*compact);
    f.key(key::kArrowUp);
    check(aria(*comfortable, "aria-checked") == "true" && f.focused() == comfortable,
          "ArrowUp roves to Comfortable and selects it");
    check(f.page().edits() == 6 && f.page().saves() == 0, "six edits, still unsaved");
    f.click(*save);
    check(f.page().saves() == 6, "Save commits the edit count");
    f.focus(*save);
    f.key(key::kEnter);
    check(f.page().saves() == 6, "a second Save with no new edit changes nothing");

    ui::Node* advanced = f.by_role("button", "Advanced");
    check(advanced != nullptr && aria(*advanced, "aria-expanded") == "false",
          "Advanced starts closed");
    if (advanced == nullptr) {
        return;
    }
    f.focus(*advanced);
    f.key(key::kEnter);
    check(aria(*advanced, "aria-expanded") == "true", "Enter opens Advanced");
    ui::Node* telemetry = f.by_role("checkbox", "Share diagnostics");
    check(telemetry != nullptr, "the diagnostics checkbox exists");
    if (telemetry != nullptr) {
        f.focus(*telemetry);
        f.key(key::kSpace);
        check(aria(*telemetry, "aria-checked") == "true" && f.page().edits() == 7,
              "the diagnostics checkbox is an edit");
    }
}

void test_language_select(Fixture& f) {
    ui::Node* trigger = f.by_role("button", "Language");
    check(trigger != nullptr, "the language Select has a trigger");
    if (trigger == nullptr) {
        return;
    }
    check(aria(*trigger, "aria-expanded") == "false", "the list starts closed");
    check(f.page().language() == 1, "United States English is chosen first");
    const int edits = f.page().edits();

    // Pointer: open, choose the third language.
    f.click(*trigger);
    ui::Node* list = f.by_role("listbox", "Language", f.layer(ui::OverlayLayer::Overlay));
    check(list != nullptr && aria(*trigger, "aria-expanded") == "true", "a click opens the list");
    if (list == nullptr) {
        return;
    }
    ui::Node* german = f.by_role("option", "Deutsch (Deutschland)", list);
    check(german != nullptr, "the options are listed");
    if (german != nullptr) {
        f.click(*german);
    }
    check(f.page().language() == 3 && f.page().edits() == edits + 1,
          "choosing Deutsch reports position 3: " + std::to_string(f.page().language()));
    check(f.open_in(ui::OverlayLayer::Overlay) == 0, "choosing closes the list");

    // Keyboard: open with Enter, move with the arrows, choose with Enter; focus returns.
    f.focus(*trigger);
    f.key(key::kEnter);
    check(f.open_in(ui::OverlayLayer::Overlay) == 1, "Enter opens the list");
    f.key(key::kArrowDown);
    f.key(key::kEnter);
    check(f.page().language() == 2 && f.page().edits() == edits + 2,
          "ArrowDown and Enter choose the second language: " + std::to_string(f.page().language()));
    check(f.focused() == trigger, "focus returns to the trigger");
    f.key(key::kEnter);
    f.key(key::kEscape);
    check(f.open_in(ui::OverlayLayer::Overlay) == 0 && f.page().language() == 2,
          "Escape closes without a change");
}

void test_tooltip(Fixture& f) {
    ui::Node* save = f.by_role("button", "Save");
    ui::Node* email = f.by_role("switch", "Email notifications");
    check(save != nullptr && email != nullptr, "the Save button exists");
    if (save == nullptr || email == nullptr) {
        return;
    }
    f.focus(*email);
    check(f.open_in(ui::OverlayLayer::Tooltip) == 0, "no hint at rest");
    f.hover(*save);
    check(f.open_in(ui::OverlayLayer::Tooltip) == 1, "hovering Save shows the hint");
    f.hover(*email);
    f.advance(0.5);
    check(f.open_in(ui::OverlayLayer::Tooltip) == 0, "leaving hides the hint");
    f.focus(*save);
    f.frame();
    check(f.open_in(ui::OverlayLayer::Tooltip) == 1, "focusing Save shows the hint");
    check(f.focused() == save, "the hint takes no focus");
    f.key(key::kEscape);
    check(f.open_in(ui::OverlayLayer::Tooltip) == 0, "Escape dismisses the hint");
}

} // namespace

int main() {
    Fixture f(1200.0f);
    if (!f.ok()) {
        std::cerr << "FAIL: the fixture builds\n";
        return 1;
    }
    test_structure(f);
    test_toggles(f);
    test_language_select(f);
    test_tooltip(f);
    if (wavec::failures != 0) {
        std::cerr << wavec::failures << " check(s) failed\n";
        return 1;
    }
    std::cout << "settings_runtime: ok\n";
    return 0;
}
