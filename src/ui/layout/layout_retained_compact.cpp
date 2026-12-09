// SPDX-License-Identifier: MIT
//
// Compaction of the retained tree's Yoga nodes (see `compact_yoga_nodes` in layout_retained.hpp).
//
// Why it exists: the first layout of a long list builds a Yoga node for every row, because rows are
// parked only once their boxes are known. Parking frees the nodes of a row's content and keeps the
// row's own node, so the survivors are spread one per row across every chunk of the node arena and
// none can be returned (3 000 guibench rows: 6 658 live nodes in ten 2 MB chunks, 21 MB for 2.9 MB
// of nodes). The arena hands out the lowest chunk with a free slot, so re-creating a surviving node
// moves it down, and once every node above the lowest holes has moved the high chunks are empty.

#include "layout_retained.hpp"
#include "tessera/ui/layout/yoga_counters.hpp"

#include <cstddef>
#include <vector>

#include <yoga/Yoga.h>
#include <yoga/node/NodeArena.h>

namespace tessera::ui::layout::detail {
namespace {

// A huge chunk is 2 MiB (NodeArena.cpp); a tree that fits in fewer than half the slots of the
// chunks it holds is worth compacting.
constexpr std::size_t kHugeChunkBytes = 2U * 1024U * 1024U;
// After a compaction the next one waits this many passes, so a tree the compaction cannot improve
// (nodes with children stay where they are) is not walked every frame.
constexpr std::uint64_t kCompactionCooldownPasses = 32;

bool sparse(const YogaArenaStats& stats) {
    if (stats.huge_chunks < 2 || stats.node_bytes == 0) {
        return false;
    }
    const std::size_t capacity = stats.huge_chunks * (kHugeChunkBytes / stats.node_bytes);
    return stats.live_nodes * 2 < capacity;
}

// Re-creates `child`'s Yoga node and puts the copy where the old one was in `parent`'s child list.
// The clone is the same node to everything that reads it: it carries the style, the layout, the
// caches, the flags, the context (the retained node, which does not move) and the callbacks, and
// the copy of the child list names the same children, which are re-owned one by one (a swap of a
// child for itself sets the owner and changes nothing else, and does not dirty anything).
void move_node(RetainedNode& parent, std::size_t index, RetainedNode& child) {
    const YGNodeRef old_node = child.node;
    const YGNodeRef fresh = YGNodeClone(old_node);
    YGNodeSwapChild(parent.node, fresh, index);
    const std::size_t count = YGNodeGetChildCount(fresh);
    for (std::size_t i = 0; i < count; ++i) {
        YGNodeSwapChild(fresh, YGNodeGetChild(fresh, i), i);
    }
    child.node = fresh;
    // The old node is no longer in its owner's child list and its children belong to the copy, so
    // freeing it must not look for either (a scan of a long list per node): finalize releases the
    // node and nothing else.
    YGNodeFinalize(old_node);
}

} // namespace

void compact_yoga_nodes(RetainedTreeState& state, RetainedNode& root) {
    if (state.pass < state.next_compaction || !sparse(yoga_arena_stats())) {
        return;
    }
    state.next_compaction = state.pass + kCompactionCooldownPasses;
    std::vector<RetainedNode*> stack{&root};
    while (!stack.empty()) {
        RetainedNode* const parent = stack.back();
        stack.pop_back();
        for (std::size_t i = 0; i < parent->children.size(); ++i) {
            RetainedNode* const child = parent->children[i];
            // Parents first: a moved parent re-owns its children, and a child then swaps into
            // the new parent's list.
            if (child->node != nullptr && YGNodeGetChild(parent->node, i) == child->node &&
                facebook::yoga::detail::nodePrefersLowerSlot(child->node)) {
                move_node(*parent, i, *child);
                ++state.compacted_nodes;
            }
            if (!child->children.empty()) {
                stack.push_back(child);
            }
        }
    }
}

} // namespace tessera::ui::layout::detail
