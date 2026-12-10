/*
 * Tessera local patch (docs/specs/dependencies.md): slab allocation for yoga::Node.
 *
 * A layout pass visits thousands of nodes; with the general-purpose heap and 4 KB pages every visit is
 * a new page, and a miss in the 64-entry L1 data TLB, per node (dTLB misses were the second largest
 * cache cost of a steady frame, after the instruction cache). Nodes come from chunks instead: the
 * first few are small, so a screen with ten nodes pays 64 KB; once a tree has real size they are
 * 2 MB, aligned to 2 MB and advised as huge pages on Linux (`madvise`, honoured under the usual
 * transparent-hugepage setting), so 12 000 nodes sit in a few TLB entries. Freed slots are reused,
 * and a chunk with no live node goes back to the system (the last one is kept), so a dropped tree
 * does not pin its peak. Thread-safe (one mutex; allocation is not the hot path).
 *
 * Patch 16: a chunk is made of 64 KB blocks, each aligned to 64 KB and holding seven parallel arrays
 * of 64-byte groups (NodeGroups.h). A node is the slot of group 0; its other six groups are at
 * k * kNodeGroupStride from it, so no group needs a table or a lookup, and the stride is the same in
 * every chunk (a small chunk is one block, a huge one 32).
 */

#pragma once

#include <cstddef>

namespace facebook::yoga::detail {

void* allocateNode(std::size_t size);

// True when `node` is the address allocateNode just returned on this thread and no constructor has
// claimed it yet; the Node constructors call it, so a Node on the stack or in a vector (whose groups
// would not exist) stops with a message instead of writing past its own object.
bool claimNodeSlot(const void* node) noexcept;
void deallocateNode(void* node, std::size_t size) noexcept;

// True when a new node would be placed in a lower-addressed chunk than `node`'s: allocation takes
// the lowest chunk with a free slot, so cloning a node that answers true moves it down, and moving
// every such node empties the higher chunks (Tessera patch twelve; the retained layout tree uses it
// to compact after rows were parked).
bool nodePrefersLowerSlot(const void* node);

// For tests: how many chunks are held and how many nodes are live in them.
struct NodeArenaStats {
  std::size_t chunks = 0;
  std::size_t liveNodes = 0;
  std::size_t hugeChunks = 0;
  // The most nodes live at once since the process started or the last `resetNodeArenaPeak`: the
  // peak of a first layout, which the live count no longer shows once rows are parked.
  std::size_t peakLiveNodes = 0;
};
NodeArenaStats nodeArenaStats();
void resetNodeArenaPeak();

} // namespace facebook::yoga::detail
