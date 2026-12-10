// SPDX-License-Identifier: MIT
//
// The scene side of a windowed list (ADR-087 amendment 1): the nearest scroller, the viewport and
// offset it reports, the list's origin in that scroller's content space, the column test, and the
// fallback counters.

#include "tessera/testing/err_stream.hpp"
#include "tessera/ui/perf_counters.hpp"
#include "tessera/ui/scene/node.hpp"
#include "tessera/ui/scene/windowing_probe.hpp"

#include <cmath>
#include <memory>
#include <utility>

namespace {

using tessera::ui::Node;
using tessera::ui::WindowingFallback;
using tessera::ui::perf::Counter;

bool expect(bool condition, const char* message) {
    if (!condition) {
        tessera::testing::err() << "windowing_probe: " << message << "\n";
    }
    return condition;
}

bool near(float a, float b) {
    return std::fabs(a - b) <= 0.001f;
}

Node* add(Node& parent, tessera::ui::NodeId id, float x, float y, float w, float h) {
    auto owner = std::make_unique<Node>(id);
    Node* node = owner.get();
    node->set_bounds({x, y, w, h});
    parent.add_child(std::move(owner));
    parent.clear_dirty(tessera::ui::Dirty::Layout);
    // A laid-out box: the layout pass is what clears the flag in the app.
    node->clear_dirty(tessera::ui::Dirty::Layout);
    return node;
}

// root > scroller (200 px tall, content 2000) > card (top 100 in content) > rows 30 px, gap 6.
struct Scene {
    Scene() {
        root.set_bounds({0, 0, 300, 200});
        scroller = add(root, 2, 0, 0, 300, 200);
        scroller->set_scrollable_y(true);
        scroller->set_content_size(300.0f, 2000.0f);
        card = add(*scroller, 3, 0, 100, 300, 600);
        for (int i = 0; i < 5; ++i) {
            add(*card, 10 + i, 0, 10.0f + 36.0f * static_cast<float>(i), 300, 30);
        }
    }
    Node root{1};
    Node* scroller = nullptr;
    Node* card = nullptr;
};

bool reads_viewport_and_origin() {
    Scene scene;
    (void)scene.scroller->set_scroll_offset(0.0f, 50.0f);
    const auto probe = tessera::ui::probe_windowing(*scene.card);
    // The card sits at y 100 in content space; its first row is 10 below that.
    return expect(probe.fallback == WindowingFallback::None, "applies") &&
           expect(probe.scroller == scene.scroller, "nearest scroller") &&
           expect(near(probe.scroll, 50.0f), "offset") &&
           expect(near(probe.viewport, 200.0f), "viewport") &&
           expect(near(probe.origin, 110.0f),
                  "origin is content space, independent of the scroll") &&
           expect(near(probe.gap, 6.0f), "measured gap");
}

bool the_scroller_can_be_the_parent() {
    Scene scene;
    const auto probe = tessera::ui::probe_windowing(*scene.scroller);
    return expect(probe.scroller == scene.scroller, "the parent itself scrolls") &&
           expect(probe.fallback == WindowingFallback::None, "applies");
}

bool pending_layout_is_not_a_verdict() {
    Scene scene;
    // A row attached this frame has no committed box yet: the probe waits instead of calling the
    // list not-a-column (its zero rect would fail the stacking test).
    Node* fresh = add(*scene.card, 99, 0, 0, 0, 0);
    const auto waiting = tessera::ui::probe_windowing(*scene.card);
    fresh->set_bounds({0, 10.0f + 36.0f * 5.0f, 300, 30});
    const auto settled = tessera::ui::probe_windowing(*scene.card);
    return expect(waiting.fallback == WindowingFallback::NoViewport, "waits for the layout") &&
           expect(settled.fallback == WindowingFallback::None,
                  "and judges the committed boxes once it ran");
}

bool component_rows_are_measured_through_their_child() {
    Scene scene;
    // Rows that are component instances: a host with no box around the one node that has it.
    Node* feed = add(*scene.scroller, 30, 0, 800, 300, 400);
    for (int i = 0; i < 4; ++i) {
        Node* host = add(*feed, 40 + 2 * i, 0, 0, 0, 0);
        host->set_element_kind("Component");
        add(*host, 41 + 2 * i, 0, 50.0f * static_cast<float>(i), 300, 40);
    }
    const auto probe = tessera::ui::probe_windowing(*feed);
    const Node& surface = tessera::ui::row_surface(*feed->children()[1]);
    return expect(probe.fallback == WindowingFallback::None,
                  "a column of component rows applies") &&
           expect(near(probe.gap, 10.0f), "the gap is measured between the rows' own boxes") &&
           expect(surface.id() == 43, "the surface of a component host is the node it renders") &&
           expect(&tessera::ui::row_surface(*feed) == feed, "a plain node is its own surface");
}

bool no_scroller() {
    Node root{1};
    root.set_bounds({0, 0, 100, 100});
    Node* box = add(root, 2, 0, 0, 100, 100);
    add(*box, 3, 0, 0, 100, 30);
    const auto probe = tessera::ui::probe_windowing(*box);
    return expect(probe.fallback == WindowingFallback::NoScroller, "no ancestor scrolls");
}

bool detached_branch_is_not_placed_yet() {
    // A page a conditional detached: a component host with no parent.
    Node page{1};
    page.set_element_kind("Component");
    page.set_bounds({24, 24, 100, 100}); // the boxes of its last placement
    Node* box = add(page, 2, 0, 0, 100, 100);
    add(*box, 3, 0, 0, 100, 30);
    const auto probe = tessera::ui::probe_windowing(*box);
    return expect(probe.fallback == WindowingFallback::NoViewport,
                  "an unplaced branch waits, it is not decided for good");
}

bool not_a_column() {
    Scene scene;
    // A row layout: the children share y.
    Node* row = add(*scene.scroller, 20, 0, 800, 300, 40);
    add(*row, 21, 0, 0, 100, 40);
    add(*row, 22, 110, 0, 100, 40);
    const auto side = tessera::ui::probe_windowing(*row);
    // Rows 5 and 6 are 6 px apart but the next one is 20 px apart: uneven (justify spreading).
    add(*scene.card, 30, 0, 10.0f + 36.0f * 5.0f + 14.0f, 300, 30);
    const auto uneven = tessera::ui::probe_windowing(*scene.card);
    return expect(side.fallback == WindowingFallback::NotColumn, "side by side is not a column") &&
           expect(uneven.fallback == WindowingFallback::NotColumn, "an uneven gap is not a column");
}

bool no_viewport() {
    Scene scene;
    scene.scroller->set_bounds({0, 0, 300, 0});
    const auto probe = tessera::ui::probe_windowing(*scene.card);
    return expect(probe.fallback == WindowingFallback::NoViewport, "a scroller without height");
}

bool anchoring_shift() {
    Scene scene;
    (void)scene.scroller->set_scroll_offset(0.0f, 100.0f);
    const bool moved = tessera::ui::shift_scroll_y(*scene.scroller, 24.0f);
    const float after_shift = scene.scroller->scroll_y();
    const bool clamped = tessera::ui::shift_scroll_y(*scene.scroller, 1.0e6f);
    return expect(moved && near(after_shift, 124.0f), "shift moves the offset") &&
           expect(clamped && near(scene.scroller->scroll_y(), 1800.0f), "clamped to the range");
}

bool counters() {
    namespace perf = tessera::ui::perf;
    const auto before = perf::snapshot();
    tessera::ui::count_windowing_fallback(WindowingFallback::NotColumn);
    tessera::ui::count_windowing_fallback(WindowingFallback::NoScroller);
    tessera::ui::count_windowing_fallback(WindowingFallback::SmallList);
    tessera::ui::count_windowing_fallback(WindowingFallback::NoViewport);
    tessera::ui::count_windowing_fallback(WindowingFallback::None);
    const auto moved = perf::delta(before, perf::snapshot());
    const auto at = [&](Counter c) { return moved[static_cast<std::size_t>(c)]; };
    std::uint64_t total = 0;
    for (const auto value : moved) {
        total += value;
    }
    return expect(at(Counter::WindowFallbackNotColumn) == 1 &&
                      at(Counter::WindowFallbackNoScroller) == 1 &&
                      at(Counter::WindowFallbackSmall) == 1 &&
                      at(Counter::WindowFallbackNoViewport) == 1,
                  "one counter per reason") &&
           expect(total == 4, "None counts nothing");
}

} // namespace

int main() {
    const bool ok = reads_viewport_and_origin() && the_scroller_can_be_the_parent() &&
                    pending_layout_is_not_a_verdict() &&
                    component_rows_are_measured_through_their_child() && no_scroller() &&
                    detached_branch_is_not_placed_yet() && not_a_column() && no_viewport() &&
                    anchoring_shift() && counters();
    return ok ? 0 : 1;
}
