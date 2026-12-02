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

    std::vector<Entry> entries;
    std::array<Snapshot, kSnapshots> snapshots;
    std::size_t next_snapshot = 0;
    // How many lookups walked the scene and how many reused a snapshot. Counters only: they let a
    // test (and a profile) see that a steady frame stopped walking.
    std::uint64_t walks = 0;
    std::uint64_t reuses = 0;
};

} // namespace tessera::ui::frame::detail
