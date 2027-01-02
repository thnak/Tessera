// SPDX-License-Identifier: MIT
//
// Catalogue runtime tests of the value-shaped form tags (#1132, #1133) through the generated
// `FormTagsPage`: a choice in a `<select>` reaches the caller's state as the option's string value,
// a disabled option is not chosen, and the date, time and file inputs speak HTML's strings.

#include "catalogue_tests.hpp"

namespace catalogue {

namespace {

// The popup of the trigger named `label`, opened; null when it did not open.
ui::Node* open_popup(wavec::FixtureBase& f, std::string_view label) {
    ui::Node* trigger = f.by_role("button", label);
    if (trigger == nullptr) {
        check(false, "form tags: a trigger named " + std::string(label));
        return nullptr;
    }
    f.click(*trigger);
    ui::Node* layer = f.layer(ui::OverlayLayer::Overlay);
    check(f.open_in(ui::OverlayLayer::Overlay) == 1, "form tags: " + std::string(label) + " opens");
    return layer;
}

ui::Node* option(wavec::FixtureBase& f, std::string_view label, ui::Node* within) {
    return f.find(
        [&](const ui::Node& node) {
            return node.role() == "option" && aria(node, "aria-label") == label;
        },
        within);
}

} // namespace

void test_form_tag_select() {
    wavec::PageFixture<gallery::FormTagsPage> f;
    if (!f.ok()) {
        check(false, "form tags: the page builds");
        return;
    }
    ui::Node* layer = open_popup(f, "Fruit");
    ui::Node* banana = option(f, "Banana", layer);
    ui::Node* cherry = option(f, "Cherry", layer);
    check(banana != nullptr && aria(*banana, "aria-selected") == "true",
          "select: the controlled value is the selected option");
    if (cherry == nullptr) {
        check(false, "select: a static option is listed");
        return;
    }
    f.click(*cherry);
    check(f.page().fruit() == "cherry", "select: onChange gives the value: " + f.page().fruit());
    check(f.open_in(ui::OverlayLayer::Overlay) == 0, "select: choosing closes the popup");

    // Uncontrolled, options from a list, the setter as the handler.
    layer = open_popup(f, "Drink");
    ui::Node* none = option(f, "None", layer);
    ui::Node* coffee = option(f, "Coffee", layer);
    ui::Node* water = option(f, "Water", layer);
    check(none != nullptr && aria(*none, "aria-selected") == "true",
          "select: an uncontrolled one shows the first option");
    check(coffee != nullptr && aria(*coffee, "aria-disabled") == "true",
          "select: a mapped option keeps its disabled state");
    if (water == nullptr) {
        check(false, "select: the mapped options are listed");
        return;
    }
    f.click(*water);
    check(f.page().drink() == "water", "select: the setter gets the value: " + f.page().drink());
    layer = open_popup(f, "Drink");
    water = option(f, "Water", layer);
    check(water != nullptr && aria(*water, "aria-selected") == "true",
          "select: the uncontrolled choice is kept");
}

void test_form_tag_inputs() {
    wavec::PageFixture<gallery::FormTagsPage> f;
    if (!f.ok()) {
        check(false, "form tags: the page builds");
        return;
    }
    ui::Node* layer = open_popup(f, "Day");
    ui::Node* cell = f.find(
        [](const ui::Node& node) {
            return node.role() == "button" && aria(node, "aria-label").starts_with("2026-12-22");
        },
        layer);
    if (cell == nullptr) {
        check(false, "date: the calendar opens on the month of the value");
        return;
    }
    f.click(*cell);
    check(f.page().day() == "2026-12-22", "date: onChange gives yyyy-mm-dd: " + f.page().day());

    layer = open_popup(f, "At");
    ui::Node* hours = f.by_role("listbox", "Hour", layer);
    ui::Node* fourteen = hours != nullptr ? f.by_role("option", "14", hours) : nullptr;
    if (fourteen == nullptr) {
        check(false, "time: the hour column opens");
        return;
    }
    // The column shows nine hours; the rest are reached by scrolling it.
    check(hours->scrollable_y() && ui::scroll_into_view(*fourteen), "time: the column scrolls");
    f.frame(0.0);
    f.click(*fourteen);
    check(f.page().at() == "14:30", "time: onChange gives HH:MM: " + f.page().at());
    f.key(ui::key::kEscape);

    ui::Node* zone = f.by_role("button", "Photo Browse");
    if (zone == nullptr) {
        check(false, "file: the zone is a button named by the label");
        return;
    }
    f.click(*zone);
    check(f.page().browsed() == 1 && f.page().file() == "cat.png", "file: onClick runs the picker");
    ui::Node* clear = f.by_role("button", "Clear file");
    if (clear == nullptr) {
        check(false, "file: a chosen file can be cleared");
        return;
    }
    f.click(*clear);
    check(f.page().file().empty(), "file: clearing reports the empty string");

    // A named handler, a mixed-text label and a conditional option (browsed is 1 by now).
    layer = open_popup(f, "Size");
    ui::Node* medium = option(f, "Medium 1", layer);
    ui::Node* large = option(f, "Large", layer);
    check(medium != nullptr && aria(*medium, "aria-selected") == "true",
          "select: defaultValue chooses the option");
    if (large == nullptr) {
        check(false, "select: a conditional option appears");
        return;
    }
    f.click(*large);
    check(f.page().size() == "l", "select: a named handler reads e.target.value");
}

} // namespace catalogue
