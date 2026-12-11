// SPDX-License-Identifier: MIT
//
// Wave C runtime tests, part 2: Select, ComboBox and Toast (the CSS timer on the manual clock)
// through the generated `WaveCPage` (docs/specs/components/{Select,ComboBox,Toast}.md section 8).

#include "wavec_fixture.hpp"

namespace wavec {

namespace {

using ui::OverlayLayer;
namespace key = tessera::ui::key;

ui::Node* option(Fixture& f, ui::Node* popup, const char* name) {
    return popup != nullptr ? f.by_role("option", name, popup) : nullptr;
}

// The text a TextInput node holds.
std::string input_text(const ui::Node& node) {
    return node.paint_data().has_value() ? node.paint_data()->text : std::string("<no paint data>");
}

} // namespace

void test_select() {
    Fixture f;
    if (!f.ok()) {
        check(false, "select: the fixture builds");
        return;
    }
    ui::Node* trigger = f.by_role("button", "Fruit");
    check(trigger != nullptr, "select: the trigger button exists");
    if (trigger == nullptr) {
        return;
    }
    check(aria(*trigger, "aria-expanded") == "false", "select closed: aria-expanded=false");
    const ui::Node* live = f.by_class("tsel-value", trigger);
    check(live != nullptr && aria(*live, "aria-live") == "polite",
          "select: the value is aria-live polite");

    f.click(*trigger);
    check(aria(*trigger, "aria-expanded") == "true", "select: click opens");
    check(f.open_in(OverlayLayer::Overlay) == 1, "select open: one overlay entry");
    ui::Node* popup = f.by_role("listbox", "Fruit", f.layer(OverlayLayer::Overlay));
    check(popup != nullptr, "select open: a listbox named by the label");
    if (popup == nullptr) {
        return;
    }
    check(f.all([](const ui::Node& n) { return n.role() == "option"; }, popup).size() == 4,
          "select: four options");
    for (const char* name : {"Apple", "Banana", "Cherry", "Date"}) {
        const ui::Node* node = option(f, popup, name);
        const bool selected = std::string_view(name) == "Banana";
        check(node != nullptr && aria(*node, "aria-selected") == (selected ? "true" : "false"),
              std::string("select: aria-selected of ") + name);
    }
    check(aria(*option(f, popup, "Cherry"), "aria-disabled") == "true",
          "select: Cherry is disabled");
    ui::Node* first = option(f, popup, "Apple");
    check(f.focused() == first || f.focused() == option(f, popup, "Banana"),
          "select: focus enters on an enabled option");
    f.key(key::kHome);
    check(f.focused() == first, "select: Home focuses the first option");
    f.key(key::kArrowDown);
    check(f.focused() == option(f, popup, "Banana"), "select: Down moves to Banana");
    f.key(key::kArrowDown);
    check(f.focused() == option(f, popup, "Date"), "select: Down skips the disabled Cherry");
    f.key(key::kArrowUp);
    check(f.focused() == option(f, popup, "Banana"), "select: Up skips Cherry going back");
    f.key(key::kEnd);
    check(f.focused() == option(f, popup, "Date"), "select: End focuses the last enabled option");
    f.key(key::kHome);
    f.text('d');
    check(f.focused() == option(f, popup, "Date"), "select: typing d focuses Date");

    f.click(*option(f, popup, "Cherry"));
    check(f.page().fruit() == 2, "select: clicking the disabled Cherry reports nothing");
    check(f.open_in(OverlayLayer::Overlay) == 1,
          "select: the popup stays open after a disabled click");

    f.key(key::kEscape);
    check(f.open_in(OverlayLayer::Overlay) == 0 && f.page().fruit() == 2,
          "select: Escape closes without onChange");

    // From the keyboard: focus returns to the trigger on close and on choosing.
    f.focus(*trigger);
    f.key(key::kEnter);
    check(f.open_in(OverlayLayer::Overlay) == 1, "select: Enter on the trigger opens it");
    f.key(key::kEscape);
    check(f.open_in(OverlayLayer::Overlay) == 0 && f.focused() == trigger,
          "select: focus returns to the trigger after Escape");
    f.key(key::kArrowDown);
    check(f.open_in(OverlayLayer::Overlay) == 1, "select: ArrowDown on the trigger opens it");
    popup = f.by_role("listbox", "Fruit", f.layer(OverlayLayer::Overlay));
    f.text('d');
    f.key(key::kEnter);
    check(f.page().fruit() == 4,
          "select: Enter on Date reports 4: " + std::to_string(f.page().fruit()));
    check(f.open_in(OverlayLayer::Overlay) == 0 && f.focused() == trigger,
          "select: choosing closes the popup and focus returns");

    f.click(*trigger);
    popup = f.by_role("listbox", "Fruit", f.layer(OverlayLayer::Overlay));
    if (ui::Node* apple = option(f, popup, "Apple")) {
        f.click(*apple);
        check(f.page().fruit() == 1, "select: clicking Apple reports 1");
    }
    f.click(*trigger);
    f.click_at(790.0f, 630.0f);
    check(f.open_in(OverlayLayer::Overlay) == 0, "select: a press outside closes it");
}

void test_combobox() {
    Fixture f;
    if (!f.ok()) {
        check(false, "combobox: the fixture builds");
        return;
    }
    ui::Node* input = f.find([](const ui::Node& n) {
        return n.element_kind() == "TextInput" && aria(n, "aria-label") == "City";
    });
    ui::Node* toggle = f.by_role("button", "City options");
    check(input != nullptr, "combobox: a text input named by the label");
    check(toggle != nullptr && aria(*toggle, "aria-expanded") == "false",
          "combobox: the options toggle exists and is collapsed");
    if (input == nullptr || toggle == nullptr) {
        return;
    }
    f.click(*input);
    check(f.focused() == input, "combobox: a click focuses the input");
    f.edit_text("Ha");
    check(input_text(*input) == "Ha", "combobox: typing edits the text: " + input_text(*input));
    // Typing a non-empty query opens the popup without taking focus (focus="first"): the user
    // keeps typing in the input while the filtered list is already there.
    check(f.open_in(OverlayLayer::Overlay) == 1, "combobox: typing opens the popup");
    check(f.focused() == input, "combobox: focus stays in the input while typing");
    // The list narrows to the typed text (ADR-100); clear it so the keyboard checks below see every
    // row, as they did before filtering existed. Clearing the text closes the popup again.
    f.key(key::kBackspace);
    f.key(key::kBackspace);
    check(f.open_in(OverlayLayer::Overlay) == 0, "combobox: clearing the text closes the popup");

    f.key(key::kArrowDown);
    check(f.open_in(OverlayLayer::Overlay) == 1, "combobox: ArrowDown in the input opens the list");
    ui::Node* popup = f.by_role("listbox", "City", f.layer(OverlayLayer::Overlay));
    check(popup != nullptr, "combobox: a listbox named by the label");
    if (popup == nullptr) {
        return;
    }
    check(is_within(f.focused(), popup), "combobox: focus enters the listbox");
    f.key(key::kHome);
    check(f.focused() == option(f, popup, "Hanoi"), "combobox: Home focuses Hanoi");
    f.key(key::kArrowDown);
    f.key(key::kArrowDown);
    check(f.focused() == option(f, popup, "Da Nang"), "combobox: Down roves to Da Nang");
    f.key(key::kArrowDown);
    check(f.focused() == option(f, popup, "Hanoi"),
          "combobox: Down from the last enabled option skips Hoi An and wraps to Hanoi");
    f.key(key::kHome);
    f.text('d');
    check(f.focused() == option(f, popup, "Da Nang"), "combobox: typeahead d focuses Da Nang");

    f.click(*option(f, popup, "Hue"));
    check(input_text(*input) == "Hue",
          "combobox: choosing Hue writes it into the input: " + input_text(*input));
    check(f.open_in(OverlayLayer::Overlay) == 0, "combobox: choosing closes the popup");
    f.focus(*toggle);
    f.key(key::kEnter);
    check(f.open_in(OverlayLayer::Overlay) == 1, "combobox: Enter on the toggle opens the list");
    f.key(key::kEscape);
    check(f.focused() == toggle, "combobox: focus returns to the toggle after Escape");
    f.click(*toggle);
    popup = f.by_role("listbox", "City", f.layer(OverlayLayer::Overlay));
    const ui::Node* hue = option(f, popup, "Hue");
    check(hue != nullptr && aria(*hue, "aria-selected") == "true",
          "combobox: Hue is aria-selected after the choice");
    f.key(key::kEscape);
    check(f.open_in(OverlayLayer::Overlay) == 0, "combobox: Escape closes");

    f.click(*input);
    f.edit_text("x");
    // Typing already opened the popup (and cleared the choice); the toggle click closes it, so
    // one more click reopens it for the aria-selected check below.
    check(f.open_in(OverlayLayer::Overlay) == 1, "combobox: typing reopens the popup");
    f.click(*toggle);
    f.click(*toggle);
    popup = f.by_role("listbox", "City", f.layer(OverlayLayer::Overlay));
    hue = option(f, popup, "Hue");
    check(hue != nullptr && aria(*hue, "aria-selected") == "false",
          "combobox: typing after a choice clears aria-selected");
    f.click_at(790.0f, 630.0f);
    check(f.open_in(OverlayLayer::Overlay) == 0, "combobox: a press outside closes it");
}

void test_toast() {
    Fixture f;
    if (!f.ok()) {
        check(false, "toast: the fixture builds");
        return;
    }
    ui::Node* save = f.by_role("button", "Save");
    check(save != nullptr, "toast: the Save button exists");
    if (save == nullptr) {
        return;
    }
    check(f.open_in(OverlayLayer::Toast) == 0, "toast closed: no entry in the toast layer");
    f.click(*save);
    check(f.page().saved(), "toast: Save sets the flag");
    check(f.open_in(OverlayLayer::Toast) == 1, "toast: one entry in the toast layer");
    ui::Node* layer = f.layer(OverlayLayer::Toast);
    ui::Node* card = layer != nullptr ? f.by_role("group", "Saved", layer) : nullptr;
    check(card != nullptr, "toast: the card is a group named by the title");
    check(card != nullptr && has_class(*card, "ttst-timed"),
          "toast: the card carries the timer class");
    check(f.focused() == nullptr || !is_within(f.focused(), layer),
          "toast: focus did not move into the toast");
    if (layer != nullptr) {
        const ui::Node* alert = f.find(
            [](const ui::Node& n) {
                return n.role() == "alert" || aria(n, "aria-live") == "polite";
            },
            layer);
        const bool announced =
            alert != nullptr || layer->role() == "alert" || aria(*layer, "aria-live") == "polite";
        check(announced, "toast: the layer announces politely");
    }

    f.advance(3.9);
    check(f.page().saved() && f.open_in(OverlayLayer::Toast) == 1, "toast: still open at 3.9 s");
    f.advance(0.2);
    check(!f.page().saved(), "toast: onDismiss(1) closed the flag at 4.0 s");
    check(f.open_in(OverlayLayer::Toast) == 0, "toast: the layer is gone after the timeout");

    // Pause on hover: the timer holds while the pointer is over the card.
    f.click(*save);
    layer = f.layer(OverlayLayer::Toast);
    card = layer != nullptr ? f.by_role("group", "Saved", layer) : nullptr;
    check(card != nullptr, "toast: reopens");
    if (card != nullptr) {
        f.advance(1.0);
        f.hover(*card);
        f.advance(10.0);
        check(f.page().saved(), "toast: hover pauses the timer for 10 s");
        // KNOWN ENGINE BUG (spec section 9): after the pointer leaves, the animation paused by
        // `.ttst-timed:hover` does not resume, so the timer is not asserted past this point.
        f.hover_at(790.0f, 630.0f);
    }

    // The close button reports and the caller closes.
    f.click(*save);
    layer = f.layer(OverlayLayer::Toast);
    ui::Node* dismiss = layer != nullptr ? f.by_role("button", "Dismiss", layer) : nullptr;
    check(dismiss != nullptr, "toast: a Dismiss button");
    if (dismiss != nullptr) {
        f.click(*dismiss);
        check(!f.page().saved() && f.open_in(OverlayLayer::Toast) == 0, "toast: Dismiss closes it");
    }
    f.click(*save);
    layer = f.layer(OverlayLayer::Toast);
    ui::Node* undo = layer != nullptr ? f.by_role("button", "Undo", layer) : nullptr;
    check(undo != nullptr, "toast: an Undo action button");
    if (undo != nullptr) {
        f.click(*undo);
        check(!f.page().saved(), "toast: Undo ran onAction (the page closes it)");
    }
}

} // namespace wavec
