// SPDX-License-Identifier: MIT
//
// The retained tree's bulk child-list path (layout_retained_reconcile.cpp): a container whose list
// changes in many places is rebuilt in one step instead of one Yoga insert or remove per child.
// Every shape of change has to equal a from-scratch layout, box for box, like the randomized gate
// in layout_retained_tests.cpp.

#include "layout_cold.hpp"
#include "layout_retained.hpp"
#include "tessera/testing/err_stream.hpp"
#include "tessera/ui/layout/layout_engine.hpp"
#include "tessera/ui/text/text_measure.hpp"
#include "tessera/ui/text/text_measure_cache.hpp"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <memory>
#include <string>
#include <utility>
#include <vector>

namespace {

using tessera::ui::layout::LayoutBox;
using tessera::ui::layout::LayoutInput;
using tessera::ui::layout::LayoutResult;
using tessera::ui::layout::LayoutViewport;
using tessera::ui::layout::detail::layout_cold;
using tessera::ui::layout::detail::RetainedTree;
using tessera::ui::style::ComputedStyle;

bool expect(bool condition, const char* message) {
    if (!condition) {
        tessera::testing::err() << "retained bulk: " << message << "\n";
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

bool same_boxes(const LayoutResult& retained, const LayoutResult& cold, std::uint32_t step) {
    if (retained.boxes.size() != cold.boxes.size()) {
        tessera::testing::err() << "  step " << step << ": box count " << retained.boxes.size()
                                << " vs " << cold.boxes.size() << "\n";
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
            tessera::testing::err() << "  step " << step << " box " << i << " id " << lhs.id
                                    << " vs " << rhs.id << "\n";
            return false;
        }
    }
    return true;
}

} // namespace

int main() {
    const LayoutViewport viewport{600.0f, 200.0f};
    const auto measurer = std::make_shared<tessera::ui::text::StubTextMeasurer>();
    tessera::ui::text::TextMeasureCache cache(measurer, 1024);

    {
        const auto cell = [](std::uint64_t id) {
            const std::string width = std::to_string(20 + static_cast<int>(id % 7) * 5) + "px";
            ComputedStyle computed = style({{"height", "10px"}});
            computed.set("width", width);
            if (id % 11 == 0) {
                computed.set("display", "contents");
            }
            return node(id, std::move(computed));
        };
        const auto list = [&](const std::vector<std::uint64_t>& ids) {
            std::vector<LayoutInput> kids;
            for (const std::uint64_t id : ids) {
                kids.push_back(cell(id));
            }
            return node(1,
                        style({{"display", "flex"},
                               {"flex-direction", "row"},
                               {"flex-wrap", "wrap"},
                               {"width", "300px"},
                               {"height", "400px"}}),
                        std::move(kids));
        };
        const auto range = [](std::uint64_t first, std::uint64_t last) {
            std::vector<std::uint64_t> ids;
            for (std::uint64_t id = first; id <= last; ++id) {
                ids.push_back(id);
            }
            return ids;
        };
        const auto every_other = [&](std::uint64_t first, std::uint64_t last) {
            std::vector<std::uint64_t> ids;
            for (std::uint64_t id = first; id <= last; id += 2) {
                ids.push_back(id);
            }
            return ids;
        };
        std::vector<std::uint64_t> reversed = range(100, 139);
        std::reverse(reversed.begin(), reversed.end());
        std::vector<std::uint64_t> mixed = every_other(101, 139); // drops half
        std::reverse(mixed.begin(), mixed.end());                 // reorders the rest
        for (std::uint64_t id = 200; id < 212; ++id) {
            mixed.insert(mixed.begin() + static_cast<std::ptrdiff_t>(id % 5), id); // and adds
        }
        const std::vector<std::uint64_t> steps[] = {
            range(100, 139),       // base
            range(100, 139),       // steady
            every_other(100, 139), // half removed
            range(100, 139),       // all of them back (many added)
            reversed,              // reversal (many moves)
            reversed,              // steady after the rebuild
            mixed,                 // removed, reordered and added at once
            {},                    // emptied
            range(100, 139),       // refilled with the same ids
            range(105, 109),       // few removed: the per-child path
            range(105, 110),       // one added
        };
        RetainedTree bulk;
        std::uint32_t step = 0;
        for (const std::vector<std::uint64_t>& ids : steps) {
            const LayoutInput scene_input = list(ids);
            const LayoutResult warm = bulk.layout(scene_input, viewport, cache);
            const LayoutResult cold =
                layout_cold(scene_input, viewport, viewport.width, viewport.height, cache,
                            /*as_grid_item=*/false);
            if (!same_boxes(warm, cold, 30000 + step++)) {
                return 1;
            }
        }
        // Eight of the eleven steps change the list in eight or more places (the first fill, half
        // removed, all added, the reversal, the mix, emptied, refilled, 35 removed); the other
        // three (two steady, one added) take the per-child path or none, so the count is exact.
        if (!expect(bulk.bulk_reconciles() == 8, "the bulk path ran for every large change")) {
            return 1;
        }

        // Churn: every step drops 25 nodes and adds 25, so the retained nodes of the dropped ones
        // are recycled for the new ones (RetainedNodePool). The layout must still equal a cold one
        // and the tree must hold exactly the live nodes, not the ones that left.
        RetainedTree churn;
        std::size_t steady_nodes = 0;
        for (std::uint32_t churn_step = 0; churn_step < 80; ++churn_step) {
            const std::uint64_t first = 2000 + static_cast<std::uint64_t>(churn_step) * 25;
            const LayoutInput scene_input = list(range(first, first + 100));
            const LayoutResult warm = churn.layout(scene_input, viewport, cache);
            const LayoutResult cold =
                layout_cold(scene_input, viewport, viewport.width, viewport.height, cache,
                            /*as_grid_item=*/false);
            if (!same_boxes(warm, cold, 40000 + churn_step)) {
                return 1;
            }
            if (churn_step == 1) {
                steady_nodes = churn.node_count();
            } else if (churn_step > 1 &&
                       !expect(churn.node_count() == steady_nodes,
                               "recycled nodes do not leave stale entries in the tree")) {
                return 1;
            }
        }
    }

    tessera::testing::out() << "retained bulk: passed\n";
    return 0;
}
