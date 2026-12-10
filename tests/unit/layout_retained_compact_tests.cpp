// SPDX-License-Identifier: MIT
//
// Compaction of the retained tree's Yoga nodes (layout_retained_compact.cpp). A long list is laid
// out with every row's content, then the content is dropped the way parking drops it, leaving one
// node per row spread over every chunk of the node arena. The next pass must re-create those nodes
// (rows that kept their children included)
// in the lowest chunks so the higher ones are returned, and the boxes must stay exactly what a
// from-scratch layout gives, before and after the move and through later edits.

#include "layout_cold.hpp"
#include "layout_retained.hpp"
#include "tessera/testing/err_stream.hpp"
#include "tessera/ui/layout/layout_engine.hpp"
#include "tessera/ui/text/text_measure.hpp"
#include "tessera/ui/text/text_measure_cache.hpp"

#include <cmath>
#include <cstdint>
#include <memory>
#include <utility>
#include <vector>

#include <yoga/node/NodeArena.h>

namespace {

using facebook::yoga::detail::nodeArenaStats;
using tessera::ui::layout::LayoutBox;
using tessera::ui::layout::LayoutInput;
using tessera::ui::layout::LayoutResult;
using tessera::ui::layout::LayoutViewport;
using tessera::ui::layout::detail::layout_cold;
using tessera::ui::layout::detail::RetainedTree;
using tessera::ui::style::ComputedStyle;

constexpr std::size_t kRows = 1500;
constexpr std::size_t kKids = 14;

bool expect(bool condition, const char* message) {
    if (!condition) {
        tessera::testing::err() << "retained_compact: " << message << "\n";
    }
    return condition;
}

ComputedStyle style(std::initializer_list<std::pair<const char*, const char*>> values) {
    ComputedStyle result;
    for (const auto& [property, value] : values) {
        result.set(property, value);
    }
    return result;
}

// Row `r` holds `kids[r]` boxes of 10 by 10; a parked row holds none and keeps its fixed height.
LayoutInput build(const std::vector<std::size_t>& kids) {
    LayoutInput root;
    root.id = 1;
    root.style = style({{"display", "flex"}, {"flex-direction", "column"}, {"width", "600px"}});
    const ComputedStyle row_style =
        style({{"display", "flex"}, {"flex-direction", "row"}, {"height", "20px"}});
    const ComputedStyle kid_style = style({{"width", "10px"}, {"height", "10px"}});
    for (std::size_t r = 0; r < kids.size(); ++r) {
        LayoutInput row;
        row.id = 100 + r * 100;
        row.style = row_style;
        for (std::size_t k = 0; k < kids[r]; ++k) {
            LayoutInput kid;
            kid.id = row.id + 1 + k;
            kid.style = kid_style;
            row.children.push_back(std::move(kid));
        }
        root.children.push_back(std::move(row));
    }
    return root;
}

bool same_boxes(const LayoutResult& retained, const LayoutResult& cold, const char* what) {
    if (retained.boxes.size() != cold.boxes.size()) {
        tessera::testing::err() << "retained_compact: " << what << ": box count "
                                << retained.boxes.size() << " vs " << cold.boxes.size() << "\n";
        return false;
    }
    for (std::size_t i = 0; i < retained.boxes.size(); ++i) {
        const LayoutBox& lhs = retained.boxes[i];
        const LayoutBox& rhs = cold.boxes[i];
        if (lhs.id != rhs.id || std::abs(lhs.bounds.x - rhs.bounds.x) > 0.01f ||
            std::abs(lhs.bounds.y - rhs.bounds.y) > 0.01f ||
            std::abs(lhs.bounds.width - rhs.bounds.width) > 0.01f ||
            std::abs(lhs.bounds.height - rhs.bounds.height) > 0.01f) {
            tessera::testing::err()
                << "retained_compact: " << what << ": box " << i << " id " << lhs.id << "\n";
            return false;
        }
    }
    return true;
}

} // namespace

int main() {
    const LayoutViewport viewport{600.0f, 400.0f};
    const auto measurer = std::make_shared<tessera::ui::text::StubTextMeasurer>();
    tessera::ui::text::TextMeasureCache cache(measurer, 64);
    RetainedTree tree;
    bool ok = true;

    const auto check = [&](const LayoutInput& input, const char* what) {
        const LayoutResult retained = tree.layout(input, viewport, cache);
        const LayoutResult cold = layout_cold(input, viewport, viewport.width, viewport.height,
                                              cache, /*as_grid_item=*/false);
        return same_boxes(retained, cold, what);
    };

    std::vector<std::size_t> kids(kRows, kKids);
    ok = check(build(kids), "first layout, every row realized") && ok;
    const auto full = nodeArenaStats();
    ok = expect(full.hugeChunks >= 4, "the realized list spans four huge chunks") && ok;
    ok = expect(tree.compacted_nodes() == 0, "a full tree has nothing to compact") && ok;

    // Park every row but the last twenty: their content goes, the row nodes stay. The awake rows
    // are the newest nodes, so they sit in the highest chunk and are moved with their children.
    for (std::size_t r = 0; r + 20 < kRows; ++r) {
        kids[r] = 0;
    }
    ok = check(build(kids), "rows parked") && ok;
    const auto packed = nodeArenaStats();
    ok = expect(tree.compacted_nodes() > 0, "the nodes above a lower chunk were moved") && ok;
    ok = expect(packed.chunks < full.chunks, "the emptied chunks went back to the system") && ok;
    ok =
        expect(packed.hugeChunks <= 2, "about two thousand live nodes fit one or two chunks") && ok;

    // Rows wake and park again: new nodes take the holes, and every frame still matches a cold
    // layout.
    for (std::size_t round = 0; round < 8; ++round) {
        for (std::size_t r = 0; r < kRows; ++r) {
            kids[r] = (r + round * 37) % 150 < 12 ? kKids : 0;
        }
        ok = check(build(kids), "churn") && ok;
    }

    // An unchanged tree does not walk again inside the cooldown.
    const std::size_t moved = tree.compacted_nodes();
    for (int i = 0; i < 3; ++i) {
        ok = check(build(kids), "steady") && ok;
    }
    ok = expect(tree.compacted_nodes() == moved, "a steady tree moves nothing") && ok;

    if (ok) {
        tessera::testing::out() << "retained_compact: ok (" << full.chunks
                                << " chunks at the peak, " << packed.chunks << " after, " << moved
                                << " nodes moved)\n";
    }
    return ok ? 0 : 1;
}
