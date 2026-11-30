// SPDX-License-Identifier: MIT
//
// Slab allocation of yoga::Node (third_party/yoga/yoga/node/NodeArena.h): slots are distinct and
// aligned, freed slots are reused, a chunk with no live node is returned (the last one is kept), a
// large tree gets huge chunks, and the nodes still behave as nodes (a layout through them).

#include <cstdint>
#include <iostream>
#include <set>
#include <vector>

#include <yoga/Yoga.h>
#include <yoga/node/NodeArena.h>

namespace {

using facebook::yoga::detail::nodeArenaStats;

bool expect(bool condition, const char* message) {
    if (!condition) {
        std::cerr << "yoga_node_arena: " << message << "\n";
    }
    return condition;
}

} // namespace

int main() {
    const auto base = nodeArenaStats();
    constexpr std::size_t kCount = 20000;
    std::vector<YGNodeRef> nodes;
    nodes.reserve(kCount);
    std::set<std::uintptr_t> addresses;
    for (std::size_t i = 0; i < kCount; ++i) {
        YGNodeRef node = YGNodeNew();
        addresses.insert(reinterpret_cast<std::uintptr_t>(node));
        nodes.push_back(node);
    }
    bool ok = expect(addresses.size() == kCount, "every live node has its own slot");
    for (const std::uintptr_t address : addresses) {
        ok = expect(address % alignof(std::max_align_t) == 0 || address % 8 == 0,
                    "a slot is aligned") &&
             ok;
    }
    const auto full = nodeArenaStats();
    ok = expect(full.liveNodes == base.liveNodes + kCount, "live count follows allocation") && ok;
    ok = expect(full.hugeChunks >= 1, "a large tree gets huge chunks") && ok;

    // A tree still lays out through arena nodes.
    YGNodeRef root = nodes[0];
    YGNodeStyleSetWidth(root, 100.0f);
    YGNodeStyleSetHeight(root, 50.0f);
    YGNodeRef child = nodes[1];
    YGNodeStyleSetFlexGrow(child, 1.0f);
    YGNodeInsertChild(root, child, 0);
    YGNodeCalculateLayout(root, 100.0f, 50.0f, YGDirectionLTR);
    ok = expect(YGNodeLayoutGetWidth(child) == 100.0f && YGNodeLayoutGetHeight(child) == 50.0f,
                "layout runs on arena nodes") &&
         ok;
    YGNodeRemoveChild(root, child);

    // Free every other node, then allocate again: the slots are reused, no new chunk is needed.
    for (std::size_t i = 0; i < kCount; i += 2) {
        YGNodeFree(nodes[i]);
        nodes[i] = nullptr;
    }
    const auto holes = nodeArenaStats();
    for (std::size_t i = 0; i < kCount; i += 2) {
        nodes[i] = YGNodeNew();
    }
    ok = expect(nodeArenaStats().chunks == holes.chunks, "freed slots are reused") && ok;

    for (YGNodeRef node : nodes) {
        YGNodeFree(node);
    }
    const auto end = nodeArenaStats();
    ok = expect(end.liveNodes == base.liveNodes, "every node was returned") && ok;
    ok = expect(end.chunks <= base.chunks + 1, "empty chunks go back to the system") && ok;
    if (ok) {
        std::cout << "yoga_node_arena: ok (" << full.chunks << " chunks, " << full.hugeChunks
                  << " huge at the peak)\n";
    }
    return ok ? 0 : 1;
}
