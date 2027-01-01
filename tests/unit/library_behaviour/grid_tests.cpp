// SPDX-License-Identifier: MIT
//
// A DataGrid scrolled sideways (issue #1909): the header and the rows move together under a
// DataGridScroll, the select and pinned columns stay in view and take the pointer, and the tree
// states the grid role and the sort of its header.

#include "GridFixturePage.hpp"
#include "harness.hpp"
#include "tessera/ui/scene/scroll.hpp"

#include <cmath>

namespace {

using namespace library_behaviour;
using Grid = Fixture<libbehaviour::GridFixturePage>;

bool near(float a, float b) {
    return std::abs(a - b) < 1.0f;
}

// The head (`row` 0) or body cell whose classes include `token`.
ui::Node* cell(Grid& f, std::string_view token, std::size_t row) {
    const auto found = f.all([&](const ui::Node& at) { return has_class(at, token); });
    return row < found.size() ? found[row] : nullptr;
}

void test_pinned_columns() {
    Grid f({"datagrid.css", "pagination.css"});
    ui::Node* scroll = f.by_class("tdg-hscroll");
    check(scroll != nullptr && scroll->scrollable_x(), "DataGridScroll scrolls sideways");
    if (scroll == nullptr) {
        return;
    }
    const auto port = scroll->world_bounds();
    check(ui::max_scroll_x(*scroll) > 100.0f, "the columns are wider than the frame");

    const auto check_positions = [&](std::string_view when) {
        for (std::size_t row = 0; row < 2; ++row) {
            ui::Node* check_cell = cell(f, "tdg-checkcell", row);
            ui::Node* name = cell(f, "tdg-pin-start", row);
            ui::Node* total = cell(f, "tdg-pin-end", row);
            if (check_cell == nullptr || name == nullptr || total == nullptr) {
                check(false, "the pinned cells exist");
                return;
            }
            const std::string at = std::string(when) + (row == 0 ? " head" : " body");
            // The rows have a 3 px accent border at their start, part of the flow position.
            check(near(check_cell->world_bounds().x - port.x,
                       scroll->scroll_x() > 3.0f ? 0.0f : 3.0f),
                  "the select column stays: " + at);
            check(near(name->world_bounds().x - port.x, scroll->scroll_x() > 3.0f ? 36.0f : 39.0f),
                  "the start column stays: " + at);
            check(near(total->world_bounds().x + total->world_bounds().width, port.x + port.width),
                  "the end column stays at the right edge: " + at);
        }
    };
    check_positions("unscrolled");
    ui::Node* alpha = cell(f, "tdg-pin-none", 1);
    const float alpha_x = alpha != nullptr ? alpha->world_bounds().x : 0.0f;

    (void)ui::scroll_to(*scroll, 100.0f, 0.0f);
    f.settle();
    check_positions("scrolled");
    check(alpha != nullptr && near(alpha->world_bounds().x, alpha_x - 100.0f),
          "an unpinned cell moves with the scroll");
    // The pinned cell covers the scrolled one and takes the pointer.
    ui::Node* name = cell(f, "tdg-pin-start", 1);
    if (name != nullptr) {
        const auto box = name->world_bounds();
        ui::Node* hit = f.app.root().hit_test_deep(box.x + 4.0f, box.y + box.height / 2.0f);
        bool inside = false;
        for (ui::Node* at = hit; at != nullptr; at = at->parent()) {
            inside = inside || at == name;
        }
        check(inside, "the pinned cell is hit over the cells scrolled under it");
    }

    (void)ui::scroll_to(*scroll, ui::max_scroll_x(*scroll), 0.0f);
    f.settle();
    check_positions("fully scrolled");
}

void test_semantics() {
    Grid f({"datagrid.css", "pagination.css"});
    ui::Node* alpha = f.by("columnheader", "Alpha");
    check_eq(aria(alpha, "aria-sort"), "ascending", "the head cell states its sort");
    ui::Node* grid = f.by("grid", "Wide");
    check(grid != nullptr && grid->role_kind() == ui::AriaRole::Grid, "the grid role");
}

} // namespace

int main() {
    test_pinned_columns();
    test_semantics();
    return failures == 0 ? 0 : 1;
}
