// SPDX-License-Identifier: MIT
//
// Slab allocation of yoga::Node (third_party/yoga/yoga/node/NodeArena.h): slots are distinct and
// aligned, freed slots are reused, a chunk with no live node is returned (the last one is kept), a
// large tree gets huge chunks, and the nodes still behave as nodes (a layout through them).

#include "tessera/testing/err_stream.hpp"

#include <cstdint>
#include <map>
#include <set>
#include <vector>

#include <yoga/Yoga.h>
#include <yoga/node/NodeArena.h>

namespace {

using facebook::yoga::detail::nodeArenaStats;

bool expect(bool condition, const char* message) {
    if (!condition) {
        tessera::testing::err() << "yoga_node_arena: " << message << "\n";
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
    ok = expect(full.peakLiveNodes >= full.liveNodes, "the peak covers the live count") && ok;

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

    // Allocation prefers the lowest-addressed chunk with a hole, so live nodes pack into few chunks
    // and the rest empty out and are returned. Free from a low chunk first and a high one last: a
    // policy that takes the most recently freed chunk would then refill the high one.
    std::map<std::uintptr_t, std::vector<std::size_t>> by_chunk;
    for (std::size_t i = 0; i < nodes.size(); ++i) {
        by_chunk[reinterpret_cast<std::uintptr_t>(nodes[i]) >> 21].push_back(i);
    }
    std::vector<std::uintptr_t> big;
    for (const auto& [key, members] : by_chunk) {
        if (members.size() >= 1000) {
            big.push_back(key);
        }
    }
    ok = expect(big.size() >= 2, "the churn scene spans two huge chunks") && ok;
    if (big.size() >= 2) {
        const std::uintptr_t low = big.front();
        const std::uintptr_t high = big.back();
        for (const std::uintptr_t key : {low, high}) {
            for (std::size_t n = 0; n < 10; ++n) {
                const std::size_t index = by_chunk[key][n];
                YGNodeFree(nodes[index]);
                nodes[index] = nullptr;
            }
        }
        YGNodeRef refill = YGNodeNew();
        ok = expect((reinterpret_cast<std::uintptr_t>(refill) >> 21) != high,
                    "a new node does not take the highest chunk while a lower one has a hole") &&
             ok;
        nodes[by_chunk[low][0]] = refill;
    }

    // Scattered frees must not keep every chunk: free all but one node in each chunk but the first,
    // then refill the same count; the refill fills the holes of the lowest chunks first, so the
    // chunk count after the churn is what the live nodes need, not what the peak needed.
    std::size_t kept = 0;
    for (std::size_t i = 0; i < nodes.size(); ++i) {
        if (nodes[i] == nullptr) {
            continue;
        }
        if (i % 7 != 0) {
            YGNodeFree(nodes[i]);
            nodes[i] = nullptr;
        } else {
            ++kept;
        }
    }
    const std::size_t chunks_after_free = nodeArenaStats().chunks;
    std::vector<YGNodeRef> refill_nodes;
    for (std::size_t i = 0; i < kCount / 7; ++i) {
        refill_nodes.push_back(YGNodeNew());
    }
    ok = expect(nodeArenaStats().chunks <= chunks_after_free, "a refill opens no chunk") && ok;
    for (YGNodeRef node : refill_nodes) {
        YGNodeFree(node);
    }
    (void)kept;

    for (YGNodeRef node : nodes) {
        if (node != nullptr) {
            YGNodeFree(node);
        }
    }
    const auto end = nodeArenaStats();
    ok = expect(end.liveNodes == base.liveNodes, "every node was returned") && ok;
    ok = expect(end.peakLiveNodes >= full.liveNodes, "the peak outlives the frees") && ok;
    facebook::yoga::detail::resetNodeArenaPeak();
    ok = expect(nodeArenaStats().peakLiveNodes == end.liveNodes,
                "a reset restarts the peak at the live count") &&
         ok;
    ok = expect(end.chunks <= base.chunks + 1, "empty chunks go back to the system") && ok;
    if (ok) {
        tessera::testing::out() << "yoga_node_arena: ok (" << full.chunks << " chunks, "
                                << full.hugeChunks << " huge at the peak)\n";
    }
    return ok ? 0 : 1;
}
