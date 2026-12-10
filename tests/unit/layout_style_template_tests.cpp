// SPDX-License-Identifier: MIT
//
// Siblings that share one computed style (equal-storage copies) get their Yoga style and derived
// facts copied from the first one applied in the pass instead of parsed again
// (docs/design/performance-findings.md 3.4e). The retained result must still equal the from-scratch
// layout box for box, including after a viewport change, where a result baked from the old viewport
// (`vw`, `vh`) must not be reused.

#include "layout_cold.hpp"
#include "layout_retained.hpp"
#include "tessera/testing/err_stream.hpp"
#include "tessera/ui/layout/layout_engine.hpp"
#include "tessera/ui/layout/layout_signature.hpp"
#include "tessera/ui/text/text_measure.hpp"
#include "tessera/ui/text/text_measure_cache.hpp"

#include <cmath>
#include <cstddef>
#include <cstdint>
#include <initializer_list>
#include <memory>
#include <string>
#include <utility>
#include <vector>

namespace {

using tessera::ui::layout::LayoutInput;
using tessera::ui::layout::LayoutResult;
using tessera::ui::layout::LayoutViewport;
using tessera::ui::layout::detail::layout_cold;
using tessera::ui::layout::detail::RetainedTree;
using tessera::ui::style::ComputedStyle;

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
    result.style = computed; // a copy shares the storage, which is what the pass keys on
    result.children = std::move(children);
    result.set_text(std::move(text));
    return result;
}

void stamp(LayoutInput& root, const LayoutViewport& viewport) {
    tessera::ui::layout::LayoutSignatureBuilder builder(viewport);
    const auto visit = [&builder](auto&& self, LayoutInput& input) -> void {
        builder.enter(input);
        for (LayoutInput& child : input.children) {
            self(self, child);
        }
        input.subtree_signature = builder.leave(input.children.size());
    };
    visit(visit, root);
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
    const auto measurer = std::make_shared<tessera::ui::text::StubTextMeasurer>();
    tessera::ui::text::TextMeasureCache cache(measurer, 1024);
    RetainedTree retained;
    LayoutInput scene = page();

    bool first_pass = true;
    for (const LayoutViewport viewport :
         {LayoutViewport{600.0f, 200.0f}, LayoutViewport{400.0f, 300.0f},
          LayoutViewport{900.0f, 500.0f}}) {
        stamp(scene, viewport);
        const std::size_t hits_before = retained.style_template_hits();
        const LayoutResult warm = retained.layout(scene, viewport, cache);
        const LayoutResult cold = layout_cold(scene, viewport, viewport.width, viewport.height,
                                              cache, /*as_grid_item=*/false);
        if (!same_boxes(warm, cold, "viewport pass")) {
            return 1;
        }
        // The first pass applies every style: 120 children share three styles, so all but the first
        // of each (per parent fill) is a copy. A later size-only pass re-applies just the nodes
        // whose style read a viewport unit, the 40 `10vw` cells, so 39 of them copy the first.
        const std::size_t expected_hits = first_pass ? 100 : 39;
        first_pass = false;
        if (retained.style_template_hits() - hits_before < expected_hits) {
            tessera::testing::err()
                << "layout_style_template: siblings did not reuse the applied style ("
                << (retained.style_template_hits() - hits_before) << " hits)\n";
            return 2;
        }
    }

    // A steady pass applies nothing and still matches.
    {
        const LayoutViewport viewport{900.0f, 500.0f};
        const std::size_t applications = retained.style_applications();
        const LayoutResult warm = retained.layout(scene, viewport, cache);
        const LayoutResult cold = layout_cold(scene, viewport, viewport.width, viewport.height,
                                              cache, /*as_grid_item=*/false);
        if (!same_boxes(warm, cold, "steady pass") ||
            retained.style_applications() != applications) {
            return 3;
        }
    }
    tessera::testing::out() << "layout_style_template: ok\n";
    return 0;
}
