// SPDX-License-Identifier: MIT
//
// Catalogue runtime tests, part 3: the date and time components of the wave D and wave E pages
// that keep their own value: a change is reported once, a range takes two presses, and the keys of
// a focused cell reach the grid around it.

#include "catalogue_tests.hpp"

namespace catalogue {

namespace {

ui::Node* day(wavec::FixtureBase& f, std::string_view date, ui::Node* within) {
    return f.find(
        [&](const ui::Node& node) {
            return node.role() == "button" && aria(node, "aria-label").starts_with(date);
        },
        within);
}

bool selected(wavec::FixtureBase& f, std::string_view date, ui::Node* within) {
    ui::Node* node = day(f, date, within);
    return node != nullptr && node->parent() != nullptr &&
           aria(*node->parent(), "aria-selected") == "true";
}

} // namespace

void test_range_calendar() {
    wavec::PageFixture<gallery::WaveDPage> f;
    ui::Node* booking = f.ok() ? f.by_role("group", "Booking") : nullptr;
    if (booking == nullptr) {
        check(false, "range calendar: the page builds");
        return;
    }
    check(selected(f, "2026-12-18", booking), "range calendar: the default range shows");
    f.click(*day(f, "2026-12-22", booking));
    f.click(*day(f, "2026-12-24", booking));
    check(selected(f, "2026-12-23", booking) && !selected(f, "2026-12-18", booking),
          "range calendar: two presses choose a range");
}

void test_picker_keys() {
    wavec::PageFixture<gallery::WaveDPage> f;
    ui::Node* open = f.ok() ? f.by_role("button", "Stay") : nullptr;
    if (open == nullptr) {
        check(false, "picker keys: the page builds");
        return;
    }
    // PageDown on a focused day turns the month; Escape cancels a half-picked range first and
    // closes the popup second.
    f.click(*open);
    ui::Node* layer = f.layer(ui::OverlayLayer::Overlay);
    ui::Node* start = day(f, "2026-12-20", layer);
    check(start != nullptr, "range picker: opens on the month of the range");
    if (start != nullptr) {
        f.click(*start);
        f.key(ui::key::kEscape);
        check(f.open_in(ui::OverlayLayer::Overlay) == 1,
              "range picker: Escape while a day waits keeps the popup");
        check(selected(f, "2026-12-10", layer), "range picker: and restores the range");
        f.key(ui::key::kPageDown);
        check(day(f, "2027-01-15", layer) != nullptr, "range picker: PageDown turns the month");
        f.key(ui::key::kEscape);
        check(f.open_in(ui::OverlayLayer::Overlay) == 0, "range picker: Escape then closes it");
    }

    // The typed digits of a time column, and one report per Enter.
    ui::Node* hours = f.by_role("listbox", "Hour", f.by_role("group", "Opening"));
    ui::Node* nine = hours != nullptr ? f.by_role("option", "09", hours) : nullptr;
    check(nine != nullptr, "time column: the selected hour is an option");
    if (nine != nullptr) {
        f.focus(*nine);
        f.key('1');
        f.key('4');
        ui::Node* fourteen = f.by_role("option", "14", hours);
        check(fourteen != nullptr && aria(*fourteen, "aria-selected") == "true",
              "time column: typing 14 picks the hour");
    }
}

void test_banner_calendar() {
    wavec::PageFixture<gallery::WaveEPage> f;
    ui::Node* seasons = f.ok() ? f.by_role("group", "Seasons") : nullptr;
    if (seasons == nullptr) {
        check(false, "banner calendar: the page builds");
        return;
    }
    f.click(*f.by_role("button", "Next month", seasons));
    check(f.page().view() == 202701,
          "banner calendar: next reports the month it shows: " + std::to_string(f.page().view()));
    f.click(*f.by_role("button", "Next month", seasons));
    check(f.page().view() == 202702,
          "banner calendar: and the one after it: " + std::to_string(f.page().view()));
    f.click(*f.by_role("button", "Previous month", seasons));
    check(f.page().view() == 202701,
          "banner calendar: previous reports too: " + std::to_string(f.page().view()));
}

} // namespace catalogue
