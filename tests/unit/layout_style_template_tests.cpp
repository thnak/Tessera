// SPDX-License-Identifier: MIT
//
// Siblings that share one computed style must still lay out from a from-scratch result, across
// viewport changes where a `vw` length re-resolves, and a steady pass must do no context work and
// move no box. The slice-7 store resolves each node's style in the sync, so the property this test
// pins is the result, not a memo-hit counter: a viewport change must re-resolve the nodes whose
// lengths read the viewport and must not reuse a result baked from the old one.

#include "tessera/testing/err_stream.hpp"
#include "tessera/ui/layout/layout_engine.hpp"
#include "tessera/ui/perf_counters.hpp"
#include "tessera/ui/text/text_measure.hpp"

#include <cmath>
#include <cstddef>
#include <cstdint>
#include <initializer_list>
#include <memory>
#include <string>
#include <utility>
#include <vector>

namespace {

using tessera::ui::layout::LayoutEngine;
using tessera::ui::layout::LayoutInput;
using tessera::ui::layout::LayoutResult;
using tessera::ui::layout::LayoutViewport;
using tessera::ui::style::ComputedStyle;
namespace perf = tessera::ui::perf;

ComputedStyle style(std::initializer_list<std::pair<const char*, const char*>> values) {
    ComputedStyle result;
    for (const auto& [property, value] : values) {
        result.set(property, value);
    }
    return result;
}

LayoutInput node(std::uint64_t id, const ComputedStyle& computed,
                 std::vector<LayoutInput> children = {}, std::string text = {}) {
    LayoutInput result;
    result.id = id;
    result.style = computed; // a copy shares the storage
    result.children = std::move(children);
    result.set_text(std::move(text));
    return result;
}

bool same_boxes(const LayoutResult& retained, const LayoutResult& cold, const char* label) {
    bool same = retained.boxes.size() == cold.boxes.size();
    for (std::size_t i = 0; same && i < retained.boxes.size(); ++i) {
        const auto& a = retained.boxes[i];
        const auto& b = cold.boxes[i];
        same = a.id == b.id && std::abs(a.bounds.x - b.bounds.x) <= 0.01f &&
               std::abs(a.bounds.y - b.bounds.y) <= 0.01f &&
               std::abs(a.bounds.width - b.bounds.width) <= 0.01f &&
               std::abs(a.bounds.height - b.bounds.height) <= 0.01f && a.text_fit == b.text_fit;
    }
    if (!same) {
        tessera::testing::err() << "layout_style_template: " << label
                                << ": retained and cold boxes differ\n";
    }
    return same;
}

// A flex row of cells sharing one style, a block container whose children share another (a
// different parent fill), and text leaves sharing a third.
LayoutInput page() {
    const ComputedStyle cell =
        style({{"width", "10vw"}, {"height", "20px"}, {"margin-left", "2px"}});
    const ComputedStyle block_child = style({{"height", "12px"}, {"padding-left", "3px"}});
    const ComputedStyle label = style({{"font-size", "14px"}, {"height", "18px"}});
    std::vector<LayoutInput> cells;
    std::vector<LayoutInput> blocks;
    std::vector<LayoutInput> labels;
    for (std::uint64_t i = 0; i < 40; ++i) {
        cells.push_back(node(100 + i, cell));
        blocks.push_back(node(200 + i, block_child));
        labels.push_back(node(300 + i, label, {}, i % 3 == 0 ? "alpha beta" : "gamma"));
    }
    std::vector<LayoutInput> rows;
    rows.push_back(node(10,
                        style({{"display", "flex"},
                               {"flex-direction", "row"},
                               {"flex-wrap", "wrap"},
                               {"width", "80vw"}}),
                        std::move(cells)));
    rows.push_back(node(11, style({{"display", "block"}, {"width", "50vw"}}), std::move(blocks)));
    rows.push_back(
        node(12, style({{"display", "flex"}, {"flex-direction", "column"}, {"width", "40vw"}}),
             std::move(labels)));
    return node(1, style({{"display", "flex"}, {"flex-direction", "column"}, {"width", "100vw"}}),
                std::move(rows));
}

} // namespace

int main() {
    LayoutEngine engine;
    LayoutResult result;
    const LayoutInput scene = page();

    for (const LayoutViewport viewport :
         {LayoutViewport{600.0f, 200.0f}, LayoutViewport{400.0f, 300.0f},
          LayoutViewport{900.0f, 500.0f}}) {
        engine.layout_update(result, scene, viewport);
        LayoutEngine scratch;
        if (!same_boxes(result, scratch.layout(scene, viewport), "viewport pass")) {
            return 1;
        }
    }

    // A steady pass applies and computes nothing and still matches.
    {
        const LayoutViewport viewport{900.0f, 500.0f};
        const perf::CounterSnapshot before = perf::snapshot();
        engine.layout_update(result, scene, viewport);
        const perf::CounterSnapshot after = perf::snapshot();
        LayoutEngine scratch;
        const std::size_t computed = static_cast<std::size_t>(perf::Counter::LayoutComputed);
        if (!same_boxes(result, scratch.layout(scene, viewport), "steady pass") ||
            after[computed] != before[computed] || result.changed_all || !result.changed.empty()) {
            tessera::testing::err() << "layout_style_template: a steady pass did work\n";
            return 3;
        }
    }
    tessera::testing::out() << "layout_style_template: ok\n";
    return 0;
}
