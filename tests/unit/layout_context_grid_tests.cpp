// SPDX-License-Identifier: MIT
//
// ADR-143 slice 5: the grid formatting context through the context engine. Fixed/`fr` tracks,
// gaps and placement match the committed corpus; delta D2 (ADR-143 section 6.3) is asserted here:
// an absolutely positioned child of a grid is out of flow and positioned against its containing
// block instead of occupying a cell.

#include "context/context_engine.hpp"
#include "tessera/testing/err_stream.hpp"
#include "tessera/ui/text/text_measure.hpp"
#include "tessera/ui/text/text_measure_cache.hpp"

#include <cstdint>
#include <initializer_list>
#include <memory>
#include <string>
#include <utility>
#include <vector>

namespace {

using namespace tessera::ui::layout;
using tessera::ui::layout::ctx::ContextEngine;
using tessera::ui::text::StubTextMeasurer;
using tessera::ui::text::TextMeasureCache;

using Props = std::initializer_list<std::pair<const char*, const char*>>;

int& failures() {
    static int count = 0;
    return count;
}

void check(bool condition, const char* message) {
    if (!condition) {
        ++failures();
        tessera::testing::err() << "layout_context_grid: FAILED: " << message << "\n";
    }
}

LayoutInput box(Props props, std::vector<LayoutInput> children, std::uint64_t id) {
    LayoutInput input;
    input.id = id;
    for (const auto& [property, value] : props) {
        input.style.set(property, value);
    }
    input.children = std::move(children);
    return input;
}

struct Harness {
    std::shared_ptr<const StubTextMeasurer> measurer = std::make_shared<StubTextMeasurer>();
    TextMeasureCache cache{measurer, 1024};
    ContextEngine engine{cache};
};

void expect_box(const LayoutResult& result, std::size_t index, float x, float y, float width,
                float height, const char* message) {
    if (index >= result.boxes.size()) {
        check(false, message);
        return;
    }
    const rhi::Rect& bounds = result.boxes[index].bounds;
    const bool same =
        bounds.x == x && bounds.y == y && bounds.width == width && bounds.height == height;
    if (!same) {
        tessera::testing::err() << "layout_context_grid: " << message << ": expected " << x << ","
                                << y << " " << width << "x" << height << " got " << bounds.x << ","
                                << bounds.y << " " << bounds.width << "x" << bounds.height << "\n";
    }
    check(same, message);
}

void fixed_and_fr_tracks_with_gap() {
    Harness harness;
    const LayoutResult result = harness.engine.layout(box({{"display", "grid"},
                                                           {"width", "400px"},
                                                           {"height", "300px"},
                                                           {"grid-template-columns", "100px 1fr"},
                                                           {"grid-template-rows", "50px"},
                                                           {"column-gap", "10px"}},
                                                          {box({}, {}, 2), box({}, {}, 3)}, 1),
                                                      LayoutViewport{400.0f, 300.0f});
    expect_box(result, 0, 0.0f, 0.0f, 400.0f, 300.0f, "container fills the definite page box");
    expect_box(result, 1, 0.0f, 0.0f, 100.0f, 50.0f, "fixed first column");
    expect_box(result, 2, 110.0f, 0.0f, 290.0f, 50.0f, "fr second column takes the free width");
}

void spans_and_content_tracks() {
    Harness harness;
    const LayoutResult result =
        harness.engine.layout(box({{"display", "grid"},
                                   {"width", "300px"},
                                   {"grid-template-columns", "auto auto auto"},
                                   {"grid-template-rows", "40px"}},
                                  {box({{"grid-column", "1 / span 2"}, {"width", "80px"}}, {}, 2),
                                   box({{"width", "40px"}}, {}, 3)},
                                  1),
                              LayoutViewport{300.0f, 300.0f});
    // The three auto tracks share the content they must hold; a fixed-width item keeps its width
    // even though its area stretches across two tracks.
    expect_box(result, 1, 0.0f, 0.0f, 80.0f, 40.0f, "fixed-width item spanning two tracks");
    expect_box(result, 2, 200.0f, 0.0f, 40.0f, 40.0f, "remaining auto track takes its share");
}

// ADR-143 section 6.3 delta D2: absolute children no longer occupy a cell.
void absolute_child_is_out_of_flow() {
    Harness harness;
    const LayoutResult result = harness.engine.layout(box({{"display", "grid"},
                                                           {"width", "200px"},
                                                           {"height", "100px"},
                                                           {"position", "relative"},
                                                           {"grid-template-columns", "100px 100px"},
                                                           {"grid-template-rows", "50px"}},
                                                          {box({}, {}, 2),
                                                           box({{"position", "absolute"},
                                                                {"left", "5px"},
                                                                {"top", "7px"},
                                                                {"width", "30px"},
                                                                {"height", "30px"}},
                                                               {}, 3),
                                                           box({}, {}, 4)},
                                                          1),
                                                      LayoutViewport{200.0f, 100.0f});
    expect_box(result, 1, 0.0f, 0.0f, 100.0f, 50.0f, "first in-flow item in cell one");
    // The absolute child is positioned by its insets (the grid is the containing block) ...
    expect_box(result, 2, 5.0f, 7.0f, 30.0f, 30.0f, "absolute child at its insets");
    // ... and the next in-flow item takes the cell it would have occupied.
    expect_box(result, 3, 100.0f, 0.0f, 100.0f, 50.0f,
               "second in-flow item skips the absolute one");
}

} // namespace

int main() {
    fixed_and_fr_tracks_with_gap();
    spans_and_content_tracks();
    absolute_child_is_out_of_flow();
    if (failures() == 0) {
        tessera::testing::out() << "layout_context_grid: all checks passed\n";
        return 0;
    }
    return 1;
}
