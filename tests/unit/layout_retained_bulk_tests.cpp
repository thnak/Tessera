// SPDX-License-Identifier: MIT
//
// The store's child-list path (the successor of the retained tree's bulk reconcile): a container
// whose list changes in many places is spliced in one step instead of one node at a time. Every
// shape of change has to equal a from-scratch layout, box for box, like the randomized gate in
// layout_retained_tests.cpp, and a churn of dropped-and-added ids must not leave stale nodes.

#include "tessera/testing/err_stream.hpp"
#include "tessera/ui/layout/layout_engine.hpp"
#include "tessera/ui/text/text_measure.hpp"

#include <algorithm>
#include <cmath>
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

LayoutResult cold(const LayoutInput& root, const LayoutViewport& viewport) {
    LayoutEngine scratch;
    return scratch.layout(root, viewport);
}

} // namespace

int main() {
    const LayoutViewport viewport{600.0f, 200.0f};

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
    LayoutEngine bulk;
    LayoutResult bulk_result;
    std::uint32_t step = 0;
    for (const std::vector<std::uint64_t>& ids : steps) {
        const LayoutInput scene_input = list(ids);
        bulk.layout_update(bulk_result, scene_input, viewport);
        if (!same_boxes(bulk_result, cold(scene_input, viewport), 30000 + step++)) {
            return 1;
        }
    }

    // Churn: every step drops 100 nodes and adds 100, so the pool recycles the dropped slots. The
    // layout must still equal a cold one and the store must hold exactly the live nodes, not the
    // ones that left.
    LayoutEngine churn;
    LayoutResult churn_result;
    std::size_t steady_nodes = 0;
    for (std::uint32_t churn_step = 0; churn_step < 80; ++churn_step) {
        const std::uint64_t first = 2000 + static_cast<std::uint64_t>(churn_step) * 25;
        const LayoutInput scene_input = list(range(first, first + 100));
        churn.layout_update(churn_result, scene_input, viewport);
        if (!same_boxes(churn_result, cold(scene_input, viewport), 40000 + churn_step)) {
            return 1;
        }
        if (churn_step == 1) {
            steady_nodes = churn.node_stats().live_nodes;
        } else if (churn_step > 1 &&
                   !expect(churn.node_stats().live_nodes == steady_nodes,
                           "recycled nodes do not leave stale entries in the tree")) {
            return 1;
        }
    }

    tessera::testing::out() << "retained bulk: passed\n";
    return 0;
}
