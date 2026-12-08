// SPDX-License-Identifier: MIT
//
// Data grid selection by stable id: modes, toggle, range, select all, persistence across pages.

#include "tessera/ui/data_grid/selection_model.hpp"

#include <cstdint>
#include <cstdio>
#include <vector>

namespace {
int g_failures = 0;
void expect(bool ok, const char* what) {
    if (!ok) {
        ++g_failures;
        std::fprintf(stderr, "FAIL: %s\n", what);
    }
}

using namespace tessera::ui::data_grid;

bool is(const SelectionModel& m, std::vector<std::int64_t> want) {
    return std::vector<std::int64_t>(m.ids().begin(), m.ids().end()) == want;
}

void run() {
    const std::vector<std::int64_t> page{10, 20, 30, 40, 50};
    SelectionModel none;
    expect(!none.click(10, page, {}) && none.count() == 0, "none mode never selects");

    SelectionModel one(SelectionMode::Single);
    expect(one.click(30, page, {}) && is(one, {30}), "single click selects");
    expect(one.click(40, page, {}) && is(one, {40}), "single click replaces");
    expect(!one.click(40, page, {}), "the same row again changes nothing");
    expect(one.click(40, page, {.toggle = true}) && one.count() == 0,
           "toggle clears the selected row");

    SelectionModel many(SelectionMode::Multiple);
    expect(many.click(20, page, {}) && is(many, {20}), "plain click selects only that row");
    expect(many.click(40, page, {.toggle = true}) && is(many, {20, 40}), "toggle adds");
    expect(many.click(20, page, {.toggle = true}) && is(many, {40}), "toggle removes");
    expect(many.click(10, page, {}) && many.click(30, page, {.range = true}) &&
               is(many, {10, 20, 30}),
           "range selects anchor..row");
    expect(many.click(50, page, {.range = true}) && is(many, {10, 20, 30, 40, 50}),
           "a range keeps its anchor, so a second range runs 10..50");
}

void persistence() {
    SelectionModel m(SelectionMode::Multiple);
    const std::vector<std::int64_t> page1{1, 2, 3};
    const std::vector<std::int64_t> page2{4, 5, 6};
    expect(m.select_all(page1) && m.state_of(page1) == SelectAllState::All, "select all on page 1");
    expect(m.state_of(page2) == SelectAllState::None, "page 2 is untouched");
    expect(m.toggle(5) && m.state_of(page2) == SelectAllState::Some, "one row on page 2 is some");
    expect(m.count() == 4 && m.contains(2) && m.contains(5), "ids persist across pages by key");
    expect(m.deselect(page1) && m.count() == 1 && m.contains(5), "deselect page 1 keeps page 2");
    expect(!m.deselect(page1), "deselecting nothing reports no change");
    expect(m.set_mode(SelectionMode::None) && m.count() == 0, "mode none clears");
    SelectionModel single(SelectionMode::Single);
    expect(!single.select_all(page1) && single.count() == 0, "select all needs multiple mode");
    SelectionModel cap(SelectionMode::Multiple, 2);
    expect(cap.select_all(page1) && cap.count() == 2, "the capacity bounds the set");
    SelectionModel shrink(SelectionMode::Multiple);
    (void)shrink.select_all(page1);
    expect(shrink.set_mode(SelectionMode::Single) && shrink.count() == 1, "single keeps one row");
}

void run_all() {
    run();
    persistence();
}

} // namespace

int main() {
    run_all();
    if (g_failures != 0) {
        std::fprintf(stderr, "data_grid_selection_model: %d failure(s)\n", g_failures);
        return 1;
    }
    std::puts("data_grid_selection_model: ok");
    return 0;
}
