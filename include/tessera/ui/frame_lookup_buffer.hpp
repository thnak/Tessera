// SPDX-License-Identifier: MIT
//
// The retained storage behind `frame::detail::NodeLookup` (src/ui/frame/node_lookup.hpp). It is a
// public header only because `FramePipeline` holds one by value; nothing else should name it.
//
// Besides the working `entries` (the ids a stage asks for, then the nodes they resolved to) it
// keeps the last few *resolved* id sets. A lookup that asks for the same ids against the same root
// while the scene's shape has not changed (`scene_identity_epoch`) gets the same nodes back, so a
// steady frame - the common one - does not walk the whole tree to find the one animated node.
// Several slots, because one frame resolves different id sets in turn (the animation targets, the
// interpolated boxes, the restyled nodes) and a single slot would be overwritten by each.
//
// A snapshot only helps when the *same* ids come back. A hover does not: the nodes in transition
// change every frame, so each lookup missed and walked the whole tree (about three cache lines a
// node; 57% of the LLC misses of a 3,000-row hover frame). Once a second lookup arrives at an epoch
// the buffer has already walked for, it builds an `index` of every node that has an id (16 bytes
// each), and every later lookup at that epoch is a binary search per id.

#pragma once

#include "tessera/ui/scene/node_fwd.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <utility>
#include <vector>

namespace tessera::ui::frame::detail {

struct NodeLookupBuffer {
    using Entry = std::pair<NodeId, Node*>;

    struct Snapshot {
        std::vector<Entry> resolved; // sorted by id, nodes filled in
        const Node* root = nullptr;
        std::uint64_t epoch = 0;
        bool valid = false;
    };
    static constexpr std::size_t kSnapshots = 4;

    // Every node with a nonzero id under `root`, sorted by id, a duplicate resolved to the last in
    // pre-order. Valid for one root at one identity epoch, like a snapshot.
    struct Index {
        std::vector<Entry> sorted;
        const Node* root = nullptr;
        std::uint64_t epoch = 0;
        bool valid = false;
    };

    std::vector<Entry> entries;
    std::array<Snapshot, kSnapshots> snapshots;
    Index index;
    // The root and epoch of the last walk that did not build an index: a lookup that arrives at the
    // same pair is the second at a steady scene, which is the signal to index it.
    const Node* walked_root = nullptr;
    std::uint64_t walked_epoch = 0;
    bool walked = false;
    std::size_t next_snapshot = 0;
    // How many lookups walked the scene and how many reused a snapshot. Counters only: they let a
    // test (and a profile) see that a steady frame stopped walking.
    std::uint64_t walks = 0;
    std::uint64_t reuses = 0;
    std::uint64_t indexed = 0; // lookups answered from `index` without a walk
};

} // namespace tessera::ui::frame::detail
