// SPDX-License-Identifier: MIT

// ADR-087 amendment 1, slice 4c: a windowed list's behavior on the committed `Feed` base. The scene
// has no layout engine here, so a small stand-in stacks the root view's children as a flex column
// with a 6 px gap (the same arithmetic the real layout gives): spacers use their inline height, a
// row is 30 px, the header and footer 20 px. What the test proves is the contract of the amendment:
// only the rows around the viewport exist, every row that exists sits exactly where the unwindowed
// list would put it, the extent of the list is preserved, and every fallback realizes every row.

#include "Feed.hpp"
#include "tessera/foundation/value/typed_value.hpp"
#include "tessera/testing/err_stream.hpp"
#include "tessera/ui/perf_counters.hpp"
#include "tessera/ui/scene/node.hpp"
#include "tessera/ui/scene/paint_data.hpp"
#include "tessera/ui/scene/update_scheduler.hpp"
#include "tessera/ui/style/selector/pseudo_state.hpp"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <string>
#include <string_view>
#include <vector>

namespace {

namespace ui = tessera::ui;

int failures = 0;

void check(bool condition, const std::string& message) {
    if (!condition) {
        tessera::testing::err() << "FAIL: " << message << "\n";
        ++failures;
    }
}

constexpr float kGap = 6.0f;
constexpr float kRow = 30.0f;
constexpr float kBar = 20.0f; // header and footer

float inline_height(const ui::Node& node) {
    for (const auto& style : node.inline_style()) {
        if (style.name() == "height") {
            if (style.is_typed()) {
                const auto value = style.typed();
                if (value.tag == ui::style::ValueTag::Length && value.unit == ui::style::Unit::Px) {
                    return value.as_float();
                }
            }
            return std::strtof(std::string(style.value()).c_str(), nullptr);
        }
    }
    return -1.0f;
}

bool is_spacer(const ui::Node& node) {
    return inline_height(node) >= 0.0f;
}

bool is_row(const ui::Node& node) {
    return node.element_kind() == "View" && !is_spacer(node);
}

std::string text_of(const ui::Node& node) {
    if (node.paint_data()) {
        return node.paint_data()->text;
    }
    // A row holds its text in the first child.
    if (!node.children().empty() && node.children()[0]->paint_data()) {
        return node.children()[0]->paint_data()->text;
    }
    return {};
}

// A flex column: children stacked top to bottom with kGap between them.
float layout(ui::Node& view, ui::Node& scroller) {
    float y = 0.0f;
    bool first = true;
    for (const auto& child : view.children()) {
        const float height = is_spacer(*child) ? inline_height(*child)
                             : is_row(*child)  ? kRow
                                               : kBar;
        y += first ? 0.0f : kGap;
        first = false;
        child->set_bounds({0.0f, y, 300.0f, height});
        child->clear_dirty(ui::Dirty::Layout); // the layout pass clears it
        y += height;
    }
    view.set_bounds({0.0f, 0.0f, 300.0f, y});
    scroller.set_content_size(300.0f, y);
    return y;
}

struct Scene {
    ui::Node scroller{1};
    winfeed::Feed feed;
    ui::UpdateScheduler scheduler;
    ui::Node* view = nullptr;

    Scene() {
        scroller.set_bounds({0, 0, 300, 200});
        scroller.set_scrollable_y(true);
        feed.build(scroller);
        view = scroller.children().front().get();
        feed.mount();
        feed.attach_scheduler(scheduler);
        settle();
    }
    ~Scene() {
        feed.detach_scheduler(scheduler);
    }

    // The host's loop: layout, then the post-layout sync, up to four rounds.
    void settle() {
        for (int round = 0; round < 4; ++round) {
            layout(*view, scroller);
            if (!scheduler.sync_layout()) {
                break;
            }
        }
        layout(*view, scroller);
    }

    void scroll_to(float offset) {
        (void)scroller.set_scroll_offset(0.0f, offset);
        settle();
    }

    std::vector<const ui::Node*> rows() const {
        std::vector<const ui::Node*> out;
        for (const auto& child : view->children()) {
            if (is_row(*child)) {
                out.push_back(child.get());
            }
        }
        return out;
    }
    const ui::Node* spacer_before() const {
        const auto& children = view->children();
        return children.size() > 1 && is_spacer(*children[1]) ? children[1].get() : nullptr;
    }
    const ui::Node* spacer_after() const {
        const auto& children = view->children();
        return children.size() > 2 && is_spacer(*children[children.size() - 2])
                   ? children[children.size() - 2].get()
                   : nullptr;
    }
};

int row_index(const ui::Node& row) {
    const std::string text = text_of(row);
    return text.rfind("row-", 0) == 0 ? std::atoi(text.c_str() + 4) : -1;
}

// 200 rows of 30 px with 6 px gaps, between the header and the footer.
constexpr float kFullList = 200 * kRow + 199 * kGap;
constexpr float kFullExtent = kBar + kGap + kFullList + kGap + kBar;

void test_first_window() {
    Scene scene;
    const auto rows = scene.rows();
    check(!rows.empty() && rows.size() < 20,
          "only the rows around the viewport exist, got " + std::to_string(rows.size()));
    check(row_index(*rows.front()) == 0, "the window starts at the first row");
    check(scene.spacer_before() == nullptr, "no spacer before a window at the top");
    check(scene.spacer_after() != nullptr, "a spacer stands in for the rows below");
    check(text_of(*scene.view->children().front()) == "Header" &&
              text_of(*scene.view->children().back()) == "Footer",
          "the siblings stay at both ends");
    check(std::fabs(scene.view->bounds().height - kFullExtent) < 0.5f,
          "the list keeps its full extent, got " + std::to_string(scene.view->bounds().height));
}

void test_scrolling_keeps_positions() {
    Scene scene;
    for (const float offset : {900.0f, 3000.0f, 5200.0f}) {
        scene.scroll_to(offset);
        const auto rows = scene.rows();
        check(!rows.empty() && rows.size() < 20, "a bounded window at " + std::to_string(offset));
        check(scene.spacer_before() != nullptr, "a spacer before at " + std::to_string(offset));
        bool placed = !rows.empty();
        for (const ui::Node* row : rows) {
            const float expected =
                kBar + kGap + static_cast<float>(row_index(*row)) * (kRow + kGap);
            placed = placed && std::fabs(row->bounds().y - expected) < 0.5f;
        }
        check(placed, "every realized row sits where the full list would put it at " +
                          std::to_string(offset));
        check(std::fabs(scene.view->bounds().height - kFullExtent) < 0.5f,
              "the extent is preserved at " + std::to_string(offset));
        // The viewport is covered: some row spans [offset, offset + 200).
        const float top = rows.front()->bounds().y;
        const float bottom = rows.back()->bounds().y + kRow;
        check(top <= offset && bottom >= offset + 200.0f,
              "the viewport is covered at " + std::to_string(offset));
    }
}

void test_end_of_list() {
    Scene scene;
    scene.scroll_to(1.0e6f);
    const auto rows = scene.rows();
    check(!rows.empty() && row_index(*rows.back()) == 199, "the last row is realized at the end");
    check(scene.spacer_after() == nullptr, "no spacer after at the end");
    check(scene.spacer_before() != nullptr, "a spacer before at the end");
}

void test_back_to_top() {
    Scene scene;
    scene.scroll_to(4000.0f);
    scene.scroll_to(0.0f);
    const auto rows = scene.rows();
    check(!rows.empty() && row_index(*rows.front()) == 0 && scene.spacer_before() == nullptr,
          "scrolling back restores the top window");
}

void test_small_list_falls_back() {
    Scene scene;
    const auto before = ui::perf::snapshot();
    scene.feed.set_items({"a", "b", "c", "d", "e"});
    scene.scheduler.flush();
    scene.settle();
    const auto moved = ui::perf::delta(before, ui::perf::snapshot());
    check(scene.rows().size() == 5, "a short list realizes every row");
    check(scene.spacer_before() == nullptr && scene.spacer_after() == nullptr, "and has no spacer");
    check(moved[static_cast<std::size_t>(ui::perf::Counter::WindowFallbackSmall)] == 1,
          "the small-list fallback is counted once");
}

void test_data_change_in_the_middle() {
    Scene scene;
    scene.scroll_to(3000.0f);
    std::vector<std::string> items;
    for (int i = 0; i < 300; ++i) {
        items.push_back("row-" + std::to_string(i));
    }
    scene.feed.set_items(items);
    scene.scheduler.flush();
    scene.settle();
    const auto rows = scene.rows();
    check(!rows.empty() && rows.size() < 20, "a longer list stays windowed");
    check(row_index(*rows.front()) > 60, "and stays near the scroll position, got row " +
                                             std::to_string(row_index(*rows.front())));
}

std::string aria_of(const ui::Node& node, std::string_view name) {
    for (const auto& attribute : node.aria_attributes()) {
        if (attribute.name == name) {
            return std::string(attribute.value);
        }
    }
    return {};
}

void test_rows_report_their_position() {
    Scene scene;
    scene.scroll_to(3000.0f);
    bool all = !scene.rows().empty();
    for (const ui::Node* row : scene.rows()) {
        all = all && aria_of(*row, "aria-setsize") == "200" &&
              aria_of(*row, "aria-posinset") == std::to_string(row_index(*row) + 1);
    }
    check(all, "every realized row reports its 1-based place among all 200");
}

void test_focused_row_stays() {
    Scene scene;
    const ui::Node* first = scene.rows().front();
    ui::Node* inner = first->children().front().get();
    inner->set_pseudo_state(tessera::ui::style::PseudoState::Focus, true);
    scene.scroll_to(2000.0f);
    const auto rows = scene.rows();
    check(!rows.empty() && row_index(*rows.front()) == 0,
          "the focused row stays realized while the window moves away");
    bool placed = true;
    for (const ui::Node* row : rows) {
        const float expected = kBar + kGap + static_cast<float>(row_index(*row)) * (kRow + kGap);
        placed = placed && std::fabs(row->bounds().y - expected) < 0.5f;
    }
    check(placed, "every row, pinned or not, sits where the full list would put it");
    check(std::fabs(scene.view->bounds().height - kFullExtent) < 0.5f,
          "the extent is preserved with a pinned row");
    inner->set_pseudo_state(tessera::ui::style::PseudoState::Focus, false);
    scene.scroll_to(2100.0f);
    check(row_index(*scene.rows().front()) > 0, "the row is released once it loses focus");

    // Too far to pin: focus on row 0 while the window is at the end releases it.
    Scene far_scene;
    ui::Node* far_inner = const_cast<ui::Node*>(far_scene.rows().front())->children().front().get();
    far_inner->set_pseudo_state(tessera::ui::style::PseudoState::Focus, true);
    far_scene.scroll_to(1.0e6f);
    check(row_index(*far_scene.rows().front()) > 100,
          "a focused row farther than the pin limit is not kept");
}

void test_scroll_and_ensure() {
    Scene scene;
    check(scene.feed.ensure_list_3_row(0) != nullptr, "a realized row is returned at once");
    check(scene.feed.ensure_list_3_row(120) == nullptr, "an unrealized row is not");
    scene.settle();
    const ui::Node* row = scene.feed.ensure_list_3_row(120);
    check(row != nullptr && row_index(*row) == 120, "and exists after the next layout");
    const auto before = scene.rows().size();
    scene.scroll_to(500.0f);
    // Scrolling drops the request.
    check(scene.rows().size() <= before && row_index(*scene.rows().back()) < 120,
          "the request ends when the user scrolls");

    Scene jump;
    check(jump.feed.scroll_list_3_to(150, 0.0f), "scroll_to moves the scroller");
    jump.settle();
    const ui::Node* target = jump.feed.ensure_list_3_row(150);
    check(target != nullptr, "the row is realized after a jump");
    check(target != nullptr &&
              std::fabs(target->bounds().y - (kBar + kGap + 150 * (kRow + kGap)) - 0.0f) < 0.5f &&
              std::fabs(jump.scroller.scroll_y() - (kBar + kGap + 150 * (kRow + kGap))) < 0.5f,
          "at the top of the viewport");
    check(!jump.feed.scroll_list_3_to(100000, 0.0f), "an index past the list is refused");
}

void test_no_scroller_falls_back() {
    ui::Node root{1};
    root.set_bounds({0, 0, 300, 200});
    winfeed::Feed feed;
    ui::UpdateScheduler scheduler;
    feed.build(root);
    feed.mount();
    feed.attach_scheduler(scheduler);
    ui::Node& view = *root.children().front();
    const auto before = ui::perf::snapshot();
    for (int round = 0; round < 4; ++round) {
        float y = 0.0f;
        for (const auto& child : view.children()) {
            const float height = is_spacer(*child) ? inline_height(*child)
                                 : is_row(*child)  ? kRow
                                                   : kBar;
            child->set_bounds({0.0f, y, 300.0f, height});
            y += height + kGap;
        }
        if (!scheduler.sync_layout()) {
            break;
        }
    }
    const auto moved = ui::perf::delta(before, ui::perf::snapshot());
    std::size_t rows = 0;
    for (const auto& child : view.children()) {
        rows += is_row(*child) ? 1 : 0;
    }
    check(rows == 200,
          "a list with no scroller above realizes every row, got " + std::to_string(rows));
    check(moved[static_cast<std::size_t>(ui::perf::Counter::WindowFallbackNoScroller)] == 1,
          "the no-scroller fallback is counted once");
    feed.detach_scheduler(scheduler);
}

} // namespace

int main() {
    test_first_window();
    test_scrolling_keeps_positions();
    test_end_of_list();
    test_back_to_top();
    test_small_list_falls_back();
    test_data_change_in_the_middle();
    test_rows_report_their_position();
    test_focused_row_stays();
    test_scroll_and_ensure();
    test_no_scroller_falls_back();
    if (failures != 0) {
        tessera::testing::err() << failures << " check(s) failed\n";
        return 1;
    }
    tessera::testing::out() << "codegen windowed runtime tests passed\n";
    return 0;
}
