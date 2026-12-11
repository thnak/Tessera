# Local patches to Yoga

Changes this repository made to Yoga `v3.2.2` (`8e31207cf5d5e6bd9ec06b55a5a5b2d492dde2d9`), in the order they
landed. Identity, license and the rules for adding a row: [UPSTREAM.md](UPSTREAM.md). Decision:
[ADR-096](../../decisions/ADR-096-yoga-maintained-fork.md). In the source every change is marked by a comment that
starts with `Tessera patch` or `Local patch`.

Sixteen patches touch 17 upstream files and add 5 new ones plus the role headers (state on 2026-12-09 against upstream, about +985 and
-67 lines). The numbers 1 to 10 are the ones the Yoga row of `docs/specs/dependencies.md` used before this file
existed; patch 11 was missing from that row.

| # | Patch | Files | Commit | Why, and what it was measured to save |
|---|---|---|---|---|
| 1 | `MaxCachedMeasurements` 8 to 16 | `node/LayoutResults.h` | `5144806a9` | A container with thousands of children that a dirty ancestor re-measures under about ten constraints per frame cycles an 8-slot cache forever and misses every time; at 12k nodes that was about 11.7k extra measurements and 3.6 ms a frame |
| 2 | No pixel-grid rounding walk when the point scale factor is zero | `algorithm/CalculateLayout.cpp` | `5144806a9` | With factor 0 the rounding writes nothing and only recurses, one cache miss per node after every pass. Valid because every node is built from one unrounded config |
| 3 | Cached "no descendant is absolutely positioned" | `algorithm/AbsoluteLayout.cpp`, `node/Node.{h,cpp}` | `1ed4d3c99` | Step 11 of the layout (`layoutAbsoluteDescendants`) cloned and walked every static subtree on every layout to find nothing. Set only on a clean node; `setDirty(true)` clears it |
| 4 | Measurement cache: two entries inline, the rest in a lazy block | `node/LayoutResults.{h,cpp}`, `algorithm/CalculateLayout.cpp` | `e6ccfe37b` | Same behaviour as the 16-slot cache of patch 1, but a leaf or ordinary container never allocates the other 14 slots: a node cost 776 bytes, 336 of them the cache |
| 5 | `descendantTouched`: owners are marked when a node raises `hasNewLayout` | `YGNode.{h,cpp}`, `node/Node.h` | `ad788945a` | Lets the box walk skip every clean subtree (12,000 nodes visited for nothing in a one-text-change frame). New API `YGNodeGetDescendantTouched`, `YGNodeClearDescendantTouched` |
| 6 | `StyleValuePool::getLength` inlines the common inline-integer read | `style/StyleValuePool.h`, `style/StyleLength.h` | `c817c659d` | Thirty call sites read a length; the indexed case stays out of line |
| 7 | Smaller node (416 bytes) | `node/LayoutResults.h`, `node/Node.{h,cpp}`, `algorithm/SizingMode.h` | `c817c659d` | One-byte `LayoutResults` fields share a slot, `SizingMode` is one byte, `lineIndex_` and `contentsChildrenCount_` are 32-bit |
| 8 | `NodeArena`: slab allocation of `yoga::Node` | `node/NodeArena.{h,cpp}` (new), `node/Node.h` | `c817c659d` | A layout pass reads thousands of 416-byte nodes; the heap and 4 KB pages cost a TLB miss per node. Chunks are 64 KB for the first three, then 2 MB aligned with `madvise(MADV_HUGEPAGE)` on Linux, freed when empty. Tested in `tests/unit/yoga_node_arena_tests.cpp` |
| 9 | `Style::resolvedMinDimension` and `resolvedMaxDimension` return early for an undefined limit | `style/Style.h` | `c817c659d` | Adding padding and border to an undefined limit is still undefined, so the edge walk was wasted for the many nodes that set no min or max |
| 10 | `YGNodeSpliceChildren`: replace a child list in one step | `YGNode.{h,cpp}`, `node/Node.h` | `92477a683` | One insert or remove is O(children), so n of them are O(n^2); a 30,000-row list without windowing went from 1089 to 925 ms for a filter and from 1469 to 646 ms for a sort of UI-thread time. Tested in `tests/unit/layout_splice_tests.cpp` |
| 11 | `BacktrackStack` in `LayoutableChildren` | `node/LayoutableChildren.h` | `ced3b651c` | The iterator's `std::forward_list` allocated one node per `display: contents` level on every copy: about 1.7 million mallocs in a 40-frame scroll of a 3000-row list. The first four levels now live inline |
| 12 | `NodeArena` hands out the lowest-addressed chunk with a free slot; `nodePrefersLowerSlot` | `node/NodeArena.{h,cpp}` | this PR | Allocation took the chunk freed last, so live nodes spread over every chunk and none emptied. With the lowest chunk first, the retained layout tree can re-create a node that sits above a lower hole (`layout_retained_compact.cpp`) and the higher chunks empty out and are returned: guibench at 3 000 rows kept 10 huge chunks (21 MB) for 6 658 live nodes, now 2. Tested in `yoga_node_arena_tests.cpp` and `layout_retained_compact_tests.cpp` |
| 13 | The owner's display:contents count follows an in-place display change; the layout iterator and `cleanupContentsNodesRecursively` skip reading each child's display when it is zero | `node/Node.h`, `node/LayoutableChildren.h`, `algorithm/CalculateLayout.cpp`, `YGNodeStyle.cpp` | this PR | The count was adjusted only on insert and remove, so a style rebuilt on an attached child left it stale (and `getLayoutChildCount` wrong). Exact, it lets a parent with none skip one cache line per child on every iteration: a 3 000-row list read 3 000 children's styles several times a pass. Tested in `yoga_contents_count_tests.cpp` |
| 14 | A column whose dirty children are size-stable keeps its last pass and lays out only those children (`algorithm/CleanChildren.{h,cpp}`); `styleChanged` / `childListChanged` dirty reasons; `sawInexactCall` | `algorithm/CleanChildren.{h,cpp}` (new), `algorithm/CalculateLayout.cpp`, `algorithm/AbsoluteLayout.{h,cpp}`, `node/Node.{h,cpp}`, `node/LayoutResults.h`, `YGNode.cpp` | this PR | A dirty parent re-ran the whole flex pass over every child (flex basis, line, free space, position, layout: seven cache lines a child, several passes a frame) because one row below it woke or parked: 3 000 cached rows revisited for 3 changed. Now a no-wrap column (no percentages, no baseline) that is dirty only through children (display:contents children are looked through; a measure pass no longer clears their dirty flag), is called with the arguments of its last pass and whose dirty children are size-stable (no measure function, own style unchanged, never asked for a size that depends on content, no absolute descendant) skips the pass: the dirty children are laid out again under their last constraints and no other child is visited or raises hasNewLayout. Argument and limits: ADR-096, "Patch 14". Tested in `yoga_clean_children_tests.cpp` (visit counts, the cases that must not skip, 60 randomized edit sequences against a layout built from scratch) |
| 15 | `NodeArena` records the peak live count; `resetNodeArenaPeak` | `node/NodeArena.{h,cpp}` | this PR | Measurement only: the first layout of a scene builds every row's nodes and parking frees them, so the live count at rest hides the peak the born-parked pass removes. Read through `yoga_arena_stats().peak_live_nodes`. Tested in `yoga_node_arena_tests.cpp` |
| 16 | The node is split into role types of at most 64 bytes (slice 1), then placed as a 64-byte hot group at the node address plus six cold groups in parallel arrays of the arena block (slice 2); `Style` and `LayoutResults` are views | `node/role/*.h`, `style/role/*.h`, `node/NodeGroups.h` (new), `node/Node.{h,cpp}`, `node/NodeArena.{h,cpp}`, `node/LayoutResults.h` (`LayoutResults.cpp` removed), `style/Style.h`, `YGNodeStyle.cpp`, `algorithm/CalculateLayout.cpp`, `algorithm/CleanChildren.cpp`, `YGNode.cpp` | this PR | Maintainability first, then cache lines: a node was one 416-byte object whose members every pass touched by name. Now 448 bytes in seven aligned lines (group k of a node at node + k x 9 344 in the same 64 KB block, no lookup), `sizeof(Node)` is 64. Measured neutral on guibench (CPU within 1 percent, counters equal). Nodes outside the arena are refused. Role and group tables, address math, measurements: [yoga-node-roles.md](../../docs/design/yoga-node-roles.md). Tested in `yoga_node_roles_tests.cpp`, `yoga_node_groups_tests.cpp`. MSVC builds with iterator debugging (Debug) make `std::vector` 8 bytes larger, so there `kNodeLine` is 128 (a 128-byte hot group, 73 nodes per block); release and non-MSVC layouts are unchanged |

`layout_absolute_cache_tests.cpp` covers patch 3. The retained-layout tests (`layout_retained_tests.cpp`,
`layout_retained_bulk_tests.cpp`, `layout_incremental_tests.cpp`) run through the patched engine.

## Files changed against upstream

Modified (15): `YGNode.cpp`, `YGNode.h`, `YGNodeStyle.cpp`, `algorithm/AbsoluteLayout.cpp`,
`algorithm/AbsoluteLayout.h`, `algorithm/CalculateLayout.cpp`, `algorithm/SizingMode.h`, `node/LayoutResults.cpp`, `node/LayoutResults.h`,
`node/LayoutableChildren.h`, `node/Node.cpp`, `node/Node.h`, `style/Style.h`, `style/StyleLength.h`,
`style/StyleValuePool.h`.
Added (4): `node/NodeArena.cpp`, `node/NodeArena.h`, `algorithm/CleanChildren.cpp`, `algorithm/CleanChildren.h`.

To check this list, clone upstream at the base commit and run `diff -rq <upstream>/yoga third_party/yoga/yoga`.

## Upstream sync log

| Date | Upstream commit | What was taken | Conflicts resolved by hand |
|---|---|---|---|
| none | | | |
