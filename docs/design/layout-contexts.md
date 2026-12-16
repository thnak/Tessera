# Layout contexts: the formatting-context layer

Status: slice 2 of [ADR-143](../../decisions/ADR-143-layout-formatting-contexts.md) (issue
[#1851](https://github.com/thnak/Tessera/issues/1851)), built on the long-lived branch
`feature/layout-contexts`. The layer is built and unit-tested; nothing in `LayoutEngine` calls it
yet. The Yoga-backed engine described in [`layout.md`](layout.md) stays the only production path
until slice 7 swaps it. The ADR is the normative source for the decisions; this note records the
interface as it is in code, the rules the code settled, and what each later slice plugs in.

Code: `src/ui/layout/context/`. Tests: `tests/unit/layout_context_*_tests.cpp`, registered in
`src/ui/layout/CMakeLists.txt`.

## 1. Files

| File | Holds |
|---|---|
| `context_types.hpp/.cpp` | `RunMode`, `ContextKind`, `AvailableSpace`, `ContextInput`, `ContextOutput`, `ContextKey`, `make_key` |
| `node_layout_cache.hpp/.cpp` | `NodeLayoutCache`: final slot, two inline measure slots, lazy overflow block |
| `context_counters.hpp` | `ContextCounters`: computed, measured, cache hit per kind, dispatched |
| `layout_node.hpp` | `LayoutNode`, `ResolvedStyle`, `NodeLayout`, `Position`, `Edges` |
| `layout_node_pool.hpp/.cpp` | `LayoutNodePool`: chunked, pointer-stable, lowest-chunk-first |
| `layout_tree.hpp/.cpp` | `LayoutTree`: id table, splice, invalidation, context table, compaction; `InFlowChildren` |
| `dispatcher.hpp/.cpp` | `compute_child_layout`: hidden, cache, context call, store |
| `dispatcher_absolute.cpp` | `resolve_absolute_children`: absolute positioning, once |

Everything is in `namespace tessera::ui::layout::ctx`. The headers are internal (no
`include/tessera/` header is added), and nothing in the namespace is static or global.

## 2. Types

`ContextInput` is `known` (dimensions the parent decided, per axis optional), `parent_size` (the
containing block for percentages, empty when cyclic), `avail` (per axis `Definite`, `MinContent` or
`MaxContent`) and `mode` (`ComputeSize` or `PerformLayout`). `ContextOutput` is the border-box
`size`, the `content_size` (scrollable overflow extent) and an optional `first_baseline` from the top
of the border box. The names differ from the ADR's `LayoutInput`/`LayoutOutput` because the first is
the public scene-side record (ADR-143 section 9, item 1).

### 2.1 Contexts are functions in a table

A context is `ContextOutput (*)(LayoutTree&, LayoutNode&, const ContextInput&)`. The tree owns one
pointer per `ContextKind` (`set_context`), the dispatcher indexes it with the node's one-byte kind
and calls it: no virtual call, no RTTI, no allocation per call, no state in the context. The
abstract `LayoutContext` class of the ADR sketch is the contract those functions implement; making
it a class would add a vtable load per node for nothing, which section 3.1 of the ADR rules out.
A kind without a registered function answers a zero output (the slice-2 tests register doubles for
block and leaf only). Contexts take `LayoutNode&` rather than the ADR's `NodeId`: the node is already
in hand at every call site, and an id would be a hash lookup per node.

`ContextKind` has the seven kinds of the ADR (block, flex, grid, table, grid lanes, leaf, hidden).
Grid lanes has no context before slice 9.

## 3. The dispatcher

`compute_child_layout(tree, node, input)` is the only way any code computes a node. In order:

1. Count the dispatch. A `Hidden` node returns the zero output (section 3.1).
2. Build the key (`make_key`). If the node is **not child-dirty**, look the key up in its cache
   (section 4) and return on a hit.
3. Call the node's context.
4. `PerformLayout`: write the node's layout size, content size and baseline; when the node holds
   absolute descendants and is a containing block (positioned, or the root), place them (section
   5); clear the node's dirty marks; store the result as the final entry.
   `ComputeSize`: store the result as a measure entry, unless the node is child-dirty.

A context lays out only the in-flow children (`LayoutTree::in_flow_children`, which skips absolute
and fixed nodes) and reaches each only through `compute_child_layout`. The parent places a child by
writing `child.layout.position`; the dispatcher writes the size.

### 3.1 Hidden

A hidden node costs one dispatch and one cache-hit count, always (`display: none` has no cache
behavior to speak of). The first `PerformLayout` after it became hidden writes a zero box at the
parent's origin into the node and every descendant and sets `zeroed`; later passes do not walk the
subtree again. Walking also clears each descendant's cache and marks it dirty, because its layout
fields no longer describe the cached result; when the node is shown again the subtree is laid out,
not answered from a stale entry. A new child spliced into a hidden node lands with a default (zero)
layout, and `invalidate` clears `zeroed`. `ComputeSize` of a hidden node is a zero size and walks
nothing.

## 4. The cache

`NodeLayoutCache` is a final slot (the last `PerformLayout`), two inline measure slots and a lazily
allocated block of four more. A leaf or an ordinary container measured with one or two keys never
allocates the block (the budget of Yoga patch 4). Once all six measure slots are taken the oldest
is replaced (round robin from slot 0; a refresh of an existing key does not consume the cursor).
`clear` keeps the block for reuse, `shrink` frees it.

Rules, all covered by `layout_context_cache_tests.cpp`:

- A `PerformLayout` entry answers a `ComputeSize` query with the same key. A `ComputeSize` entry
  never answers a `PerformLayout` query.
- The key is the two known dimensions and the available space of both axes. It is normalized:
  an axis with a known dimension ignores its available space; a non-definite available space holds
  no value. A known zero is a known dimension, not an unknown one.
- Floats are compared exactly. Callers pass finite values; a NaN never matches (so never hits).

### 4.1 What the key leaves out

The ADR's key has no `parent_size`, and the code follows it (as Taffy's does): percentages resolve
against `parent_size`, but a parent that changes the size it resolves them against changes the
child's `known` or `avail` at the same time in every case the contexts of slices 3 to 6 produce, and
a percentage against a cyclic parent is, by definition, not resolved. Slice 3 re-checks this
against the flex corpus; if a case appears where two calls differ only in `parent_size`, it joins the
key (two floats and two flags, 8 bytes per slot).

### 4.2 Dirty integration

`LayoutNode` has `dirty` (own inputs changed, cache cleared, not laid out since) and
`child_dirty` (a descendant is dirty). `LayoutTree::invalidate(node)` clears the node's cache, sets
`dirty`, and marks ancestors `child_dirty` up to the first one already marked. Two rules keep this
correct:

- A **child-dirty node is never answered from its cache** and keeps no measure result, because the
  mark is the only thing telling the next edit to stop climbing at it. The mark is cleared by a full
  layout of the node only (`PerformLayout` reaches every in-flow child, so every dirty descendant is
  laid out and cleared), and that layout also drops the node's stale cache entries before it stores
  its own.
- Ancestors' caches are **not cleared** on the climb. Slice 3's size-stable keep reads them: a dirty
  child whose recomputed size equals its cached size leaves the parent's entry valid. Slice 2 does
  not implement the keep; a dirty path recomputes every node on it and every clean sibling is a hit
  (`layout_context_dispatch_tests.cpp`, "only the edited leaf is computed again").

`set_style(node, kind, style, digest)` does nothing when the node is clean and the digest is the
stored one, and invalidates otherwise. `set_viewport` and `invalidate_all` (a font-size change)
clear every node's cache and mark every node dirty and child-dirty. A hidden node's own marks are
left alone by its ancestors' layouts (it is not laid out), which is harmless: showing it goes through
`set_style`, which invalidates it and re-marks the chain.

`LayoutScheduler`'s subtree signature still decides, before the engine runs, whether a whole result
is reused.

## 5. Absolute positioning

`position: absolute` and `fixed` nodes (the old engine maps both to one Yoga mode, and so does
`Position` here: `Fixed` is handled as `Absolute`) are skipped by `in_flow_children`, so no context
sees them. After a context returns from `PerformLayout`, the dispatcher places the absolute nodes
whose containing block is that node: the **padding box of the nearest positioned ancestor** (the
root's padding box when none is positioned; the viewport equals it at the root today). The node
passes the walk when it is positioned or the root.

To avoid a pass over every descendant, each node keeps `abs_below`: the sum over children of 1 for an
absolute child, 0 for a positioned child, and the child's own count for a static child (a positioned
child resolves its own absolute descendants when it is laid out). `LayoutTree` maintains it in
`splice_children`, `destroy_subtree` and `set_style` by walking up through static ancestors only. A
node with `abs_below == 0` costs nothing, and the walk descends only into static children whose
count is non-zero.

For each absolute child the dispatcher computes, per axis: the known size (the specified size, else
what two insets leave of the containing block, else unknown with a definite available space of what
the insets leave), runs `compute_child_layout` with `PerformLayout`, then positions the margin box:
start inset, else end inset against the end edge, else the **static position**, which slice 2 takes
as the parent's content-box origin. Flex's alignment of an absolute child (the real static position)
is supplied by `FlexContext` in slice 3 through the same place. The position is stored relative to the
child's own parent. Hidden absolute nodes are dispatched (zeroed) and not positioned.

This is the one place absolute layout lives; the grid rule "absolute children are placed as items"
is the ADR's delta D2 and is removed when `GridContext` lands (slice 5). `position: relative`
offsets (`left` and `top` on a relative node) are a paint-time shift in the old engine and are not
touched here.

## 6. Store and pool

`LayoutTree` holds the id table (`create`, `find`), the root, the tree links, the viewport, the
context table and the counters. `splice_children(parent, at, count, insert)` replaces a range of
children in one step: no child is visited; removed subtrees are destroyed; the tail of the child
vector is moved as pointers. A node never changes parent in place (an insert of a node that already
has a parent is ignored), the same rule as the retained tree.

`LayoutNodePool` hands out slots from fixed chunks of 128 (about 130 bytes of header-free storage
per node: there is no per-node header, a node's chunk is found by binary search of the chunk base
addresses). `acquire` always takes the lowest chunk with a free slot. That is the compaction
invariant: `LayoutTree::compact` takes the live nodes of the highest chunk, moves each into a hole
below (the node's links, the id table and the root are patched), releases the old slot, and repeats
until the highest chunk cannot be emptied; emptied chunks are returned. It is the re-based
`layout_retained_compact` scenario (1,500 rows of 14 children, most parked: the survivors spread over
every chunk, then packed into a handful), and it does nothing when the pool is dense. `trim` keeps
at least 1,024 free slots, or a quarter of the live count, and returns whole trailing chunks beyond
that. The policy of when to call them (once per pass, gated on sparseness) is slice 7's, with the
engine.

Size budget (ADR-143 section 5, item 6): `sizeof(LayoutNode)` is asserted by a test to stay under
the sum of today's Yoga node and retained node with its aux block (448 + 64 + 320 bytes); the test
prints the actual numbers. Slices 3 to 6 add the flex, block and grid style fields to
`ResolvedStyle` and must keep the budget (the probe in slice 7 measures lines touched per pass).

## 7. Counters

`ContextCounters` is a plain struct of per-kind arrays (`computed`, `measured`, `cache_hit`) and
`dispatched`, owned by the tree and always on. A clean frame is `dispatched == 1` with one hit and
no computed or measured. Slice 7 publishes them as the perf counters that replace `LayoutYoga*`, and
renames the benchmark budget file; slice 2 adds no public counter and edits no `perf_counters.hpp`.

## 8. What each later slice plugs in

| Slice | Plugs into the layer |
|---|---|
| 3 `FlexContext` | `ResolvedStyle` flex fields; the **size-stable keep** in the dispatcher (a dirty child with an unchanged size stops the climb, using the ancestors' retained caches); the static position of absolute flex children; `order` (child iteration) |
| 4 block, leaf, hidden | `display: contents` looked through inside `in_flow_children` (the same place absolute nodes are skipped); the text-fit fact; the text measurer behind the leaf |
| 5 grid | item sizes through `compute_child_layout`; the absolute rule D2; deleting `GridItemLayouter` |
| 6 table | cells through the dispatcher |
| 7 swap | `LayoutEngine` runs the dispatcher on the tree root; the `ResolvedStyle` derivation from the computed style with style sharing; `layout_subtree` as a scoped run; counters and pool policy; `apply_layout` reads `NodeLayout` |

## 9. Yoga errata we keep

Empty in slice 2. Slice 3 fills this table with every place the corpus records a Yoga result that
differs from CSS and that the flex context therefore reproduces (ADR-143 section 6.2), each with
its corpus case.

| Behavior | Yoga result kept | Corpus case |
|---|---|---|
| (none yet) | | |

## 10. Tests

| Test | Covers |
|---|---|
| `layout_context_cache` | key equality and normalization; layout answers measure; inline and overflow slots; eviction; clear and shrink |
| `layout_context_dispatch` | counters, hits, layout-answers-measure through the dispatcher, dirty integration, viewport change, hidden, absolute against doubles (insets, padding box, static and positioned wrappers) |
| `layout_context_tree` | create/find, splice, in-flow iteration, `abs_below` maintenance, invalidation climb and its stop rule, digest handling |
| `layout_context_pool` | slot reuse and chunk order, trim, compaction with links, the node size budget |

The contexts in these tests are doubles (`tests/unit/layout_context_fakes.hpp`: a leaf and a block
that stacks in-flow children, both counting calls). They prove the layer, not any CSS behavior.
