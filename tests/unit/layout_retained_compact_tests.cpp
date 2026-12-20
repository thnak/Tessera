// SPDX-License-Identifier: MIT
//
// The pool after rows were parked (the successor of the old engine's node-arena compaction test): a
// long list is laid out with every row's content, then the content is dropped the way parking drops
// it, leaving one node per row. The surviving nodes must be packed into the lowest chunks (the pool
// compaction of `LayoutTree::compact`, asserted directly by `layout_context_pool`), and every pass
// must still equal a from-scratch layout, before and after the move and through later edits. The
// ledger here is the store's own: live nodes return to the parked count, and the peak does not.

#include "tessera/testing/err_stream.hpp"
#include "tessera/ui/layout/layout_engine.hpp"
#include "tessera/ui/text/text_measure.hpp"

#include <cmath>
#include <cstddef>
#include <cstdint>
#include <initializer_list>
#include <string>
#include <utility>
#include <vector>

namespace {

using tessera::ui::layout::LayoutBox;
using tessera::ui::layout::LayoutEngine;
using tessera::ui::layout::LayoutInput;
using tessera::ui::layout::LayoutResult;
using tessera::ui::layout::LayoutViewport;
using tessera::ui::style::ComputedStyle;

constexpr std::size_t kRows = 1500;
constexpr std::size_t kKids = 14;

bool expect(bool condition, const char* message) {
    if (!condition) {
        tessera::testing::err() << "retained compact: " << message << "\n";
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

LayoutInput node(std::uint64_t id, ComputedStyle computed, std::vector<LayoutInput> children = {}) {
    LayoutInput result;
    result.id = id;
    result.style = std::move(computed);
    result.children = std::move(children);
    return result;
}

// `with_content` false parks every row: the shell stays, its children are gone, as a parked row
// keeps its placeholder.
LayoutInput list(bool with_content) {
    const ComputedStyle row_style = style({{"display", "flex"}, {"flex-direction", "row"}});
    const ComputedStyle cell_style = style({{"width", "20px"}, {"height", "10px"}});
    LayoutInput root =
        node(1, style({{"display", "flex"}, {"flex-direction", "column"}, {"width", "300px"}}));
    for (std::size_t row = 0; row < kRows; ++row) {
        std::vector<LayoutInput> kids;
        if (with_content) {
            for (std::size_t kid = 0; kid < kKids; ++kid) {
                kids.push_back(node(100 + row * (kKids + 1) + kid + 1, cell_style));
            }
        }
        root.children.push_back(node(100 + row * (kKids + 1), row_style, std::move(kids)));
    }
    return root;
}

bool same_boxes(const LayoutResult& retained, const LayoutResult& cold, const char* step) {
    if (retained.boxes.size() != cold.boxes.size()) {
        tessera::testing::err() << "  " << step << ": box count " << retained.boxes.size() << " vs "
                                << cold.boxes.size() << "\n";
        return false;
    }
    for (std::size_t i = 0; i < retained.boxes.size(); ++i) {
        const LayoutBox& lhs = retained.boxes[i];
        const LayoutBox& rhs = cold.boxes[i];
        const bool same = lhs.id == rhs.id && std::abs(lhs.bounds.x - rhs.bounds.x) <= 0.01f &&
                          std::abs(lhs.bounds.y - rhs.bounds.y) <= 0.01f &&
                          std::abs(lhs.bounds.width - rhs.bounds.width) <= 0.01f &&
                          std::abs(lhs.bounds.height - rhs.bounds.height) <= 0.01f;
        if (!same) {
            tessera::testing::err()
                << "  " << step << " box " << i << " id " << lhs.id << " differs\n";
            return false;
        }
    }
    return true;
}

LayoutResult cold(const LayoutInput& root, const LayoutViewport& viewport) {
    LayoutEngine scratch;
    return scratch.layout(root, viewport);
}

} // namespace

int main() {
    const LayoutViewport viewport{300.0f, 600.0f};
    LayoutEngine engine;
    LayoutResult result;

    engine.layout_update(result, list(true), viewport);
    if (!same_boxes(result, cold(list(true), viewport), "full")) {
        return 1;
    }
    const std::size_t full_nodes = engine.node_stats().live_nodes;
    const std::size_t peak = engine.node_stats().peak_live_nodes;
    if (!expect(full_nodes == 1 + kRows * (kKids + 1), "the full list built every node") ||
        !expect(peak >= full_nodes, "the peak covers the full list")) {
        return 1;
    }

    // Park the content: the shells survive, every cell's node is released.
    engine.layout_update(result, list(false), viewport);
    if (!same_boxes(result, cold(list(false), viewport), "parked")) {
        return 1;
    }
    if (!expect(engine.node_stats().live_nodes == 1 + kRows,
                "parked rows released their children's nodes")) {
        return 1;
    }
    // A steady parked frame adds nothing and changes nothing.
    const std::size_t parked = engine.node_stats().live_nodes;
    engine.layout_update(result, list(false), viewport);
    if (!expect(engine.node_stats().live_nodes == parked,
                "a steady parked frame changed the pool") ||
        !expect(!result.changed_all && result.changed.empty(),
                "a steady parked frame moved a box")) {
        return 1;
    }

    // Wake them again: the slots are recycled and the layout is the full one, unchanged.
    engine.layout_update(result, list(true), viewport);
    if (!same_boxes(result, cold(list(true), viewport), "woken")) {
        return 1;
    }
    if (!expect(engine.node_stats().live_nodes == full_nodes,
                "waking rebuilt the same node count") ||
        !expect(engine.node_stats().peak_live_nodes == peak, "waking raised the peak again")) {
        return 1;
    }

    // A later edit after the compaction still matches a from-scratch layout.
    LayoutInput edited = list(true);
    edited.children[3].style.set("width", "240px");
    engine.layout_update(result, edited, viewport);
    if (!same_boxes(result, cold(edited, viewport), "edited")) {
        return 1;
    }

    tessera::testing::out() << "retained compact: " << full_nodes << " nodes, peak " << peak
                            << ", parked " << parked << "\n";
    return 0;
}
