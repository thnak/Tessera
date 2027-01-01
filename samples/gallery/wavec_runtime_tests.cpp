// SPDX-License-Identifier: MIT
//
// Wave C runtime tests, part 3: Calendar and DatePicker through the generated `WaveCPage`
// (docs/specs/components/{Calendar,DatePicker}.md section 8), and the test binary's main.

#include "wavec_fixture.hpp"

#include <iostream>

namespace wavec {

namespace {

using ui::OverlayLayer;
namespace key = tessera::ui::key;

std::string text_of(const ui::Node* node) {
    return node != nullptr && node->paint_data().has_value() ? node->paint_data()->text
                                                             : std::string("<none>");
}

ui::Node* day(Fixture& f, ui::Node* within, const char* iso) {
    return f.by_role("button", iso, within);
}

} // namespace

void test_calendar() {
    Fixture f;
    if (!f.ok()) {
        check(false, "calendar: the fixture builds");
        return;
    }
    ui::Node* cal = f.by_role("group", "Pick a date");
    check(cal != nullptr, "calendar: a group named by the label");
    if (cal == nullptr) {
        return;
    }
    check(f.by_role("grid", "Pick a date", cal) != nullptr, "calendar: a grid inside");
    check(text_of(f.by_class("tcal-month", cal)) == "December" &&
              text_of(f.by_class("tcal-year", cal)) == "2026",
          "calendar: the title shows December 2026: " + text_of(f.by_class("tcal-month", cal)) +
              " " + text_of(f.by_class("tcal-year", cal)));
    std::string header;
    for (const ui::Node* node :
         f.all([](const ui::Node& n) { return n.role() == "columnheader"; }, cal)) {
        header += (header.empty() ? "" : ",") + aria(*node, "aria-label");
    }
    check(header == "Mo,Tu,We,Th,Fr,Sa,Su", "calendar: the week starts on Monday: " + header);
    check(day(f, cal, "2026-12-01") != nullptr, "calendar: 2026-12-01 exists");
    check(day(f, cal, "2026-11-30") == nullptr, "calendar: no 2026-11-30 button");
    check(day(f, cal, "2026-12-31") != nullptr && day(f, cal, "2027-01-01") == nullptr,
          "calendar: December has 31 day buttons and no spill");
    ui::Node* first_row = f.by_class("tcal-row", cal);
    check(first_row != nullptr, "calendar: rows exist");
    // The first data row: skip the weekday header row; December 1 is a Tuesday, so one blank cell.
    std::vector<ui::Node*> rows = f.all(
        [](const ui::Node& n) { return n.role() == "row" && !has_class(n, "tcal-weekdays"); }, cal);
    check(rows.size() == 6, "calendar: six data rows: " + std::to_string(rows.size()));
    if (rows.size() == 6) {
        const auto cells = f.all([](const ui::Node& n) { return n.role() == "gridcell"; }, rows[0]);
        check(cells.size() == 7 && aria(*cells[0], "aria-hidden") == "true" &&
                  aria(*cells[1], "aria-hidden") == "false",
              "calendar: the first row has one blank cell before Tue 1");
        check(rows[5]->world_bounds().height == 0.0f, "calendar: the sixth row is collapsed");
        check(rows[4]->world_bounds().height > 0.0f, "calendar: the fifth row is shown");
    }
    ui::Node* today = day(f, cal, "2026-12-08");
    check(today != nullptr && aria(*today, "aria-current") == "date",
          "calendar: today is aria-current=date");
    check(today != nullptr && today->parent() != nullptr &&
              aria(*today->parent(), "aria-selected") == "true",
          "calendar: the selected value's gridcell is aria-selected");

    ui::Node* prev = f.by_role("button", "Previous month", cal);
    ui::Node* next = f.by_role("button", "Next month", cal);
    check(prev != nullptr && aria(*prev, "aria-disabled") == "true",
          "calendar: previous is disabled at the minimum month");
    check(next != nullptr && aria(*next, "aria-disabled") == "false", "calendar: next is enabled");

    ui::Node* fifteen = day(f, cal, "2026-12-15");
    if (fifteen != nullptr) {
        f.click(*fifteen);
        check(f.page().day() == 20261215,
              "calendar: clicking the 15th reports 20261215: " + std::to_string(f.page().day()));
        check(fifteen->parent() != nullptr && aria(*fifteen->parent(), "aria-selected") == "true",
              "calendar: the controlled value follows the caller");
    }
    // Keyboard: focus a day, arrows rove, PageDown/PageUp change the month.
    ui::Node* d8 = day(f, cal, "2026-12-08");
    if (d8 != nullptr) {
        f.focus(*d8);
        f.key(key::kArrowRight);
        check(f.focused() == day(f, cal, "2026-12-09"),
              "calendar: ArrowRight moves to the next day");
        f.key(key::kArrowLeft);
        check(f.focused() == day(f, cal, "2026-12-08"), "calendar: ArrowLeft moves back");
        f.key(key::kPageDown);
        check(text_of(f.by_class("tcal-month", cal)) == "January" &&
                  text_of(f.by_class("tcal-year", cal)) == "2027",
              "calendar: PageDown shows January 2027");
        check(aria(*f.by_role("button", "Next month", cal), "aria-disabled") == "true",
              "calendar: next is disabled at the maximum month");
        f.key(key::kPageDown);
        check(text_of(f.by_class("tcal-month", cal)) == "January",
              "calendar: PageDown stops at the maximum");
        f.key(key::kPageUp);
        check(text_of(f.by_class("tcal-month", cal)) == "December" &&
                  text_of(f.by_class("tcal-year", cal)) == "2026",
              "calendar: PageUp shows December 2026");
        check(aria(*f.by_role("button", "Previous month", cal), "aria-disabled") == "true",
              "calendar: previous is disabled at the minimum month");
        f.key(key::kPageUp);
        check(text_of(f.by_class("tcal-month", cal)) == "December",
              "calendar: PageUp stops at the minimum");
    }
    next = f.by_role("button", "Next month", cal);
    f.click(*next);
    check(text_of(f.by_class("tcal-month", cal)) == "January",
          "calendar: the next button advances");
    check(day(f, cal, "2027-01-31") != nullptr && day(f, cal, "2027-01-32") == nullptr,
          "calendar: January has 31 days");
    f.click(*f.by_role("button", "Previous month", cal));
    check(text_of(f.by_class("tcal-month", cal)) == "December", "calendar: previous goes back");
}

void test_datepicker() {
    Fixture f;
    if (!f.ok()) {
        check(false, "datepicker: the fixture builds");
        return;
    }
    ui::Node* field = f.by_role("button", "Departure");
    check(field != nullptr, "datepicker: the field button exists");
    if (field == nullptr) {
        return;
    }
    check(aria(*field, "aria-expanded") == "false", "datepicker closed: aria-expanded=false");
    check(text_of(f.by_class("tdp-value", field)) == "Select a date",
          "datepicker: the placeholder shows: " + text_of(f.by_class("tdp-value", field)));
    check(f.open_in(OverlayLayer::Overlay) == 0, "datepicker closed: no overlay entry");

    f.click(*field);
    check(aria(*field, "aria-expanded") == "true", "datepicker: click opens");
    ui::Node* layer = f.layer(OverlayLayer::Overlay);
    ui::Node* dialog = layer != nullptr ? f.by_role("dialog", "Departure", layer) : nullptr;
    check(dialog != nullptr, "datepicker open: a dialog named by the label");
    if (dialog == nullptr) {
        return;
    }
    check(f.by_role("group", "Departure", dialog) != nullptr, "datepicker: the calendar is inside");
    check(is_within(f.focused(), dialog), "datepicker open: focus is inside the dialog");
    const ui::Node* before = day(f, dialog, "2026-12-07");
    check(before != nullptr && aria(*before, "aria-disabled") == "true",
          "datepicker: a day before min is disabled");
    ui::Node* blocked = day(f, dialog, "2026-12-07");
    if (blocked != nullptr) {
        f.click(*blocked);
        check(f.page().day() == 20261208, "datepicker: a disabled day does not report");
        check(f.open_in(OverlayLayer::Overlay) == 1, "datepicker: a disabled day keeps it open");
    }

    f.key(key::kEscape);
    check(f.open_in(OverlayLayer::Overlay) == 0 && f.page().day() == 20261208,
          "datepicker: Escape closes without changing the date");

    // From the keyboard: focus returns to the field after Escape and after picking.
    f.focus(*field);
    f.key(key::kEnter);
    check(f.open_in(OverlayLayer::Overlay) == 1, "datepicker: Enter on the field opens it");
    f.key(key::kEscape);
    check(f.open_in(OverlayLayer::Overlay) == 0 && f.focused() == field,
          "datepicker: focus returns to the field after Escape");
    f.key(key::kEnter);
    layer = f.layer(OverlayLayer::Overlay);
    dialog = layer != nullptr ? f.by_role("dialog", "Departure", layer) : nullptr;
    ui::Node* fifteen = dialog != nullptr ? day(f, dialog, "2026-12-15") : nullptr;
    check(fifteen != nullptr, "datepicker: reopens with the 15th present");
    if (fifteen != nullptr) {
        f.focus(*fifteen);
        f.key(key::kEnter);
        check(f.page().day() == 20261215,
              "datepicker: picking the 15th reports 20261215: " + std::to_string(f.page().day()));
        check(f.open_in(OverlayLayer::Overlay) == 0 && aria(*field, "aria-expanded") == "false",
              "datepicker: picking closes the popup");
        check(text_of(f.by_class("tdp-value", field)) == "2026-12-15",
              "datepicker: the field shows 2026-12-15: " + text_of(f.by_class("tdp-value", field)));
        check(f.focused() == field, "datepicker: focus returns to the field after picking");
    }
    f.click(*field);
    check(f.open_in(OverlayLayer::Overlay) == 1, "datepicker: opens again");
    f.click_at(790.0f, 630.0f);
    check(f.open_in(OverlayLayer::Overlay) == 0, "datepicker: a press outside closes it");

    // A value changed from outside moves a controlled calendar to its month.
    f.click(*field);
    layer = f.layer(OverlayLayer::Overlay);
    dialog = layer != nullptr ? f.by_role("dialog", "Departure", layer) : nullptr;
    ui::Node* next = dialog != nullptr ? f.by_role("button", "Next month", dialog) : nullptr;
    check(next != nullptr, "datepicker: the popup has a next button");
    if (next == nullptr) {
        return;
    }
    f.click(*next);
    ui::Node* january = day(f, dialog, "2027-01-15");
    check(january != nullptr, "datepicker: January 15 is shown");
    if (january == nullptr) {
        return;
    }
    f.click(*january);
    ui::Node* cal = f.by_role("group", "Pick a date");
    check(cal != nullptr && text_of(f.by_class("tcal-month", cal)) == "January",
          "calendar: follows the value to January");
}

} // namespace wavec

int main() {
    wavec::test_dialog();
    wavec::test_alert_dialog();
    wavec::test_popover();
    wavec::test_tooltip();
    wavec::test_menu();
    wavec::test_select();
    wavec::test_combobox();
    wavec::test_toast();
    wavec::test_calendar();
    wavec::test_datepicker();
    wavec::test_multiselector();
    wavec::test_complexselector();
    wavec::test_commandpalette();
    wavec::test_multiselector_sheet();
    wavec::test_powersearch_sheet();
    wavec::test_transferlistselector_sheet();
    wavec::test_multiselector_default();
    wavec::test_transferlist_reorder();
    wavec::test_transferlist_selector_default();
    wavec::test_powersearch_editor();
    wavec::test_multiselector_search();
    wavec::test_powersearch_owned();
    wavec::test_transferlist_locked_and_controlled();
    if (wavec::failures != 0) {
        std::cerr << wavec::failures << " check(s) failed\n";
        return 1;
    }
    std::cout << "wavec_runtime: ok\n";
    return 0;
}
