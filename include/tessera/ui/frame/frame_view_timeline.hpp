// SPDX-License-Identifier: MIT

// The frame pipeline's view-timeline producer (issue #1721 slice 3): before each animation
// tick it syncs one pipeline-owned `ViewTimeline` pair per animated node (X and Y), computed
// from the node's layout box against its nearest scrollable ancestor's scrollport — or, when
// there is none, the scene root's box as the viewport (the CSS rule: the nearest ancestor
// scroll container, else the initial containing block). The full rule is in
// docs/design/animation-runtime/ section 18.
//
// Ownership: pairs live in `ViewTimelineStore`, a pipeline-owned insertion-ordered vector keyed
// by node serial. A pair's `ViewTimeline` objects NEVER move (the vector reserves; growth
// copies the pair struct — the pointers an entry borrows name the `ScrollTimeline` inside the
// pair's `ViewTimeline`, which must stay put, so the store growth path moves pairs into a
// fresh arena... see the implementation note in `src/ui/frame/frame_view_timeline.cpp`: pairs
// are heap-stable because the store allocates each pair once and never relocates it). Entries
// borrow those pointers for the pipeline's life; removing a node prunes its pair and stops its
// entries in the same pass (see `sync_view_timelines`), so a borrowed pointer never outlives
// its owner. Parked (`!rendered()`) nodes keep their pair but never re-sync: progress frozen.

#pragma once

#include "tessera/ui/animation/view_timeline.hpp"
#include "tessera/ui/scene/node_fwd.hpp"

#include <cstddef>
#include <cstdint>
#include <memory>
#include <vector>

namespace tessera::ui::frame {

// One node's view timelines, one per axis (`view(x)` binds `x`, `view()`/`view(y)` binds `y`).
// Heap-allocated once per node so the `ScrollTimeline` inside each `ViewTimeline` has a stable
// address for as long as the pair lives in the store.
struct ViewTimelinePairStorage {
    animation::ViewTimeline x;
    animation::ViewTimeline y;

    ViewTimelinePairStorage();
};

// The pipeline-owned per-node view timelines (issue #1721 slice 3), sorted by node id;
// `resolve` creates on first ask (the style stage asks once per rendered node whose animations
// read a `view()` timeline) and `prune_absent` drops pairs whose node left the tree or stopped
// animating, AFTER their runtime entries were stopped by the caller.
class ViewTimelineStore {
public:
    // The pair for `node_id`, created (axis-correct) on first ask. The returned pointer is
    // stable until `prune_absent` drops it.
    [[nodiscard]] ViewTimelinePairStorage* resolve(std::uint64_t node_id);
    [[nodiscard]] const ViewTimelinePairStorage* find(std::uint64_t node_id) const noexcept;
    // Drops every pair whose id is not in `live_ids` (a retained scratch vector the caller
    // fills each sync). Returns the number dropped.
    std::size_t prune_absent(const std::vector<std::uint64_t>& live_ids);
    [[nodiscard]] std::size_t size() const noexcept {
        return entries_.size();
    }
    [[nodiscard]] std::uint64_t id_at(std::size_t index) const noexcept {
        return entries_[index].id;
    }
    [[nodiscard]] ViewTimelinePairStorage* pair_at(std::size_t index) noexcept {
        return entries_[index].pair.get();
    }

private:
    struct Entry {
        std::uint64_t id = 0;
        std::unique_ptr<ViewTimelinePairStorage> pair;
    };
    [[nodiscard]] std::size_t lower_index(std::uint64_t node_id) const noexcept;
    std::vector<Entry> entries_; // sorted by id
};

// The ids a store holds, ascending (the pipeline's per-frame scratch).
[[nodiscard]] std::vector<std::uint64_t> view_store_ids(const ViewTimelineStore& store);

// Syncs one stored pair from its resolved node: nearest scrollable ancestor (O(depth) parent
// walk), else the root box as viewport. A parked node (`!rendered()`) is left untouched —
// progress frozen. Returns false when the node did not resolve to a rendered node.
bool sync_view_pair(Node& root, Node& subject, ViewTimelinePairStorage& pair) noexcept;

} // namespace tessera::ui::frame
