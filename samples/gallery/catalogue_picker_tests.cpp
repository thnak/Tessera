// SPDX-License-Identifier: MIT
//
// Catalogue runtime tests, part 3: the date components of the wave D and wave E pages that keep
// their own value. A handler reports before it moves its state (a later statement reads what a
// setter wrote), so a change is reported once and a range takes two presses.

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
