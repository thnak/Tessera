# Layout contexts: the formatting-context layer

Status: slices 7-8 of [ADR-143](../../decisions/ADR-143-layout-formatting-contexts.md) (issue
[#1851](https://github.com/thnak/Tessera/issues/1851)). The flex, leaf, block, grid and table
contexts run against the committed `flex`, `flex_more`, `block_text`, `grid` and `table` parity
snapshots through `ContextEngine`, and `LayoutEngine::layout`, `layout_update` and `layout_subtree`
now call the layer; the old engine and its adapters are deleted (slice 8 removed the vendored fork, its
tests and the oracle from the build). One committed corpus case was re-recorded as owner-decided delta D4
(`contents_in_block_and_grid`, the grid half of a `display: contents` host): the old snapshot
recorded the old engine's box (the host takes a grid cell, its children get zero boxes) and the layer flattens
the host per ADR-136, so that one case now carries the flattened boxes (section 12).
The ADR is the normative source for the decisions; this note records the interface as it is in
code, the rules the code settled, and what each later slice plugs in.

Code: `src/ui/layout/context/`. Tests: `tests/unit/layout_context_*_tests.cpp` (registered in
`src/ui/layout/CMakeLists.txt`) and `tests/layout_parity/layout_context*_tests.cpp`.

## 1. Files

| File | Holds |
|---|---|
| `context_types.hpp/.cpp` | `RunMode`, `ContextKind`, `AvailableSpace`, `ContextInput`, `ContextOutput`, `ContextKey`, `make_key` |
| `node_layout_cache.hpp/.cpp` | `NodeLayoutCache`: final slot, two inline measure slots, lazy overflow block |
| `context_counters.hpp` | `ContextCounters`: computed, measured, cache hit per kind, dispatched |
| `layout_node.hpp` | `LayoutNode`, `NodeLayout`, `Position`, transient calculation fields, leaf text payload |
| `resolved_style.hpp` | `ctx::ResolvedStyle`, the box/flex/align enums, `Edges` |
| `length_types.hpp` | `Length`, shared with the old engine so context headers needed no engine header |
| `style_math.hpp` | umbrella: `style_math_core.hpp` (float, length, physical-edge and dimension arithmetic) + `flex_math.hpp` (flex axis mapping) |
| `style_resolve.hpp/.cpp` | `ComputedStyle` -> `ResolvedStyle`: display kind, flex factors, margins, boxes, insets |
| `style_resolve_edges.cpp` | the edge half: logical-to-physical collapse, declared source values, borders, scrollbar gutter (`style_resolve_internal.hpp`) |
| `style_resolve_table.cpp` | the table half (section 8.3): `TablePart`, the packed table keywords and `border-spacing` |
| `layout_node_pool.hpp/.cpp` | `LayoutNodePool`: chunked, pointer-stable, lowest-chunk-first |
| `layout_tree.hpp/.cpp` | `LayoutTree`: id table, splice/reconcile, invalidation, context and keep tables, compaction; `InFlowChildren` |
| `dispatcher.hpp/.cpp` | `compute_child_layout`: hidden, cache, keep, context call, store, box emission |
| `dispatcher_absolute.cpp` | `resolve_absolute_children`: absolute positioning, once |
| `flex_internal.hpp` | the flex context's internal seam (`style_math` aliases, item lists, entry points) |
| `flex_context.cpp` | the flex entry, child dispatch, item collection, basis, baselines, initial position |
| `flex_layout.cpp` | the main algorithm: line breaking, resolve-flexible-lengths, alignment, absolute static position |
| `flex_lines.cpp` | line construction and cross-size resolution |
| `flex_position.cpp` | the tracing/position pass that emits each item's box |
| `leaf_context.hpp/.cpp` | text and measured leaves through `TextMeasureCache` |
| `block_context.hpp/.cpp` | `compute_block` (the column-flex core; see section 8.1) and its keep rule |
| `grid_context.hpp/.cpp` + `grid_internal.hpp` | `compute_grid` (section 8.2): the entry, run order, item positioning and the grid keep rule |
| `grid_tracks.cpp` | track sizing, `fr` and auto stretch, intrinsic contributions, item measurement |
| `grid_placement.cpp` | named lines, areas, placement, `repeat(auto-fill/auto-fit, ...)` |
| `table_context.hpp/.cpp` | `compute_table` (section 8.3): the container content box, measure rules and registration |
| `table_internal.hpp` | the table model (cells, rows, groups, captions, columns, structural `col`s) and its run order |
| `table_model.cpp` | structure classification, anonymous boxes, header/footer reordering, `colspan`/`rowspan` placement |
| `table_columns.cpp` | column sizing: min/max contributions, spanning distribution, auto and fixed layout |
| `table_layout.cpp` | row sizing, baselines and the caption heights |
| `table_position.cpp` | the row/caption stack, placement of direct boxes and cells, engine-to-parent conversion |
| `style_fill.hpp/.cpp` | `ParentFill`: the block-fill and flex-column containment rules the old adapter wrote onto a child's old engine node |
| `context_engine.hpp/.cpp` | `ContextEngine`: public `LayoutInput`/`LayoutResult` bridge, root page rules, box collection |
| `context_engine_internal.hpp` + `context_engine_sync.cpp` | retained `LayoutInput` -> `LayoutTree` sync (`reconcile_children`, digest-based style application) |

Everything is in `namespace tessera::ui::layout::ctx` (flex internals in `ctx::flex_detail`,
style arithmetic in `ctx::style_math`). The headers are internal (no `include/tessera/` header is
added), and nothing in the namespace is static or global.

## 2. Types

`ContextInput` is `known` (dimensions the parent decided, per axis optional), `parent_size` (the
containing block for percentages, empty when cyclic), `avail` (per axis `Definite`, `MinContent` or
`MaxContent`) and `mode` (`ComputeSize` or `PerformLayout`). It has value equality. `ContextOutput`
is the border-box `size`, the `content_size` (scrollable overflow extent) and an optional
`first_baseline` from the top of the border box. The names differ from the ADR's
`LayoutInput`/`LayoutOutput` because the first is the public scene-side record (ADR-143 section 9,
item 1).

`ResolvedStyle` is the layout-only projection of a computed style (section 6): the position and
direction, the flex container and item properties, overflow/box-sizing, the size limits, the six
edge groups (margin/padding/border/insets with logical inline edges already collapsed) and the
`contents`, containment and `field-sizing` flags. `Length` moved to `length_types.hpp` so this
header and the context headers do not pull in the old engine's header.

### 2.1 Contexts are functions in a table

A context is `ContextOutput (*)(LayoutTree&, LayoutNode&, const ContextInput&)`. The tree owns one
pointer per `ContextKind` (`set_context`), the dispatcher indexes it with the node's one-byte kind
and calls it: no virtual call, no RTTI, no allocation per call, no state in the context. The
abstract `LayoutContext` class of the ADR sketch is the contract those functions implement; making
it a class would add a vtable load per node for nothing, which section 3.1 of the ADR rules out.
A kind without a registered function answers a zero output. Slices 3 to 9 register `Flex`, `Leaf`,
`Block`, `Grid`, `GridLanes` and `Table` (a hidden node is handled by the dispatcher before any
context runs). `ContextEngine::reset_tree` is the one place that registers them, so the swap in
slice 7 reuses it.

### 2.2 The keep table

Alongside the context table the tree holds one `KeepFn` per kind: `bool (*)(const LayoutNode&)`.
It answers "may this child-dirty node keep its last layout and only re-lay out its dirty
descendants" (the size-stable keep, ADR-143 sections 3.4 and 6.1). Null means never keep. The flex
context supplies `flex_detail::can_keep_clean_children`; slice 4 registers the same rule for
`Block`, and slice 5 registers `can_keep_grid_children` (accepted when every explicit and automatic
track is fixed, percentage or `fr`, so the track sizes never read an item's content). The
dispatcher's dirty-child walk accepts `Flex`, `Block` and `Grid` children. The table context has no
keep rule yet: every column width and row height can depend on content, so a child-dirty table is
recomputed; a size-stable rule for `table-layout: fixed` is slice 7's to add with the engine.

## 3. The dispatcher

`compute_child_layout(tree, node, input)` is the only way any code computes a node. In order:

1. Count the dispatch. A `Hidden` node returns the zero output (section 3.1).
2. Build the key (`make_key`). If the node is **not child-dirty**, look the key up in its cache
   (section 4) and return on a hit.
3. If the node is child-dirty and its kind's keep function accepts it, reuse `last_layout_input`:
   keep the published size, re-lay out only the dirty descendants, and clear the marks. Otherwise
   call the node's context.
4. `PerformLayout`: write the node's layout size, content size, baseline and content insets; when
   the node holds absolute descendants and is a containing block (positioned, or the root), place
   them (section 5); clear the node's dirty marks; store the result as the final entry.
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
allocated block of fourteen more: sixteen measure slots, the count the old vendored engine kept
(`NodeMeasureOverflow::MaxCachedMeasurements`). A leaf or an ordinary container measured with one
or two keys never allocates the block (the budget of the old engine's patch 4). The larger block is not spare
capacity: a clean wide container is probed with nine constraints in one pass while an ancestor is
laid out, and six slots evicted them in rotation and re-ran it every frame (section 13.1). Once all
sixteen are taken the oldest is replaced (round robin from slot 0; a matching key does not consume
the cursor). `clear` keeps the block for reuse, `shrink` frees it.

Rules, all covered by `layout_context_cache_tests.cpp`:

- A `PerformLayout` entry answers a `ComputeSize` query with the same key. A `ComputeSize` entry
  never answers a `PerformLayout` query.
- The **leaf** context is the one exception, and it does not go through `lookup`: a leaf's output is
  purely its measured size, so `lookup_compatible_measure` applies the old engine's measure-func rule
  (`canUseCachedMeasurement`) to the final layout slot and the measure slots. An equal or looser
  stored measurement answers a tighter query (an exact width equal to the stored result, a
  max-content result that still fits a fit-content constraint, or a stricter fit-content still
  containing the result). Slice 4 added it because the committed corpus pins the effect
  (section 12); containers keep the strict rule, since a measure pass placed no children.
- The key is the two known dimensions and the available space of both axes. It is normalized:
  an axis with a known dimension ignores its available space; a non-definite available space holds
  no value. A known zero is a known dimension, not an unknown one.
- Floats are compared exactly. Callers pass finite values; a NaN never matches (so never hits).

### 4.1 What the key leaves out

The ADR's key has no `parent_size`, and the code follows it (as Taffy's does): percentages resolve
against `parent_size`, but a parent that changes the size it resolves them against changes the
child's `known` or `avail` at the same time in every case the contexts produce, and a percentage
against a cyclic parent is, by definition, not resolved. Slice 3 re-checked this against the flex
corpus; no case calls the same key with two different `parent_size` values.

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
- Ancestors' caches are **not cleared** on the climb. The size-stable keep reads them: a dirty child
  whose recomputed size equals its cached size leaves the parent's entry valid. The keep is
  classified per kind (section 2.2) and, like the old engine's `layoutNodeInternal`, only applies after a
  full layout has recorded `last_layout_input`.

`set_style(node, kind, style, digest)` does nothing when the node is clean and the digest is the
stored one, and invalidates otherwise. `assign_style` applies the style unconditionally and records
`style_changed`, because the retained sync compares values itself (a viewport change can alter a
resolved length without moving the input digest). `set_viewport` and `invalidate_all` (a font-size
change) clear every node's cache and mark every node dirty and child-dirty. A hidden node's own
marks are left alone by its ancestors' layouts (it is not laid out), which is harmless: showing it
goes through `set_style`, which invalidates it and re-marks the chain.

`LayoutScheduler`'s subtree signature still decides, before the engine runs, whether a whole result
is reused.

## 5. Absolute positioning

`position: absolute` and `fixed` nodes (the old engine mapped both to one mode, and so does
`Position` here: `Fixed` is handled as `Absolute`) are skipped by `in_flow_children`, so no context
sees them. After a context returns from `PerformLayout`, the dispatcher places the absolute nodes
whose containing block is that node: the **padding box of the nearest positioned ancestor** (the
root's padding box when none is positioned; the viewport equals it at the root today). The node
passes the walk when it is positioned or the root.

To avoid a pass over every descendant, each node keeps `abs_below`: the sum over children of 1 for
an absolute child, 0 for a positioned child, and the child's own count for a static child (a positioned
child resolves its own absolute descendants when it is laid out). `LayoutTree` maintains it in
`splice_children`, `reconcile_children`, `destroy_subtree` and `set_style` by walking up through
static ancestors only. A node with `abs_below == 0` costs nothing, and the walk descends only into
static children whose count is non-zero.

For each absolute child the dispatcher computes, per axis: the known size (the specified size, else
what two insets leave of the containing block, else unknown with a definite available space of what
the insets leave). As the old engine's `layoutAbsoluteChild` does, a child missing a definite dimension is
measured once and then laid out, so an auto-sized absolute child costs two dispatches; a
fixed-size one costs one. It then positions the margin box: start inset, else end inset against the
end edge, else the **static position**. The flex context supplies the static position of an
absolute child of a flex container (the position of a zero-sized item at the container's content
origin, after alignment), matching the old engine. The position is stored relative to the child's own
parent. Hidden absolute nodes are dispatched (zeroed) and not positioned.

This is the one place absolute layout lives. Slice 5 removed the old grid rule ("absolute children
are placed as items"): `compute_grid` skips out-of-flow children, so they no longer occupy a cell
and this walk positions them against the grid's padding box (ADR-143 delta D2). `position: relative`
offsets (`left` and `top` on a relative node) are applied by the flex position pass (a paint-time
shift in the old engine) and are not touched here for non-flex kinds.

## 6. Style resolution

`resolve_style(computed, element_viewport, inherited)` maps a `ComputedStyle` onto `ResolvedStyle`
the way `layout_style.cpp` maps it onto an old engine node, so the contexts reproduce the old engine's
boxes byte for byte:

- `resolve_display` picks the kind: `none` hidden, `contents` contents, `grid`/`inline-grid` grid,
  `table`/`inline-table` table, the block-ish values block, everything else flex (the old adapter's
  default).
- Flex container and item properties use the typed readers (`effective_typed`, `read_keyword`,
  `number_property`) and mirror the old engine's defaults: `flex-shrink` initial 1 from the registry, a root
  node never flexes, `flex-basis` defaults to auto.
- Grid alignment: `justify-items` and `justify-self` (no flex equivalent) and grid's
  `justify-content`, whose `normal` initial value is `stretch` rather than `flex-start`, become
  `ResolvedStyle::justify_items`, `justify_self` and `grid_justify_content`; `align-items`,
  `align-self` and `align-content` reuse the flex fields, since their grid values map identically.
  The templates, areas, auto-flow and each item's `grid-column`/`grid-row` stay text in the computed
  style: the sync points `LayoutNode::grid` at the style module's cached `GridParsedStyle` for the
  duration of the pass (section 8.2). The layout digest already covers those declarations, so a
  template edit invalidates the node even when every resolved field compares equal.
- Table parts: `resolve_display` alone cannot tell `table-row` from `table-row-group` (both are
  flex/block kinds), so `resolve_table_flags` classifies the `display` into `TablePart` and packs
  `border-collapse`, `table-layout`, `caption-side` and a cell's `vertical-align: baseline` into one
  byte. The retained sync stores both on `LayoutNode` (with the authored spans) and invalidates
  when either changes, because they are not `ResolvedStyle` fields. They fit the record's existing
  tail padding, so `sizeof(LayoutNode)` stays at its 832-byte budget. `border-spacing` has no
  layout style field either: the resolver writes its two axis lengths into the table's `row-gap` /
  `column-gap` slots, which a table (having no gap properties) never reads.
- Margins, padding, borders and insets are written physical plus logical inline-start/end by the
  mapping and collapsed here against `direction`, exactly as the old engine's `Style` resolves them. Padding
  takes no `auto`; a `scrollbar-gutter: stable` scroll container adds the overlay gutter to the
  inline-end padding.
- Size containment (issue #700) zeroes an auto axis of a content-box query container; aspect ratio
  applies only while one axis is auto; `field-sizing: content` marks a measured leaf.
- Parent fill (`style_fill.cpp`, slice 4): after a node's style is resolved, the rule its parent
  imposes is applied to it. A `display: block` parent makes a child with `width: auto` and an auto
  side margin fill the container with the rest going to the auto margins (`width: 100%` plus the
  cap and box-sizing adjustment of `apply_block_auto_margin_fill`), sets the child's `flex-shrink`
  to 0 so a short container overflows rather than squeezes it, undoes size containment's zero
  width, and turns the internal `-tessera-inline` align-self marker into `flex-start`. A stretching
  column flex container undoes the containment zero only (`issue #1028`). The rules are classified
  from the parent's own display kind and resolved style, matching `parent_fill_of`.
- `display: contents` forwarding (ADR-136, `layout_block_fill.cpp`): `forward_contents` carries the
  effective flex factors and the six margin edges of a contents chain to the first real box, and
  `resolve_style` fills only what the node does not declare itself.

The element viewport carries the node's `font-size` and nearest container units, so `em`/`rem` and
`cq*` lengths resolve against the same references as the old path.

## 7. Store and pool

`LayoutTree` holds the id table (`create`, `find`), the root, the tree links, the viewport, the
context/keep tables, the text cache and the counters. `splice_children(parent, at, count, insert)`
replaces a range of children in one step: no child is visited; removed subtrees are destroyed; the
tail of the child vector is moved as pointers. `reconcile_children(parent, desired)` makes the list
equal `desired` while keeping the surviving nodes' identity; nodes leaving are destroyed, and a node
arriving from another parent is rejected (the same rule as the retained tree; the caller's fallback
is a move).

`LayoutNodePool` hands out slots from fixed chunks of 128 (there is no per-node header: a node's
chunk is found by binary search of the chunk base addresses; `sizeof(LayoutNode)` is 360 bytes on
MSVC x64). `acquire` always takes the lowest chunk with a free slot. That is the compaction
invariant: `LayoutTree::compact` takes the live nodes of the highest chunk, moves each into a hole
below (the node's links, the id table and the root are patched), releases the old slot, and repeats
until the highest chunk cannot be emptied; emptied chunks are returned. Lists naming moved nodes are
then repointed, each walked once. It is the re-based `layout_retained_compact` scenario (1,500 rows
of 14 children, most parked: the survivors spread over every chunk, then packed into a handful), and
it does nothing when the pool is dense. `trim` keeps at least 1,024 free slots, or a quarter of the
live count, and returns whole trailing chunks beyond that. The policy of when to call them (once per
pass, gated on sparseness) is slice 7's, with the engine.

Size budget (ADR-143 section 5, item 6): `sizeof(LayoutNode)` is asserted by a test to stay under
the sum of today's old engine node and retained node with its aux block (448 + 64 + 320 bytes); the test
prints the actual numbers. Slice 3 adds the flex style fields, the transient calculation fields and
the leaf text payload; the budget test still passes. Slices 4 to 7 must keep it (the probe in slice
7 measures lines touched per pass). Slice 6 packs the table part, flags and spans into the record's
existing tail padding, leaving the size at 832 bytes. Slice 7's incremental box walk adds no field:
its "this node or a descendant needs its box checked" bit lives in `table_flags` bit 6 (bits 4-5 are
the text-fit fact, the low nibble the table keywords) and it keeps no per-node box offset - it walks
the emission order with a running index and skips a clean subtree by its recorded box count, so the
record stays at 832 bytes.

## 8. The flex context

`flex_detail::compute_flex` is a native port of the old engine's flexbox steps, not a new algorithm: the
boxes must match the committed snapshots, so the arithmetic (undefined-as-NaN, min/max skipping an
undefined side, content-box padding+border, the LTR margin sum) follows the vendored fork.

- `collect_items` flattens `display: contents` children into the container's item list (section 6)
  and stably sorts by `order` without allocating.
- `flex_layout.cpp` runs the main algorithm: line breaking under `flex-wrap`, `resolveFlexibleLength`
  (grow/shrink with `min`/`max` clamping), `justify_content` distribution, `align_items` /
  `align_self` / `align_content` (including baseline), and the static position of absolute children.
- `flex_lines.cpp` builds the lines and resolves their cross size.
- `flex_position.cpp` walks the result and writes each item's box: the main and cross offsets,
  relative `left`/`top` shifts, and the published `pos_*` fields the dispatcher turns into
  `layout.position`, content size and baseline.
- `can_keep_clean_children` answers the keep question for a child-dirty flex node: a clean flex
  container whose dirty child's recomputed size is unchanged reuses its cached line layout.

### 8.1 The block context

`compute_block` represents today's `display: block`, which the old adapter made a column flex
container, so it delegates to `flex_detail::compute_flex`: the style is already resolved with
`flex-direction: column`, and everything that makes block differ from a plain column flex lives in
the parent-fill rules (`style_fill.cpp`, section 6) exactly where the old adapter wrote it onto the
child's old engine node. The delegation has an explicit entry so a native block algorithm can replace it
without touching the dispatch table.

- Block children stack vertically, fill the inline axis (stretch, plus the auto-margin `width: 100%`
  rule), and keep the container's `align-items`/`justify-content` values, as the old adapter did.
- `flex-shrink: 0` on every block child: a fixed-height block container overflows instead of
  squeezing its children (`block_child_does_not_shrink`, corpus `block_*`).
- Margins do not collapse; the corpus `block_margins_do_not_collapse` pins that (the old engine had
  no collapsing step and this slice keeps it).
- `display: contents` hosts are looked through by the flex core's `collect_layout_items`, so a
  non-flex (block) parent flattens them too: the host has a zero box and its children join the
  block stack in place, nested hosts included (`block_contents_flattens` and
  `block_nested_contents_and_flex` in the corpus).

### 8.2 The grid context

`compute_grid` is a port of the old-engine subset (`grid_*.cpp`; [`grid-v1.md`](../specs/grid-v1.md))
onto the dispatcher, not a new algorithm. Track parsing and the value grammar stay in the style
module; the context reads `node.grid` and reuses `style::expand_auto_repeat`.

- The container's content box follows `measure_grid_box`: an exact (stretch-fit) axis uses the
  available inner size and sizes tracks against it; a fit-content axis sizes tracks to their content
  and clamps the result; max-content sizes to content. The border box then applies padding, border
  and min/max (`bound_axis`), except that an exact axis keeps the available size, as the old engine's
  `measureNodeWithMeasureFunc` does.
- Item sizing goes through `compute_child_layout`. Each item is dispatched with the old engine's
  root constraints: a definite style size becomes `known`, otherwise a definite area size becomes
  `known` (stretch), otherwise max-content. A negative area dimension leaves it unconstrained. This
  is what makes delta D1 real: a nested grid contributes its own intrinsic size through its own
  context instead of a measured-leaf content size. The parity corpus' `nested_grid_content_track_D1`
  happens to agree between the two rules (both 80px), which is why it passes unchanged.
- The measurement passes stay: max-content on both axes for the contributions, a zero-width
  perform-layout for a container's min-content reach (walking the item's laid-out descendants), and
  a re-measure of auto items' heights at their resolved column width. The placement pass then lays
  every item out at its area (one `PerformLayout` per item) and writes its border-box position.
  Track sizing, `fr` distribution, auto-track stretch, gaps, `repeat(auto-fill/auto-fit, ...)`,
  spans, named lines, areas, `grid-auto-flow: row/column dense` and content alignment are the same
  arithmetic as `grid_tracks.cpp`/`grid_placement.cpp`, kept in single-precision float.
- Out-of-flow children are skipped (delta D2): they are not items, and the dispatcher positions them
  against the grid's padding box. `display: contents` hosts are flattened into the item list in
  place. Hidden children are zeroed by a dispatch but are not items.
- `can_keep_grid_children` accepts a child-dirty grid when every explicit and automatic track is
  fixed, percentage or `fr`, there is no auto-repeat, and `grid-auto-columns`/`grid-auto-rows` are
  both declared: track sizes then depend only on the container for any implicit track placement can
  create, so a size-stable child cannot move them. A content-sized track, an auto-repeat, or a
  missing `grid-auto-*` list (whose implicit tracks would be `auto`) refuses the keep.

### 8.3 The table context

`compute_table` is a port of the old-engine table engine (`src/ui/layout/table_*.cpp`,
[`table-layout.md`](table-layout.md)) onto the dispatcher, not a new algorithm. `anonymous_table.*`
stays a pre-pass: `wrap_stray_table_parts` inserts the anonymous tables into the input before any
layout path sees it, exactly as for the old engine.

- The container content box follows `measure_grid_box`: an exact (stretch-fit) axis uses the
  available inner size, a fit-content axis clamps the track content, and max-content sizes to
  content. An authored point height is the table box's (`table_declared_content_height`'s rules,
  after box-sizing, padding and border) and the captions come on top of it; an authored percentage
  height under an exact constraint is the wrapper's.
- `TablePart` (from `record_table_flags`) builds the model: captions, column groups and columns,
  row groups, loose rows sharing an anonymous group, and "anything else" as an anonymous cell.
  The first header group is placed before every body and the first footer group after, wherever it
  sits in the source. `display: contents` hosts are looked through, so their children join the
  table's box tree in place.
- Every cell is laid out through `compute_child_layout` with the old engine layouter's `fill` rule: an
  available dimension is the exact border box, and an authored point size on the other axis is read
  as border-box (the old engine set `box-sizing: border-box`). The max-content and min-content
  contributions (a text leaf at zero width, a container by its descendants' reach) and the final
  slot placement are all dispatches, so a nested table contributes its real intrinsic size
  (delta D1) and its boxes come from the cache. Captions are dispatched the same way.
- Row baselines are the old engine's: a cell whose `vertical-align` is `baseline` reports the first
  text leaf's measured baseline, and the row's cells shift down to share the lowest one. The text
  cache is the one the leaf context uses.
- Groups, rows and structural `col`/`colgroup` boxes are written directly: they hold no content of
  their own, and their positions are the slots the model computed. Their positions are converted
  from engine content coordinates to the node's real parent, so a row inside a group or a cell
  inside an anonymous row still lands at the same absolute place. Outside the collapse model a
  structural column is a zero box at the content origin; inside it, the column's box is the border
  line.
- Out-of-flow children are skipped (delta D2): they are not table parts, and the dispatcher
  positions them against their containing block.
- The table context has no cache de-duplication beyond the dispatcher's per-node cache (it reads
  the container's resolved style and the packed part/flags; the grid-style parsed record is not
  used), and no size-stable keep (section 2.2).

Two box-walk details are slice 7's, not behavior changes: the old engine emitted all rows before
all cells and emitted the table node's box shrunk by its captions (`shrink_to_table_box`), while the
context layer publishes boxes in pre-order and reports the wrapper size on the table node. The
committed `table` snapshot is therefore compared by node id (all 24 cases, 184 boxes) rather than
in emission order, and the table node's own box is excluded for the three caption cases; every
caption, row, cell, group and structural box matches. Where the swap publishes boxes it must keep
the wrapper-box rule of [`table-layout.md`](table-layout.md) section 5.

### 8.4 The grid lanes context

`compute_grid_lanes` (ADR-143 section 7; [`grid-lanes-v1.md`](../specs/grid-lanes-v1.md)) is the
fourth context and needs no new mechanism. The lane axis is `grid-template-columns`, sized by the
same `size_axis` with item contributions off, so `repeat(auto-fill/auto-fit, ...)` and `column-gap`
come from the grid code. Items are sorted by `order` then source order, each measured once through
`compute_child_layout` with a known width equal to its lane, and placed in the shortest lane (ties:
earliest); the block size is the tallest lane end, with no row axis and no settle loop. Absolute
children stay out of flow through the dispatcher. Spanning above one lane, subgrid and dense packing
are out of scope; an auto-fit collapse re-sizes the lane axis once.

## 9. The leaf context

`compute_leaf` reproduces `measureNodeWithMeasureFunc`: a text leaf or a `field-sizing: content`
element is measured through `TextMeasureCache` (the bounded cache the layout engine already uses)
with the same three modes as the old engine's measure callback, chosen from `known`/`avail`:
`StretchFit` (both axes known: no measurement), `FitContent` (a definite available axis) and
`MaxContent`. It applies box-sizing, padding/border and the min/max bounds with `style_math`, so a
text box is byte-identical to the old engine's. The `LayoutNode` leaf payload (`text`, `text_style`,
runs, wrap, indent) is filled by the retained sync. Before measuring, `lookup_compatible_measure`
applies the old engine's measure-func cache rule (section 4): a looser or equal earlier measurement answers
this call, which is what keeps a text box byte-identical where measuring again at exactly the width
the previous measurement returned would wrap one line further.

## 10. The engine and its sync

`ContextEngine` is the bridge the parity harness (and slice 7) uses:

- `layout(root, viewport)` builds a fresh tree and lays out the root; `layout_update(result, root,
  viewport)` reuses the tree and syncs the input by id; `layout_subtree(root, id, viewport)` lays a
  subtree out in isolation.
- `sync_input` walks the public `LayoutInput` tree, creating or finding nodes by id, resolving each
  node's style, applying it with `assign_style` when anything changed (the digest covers the typed
  style and container units), reconciling child lists with `reconcile_children`, and filling the
  leaf payload. A duplicate id or a node arriving from another parent sets `failed`; the engine then
  resets the tree and syncs once from scratch.
- `sync_and_lay_out` reproduces the old engine's root page rules (`layout_cold`): the width
  available-space rules, the undefined root height, the auto-margin centering offset, then lays the
  root out and collects the boxes. `collect_boxes` emits the `LayoutResult` in `order`, adds the
  content insets, and computes the `TextFit` fact with the same cache.

The layer is deterministic: no wall clock, no random ids, no system fonts (the parity harness uses
the fixture font or the stub measurer).

## 11. What each later slice plugs in

| Slice | Plugs into the layer |
|---|---|
| 3 (done) | `FlexContext`, `LeafContext`, `ResolvedStyle` + `resolve_style`, `ContextEngine` and the retained sync; the keep table and the size-stable keep; the static position of absolute flex children; `order` and `display: contents` flattening |
| 4 (done) | `BlockContext` (today's column-flex-with-block-fill), the parent-fill rules in the sync (`style_fill.cpp`), `display: contents` flattened by a non-flex parent, the block keep rule, and the leaf measure-cache compatibility the text corpus pins; `Hidden` was already handled by the dispatcher |
| 5 (done) | `GridContext` (section 8.2): item sizes through `compute_child_layout`, the grid keep rule, and the absolute rule D2 (out of flow, skipped by the item list). `GridItemLayouter` stayed for the old engine until the swap deleted that path |
| 6 (done) | `TableContext` (section 8.3): `table_*.cpp` ported onto the dispatcher, cells and captions through `compute_child_layout` with the old fill rule, the structure/`colspan`/`rowspan`/border arithmetic kept, and `anonymous_table` still a pre-pass. `TableEngine` and `GridItemLayouter` stayed for the old engine until the swap |
| 7 (done) | `LayoutEngine` runs the dispatcher on the tree root; the old engine adapters (`layout_cold`, `layout_measure`, the retained tree, the old engine grid and table engines) are deleted and `layout_subtree` is a scoped run; counters and pool policy; `apply_layout` reads `NodeLayout`; the table wrapper box's emission rule (section 12); the incremental result splices boxes across an insert, a remove or a reorder |
| 8 (done) | The vendored fork, its oracle target, the old-engine internals tests and the probe that linked them are removed from the build; `layout.md` describes this layer; the dependency and notice entries and the ADR-096 supersession are recorded |
| 9 (done) | `GridLanesContext` (section 8.4): `display: grid-lanes` as its own value and kind, the lane axis shared with `GridContext`'s track sizing, one measure per item, shortest-lane placement, the `grid_lanes` corpus group and snapshot |

## 12. Old-engine errata we keep

The contexts reproduce the old engine's boxes byte for byte, so a behavior the corpus pins is kept
rather than "corrected": `margin_for_axis` sums left+right (or top+bottom) without a direction
flip. Slice 4 added one errata: the measure cache answers an exact-width call with a measurement
made at a looser width, and measuring the same text again at exactly a returned width can wrap one
line further (the fit test and width update associate the gap differently, a one-ulp boundary). The
leaf context reproduces `canUseCachedMeasurement` (section 4); the wrap arithmetic is unchanged
because `text_letter_and_word_spacing_font` and `text_max_width_wraps_font` pin opposite sides of
that boundary.

| Behavior | the old engine result kept | Corpus case |
|---|---|---|
| A measure at an exact width equal to the last measured width reuses that measurement, so "spaced word gaps" at `word-spacing: 6px` stays one line | one line | `text_letter_and_word_spacing_font` |
| The text-fit fact re-measures at the box width and can report an overflow the layout's own wrap did not produce | `fit=O` on a box whose lines fit it by the layout measurement | `text_max_width_wraps_font` |

Slice 5 keeps no grid errata: `nested_grid_content_track_D1` passes unchanged (both rules give the
nested grid 80px). Delta D2 changes one corpus box: `absolute_child_D2` records the old cell
occupation, while the grid context makes the child out of flow and lets the next item take its
cell. The parity gate excludes it (`--skip absolute_child_D2`) until the owner approves D2;
`layout_context_grid` asserts the new rule meanwhile.

Slice 6 keeps no table errata either: the fill rule (an available axis is the exact border box and
an authored point size on the other axis is border-box), the collapsed-border overlap arithmetic
and the row baseline distribution all reproduce the recorded boxes. The box-emission order and the
caption wrapper box are slice 7's; the swap keeps them as
[`table-layout.md`](table-layout.md) section 5 mandates: the table node's `LayoutBox` is shrunk by
the caption heights (top captions move the box down, both caption heights come out of it) and the
box walk is the old order (a table's captions, groups, rows, cells and structural columns, in that
order). The `table` snapshot therefore passes in emission order with the table node's own box
included, and no snapshot changed.

Slice 7 records the owner's D4: `contents_in_block_and_grid` nests a `display: contents` host in a
grid. The old snapshot kept the host's 200x60 cell and gave the children zero boxes; the layer
flattens the host (section 8.2, ADR-136), so the host is zero and the children are the 200x60
cells. Only that case was re-recorded; every other case is byte-equal and D2 stays excluded.

The `born_parked` failure was independent of the swap: `overflow-anchor` (#1861) and
`Dormancy::anchor_woken` both compensated one wake. `anchor_woken` now skips a scroller whose
`overflow-anchor` is `auto`, which the layout apply has already anchored.

## 13. Counters

`ContextCounters` is a plain struct of per-kind arrays (`computed`, `measured`, `cache_hit`) and
`dispatched`, owned by the tree and always on. A clean frame is `dispatched == 1` with one hit and
no computed or measured. Slice 7 flushes them once per pass into the renamed perf counters (before
-> after):

| Before | After | Counts |
|---|---|---|
| old laid counter | `LayoutComputed` | a context call in `PerformLayout` mode (the node was laid out) |
| old measured counter | `LayoutMeasured` | a context call in `ComputeSize` mode (the node was measured) |
| old cached-layout counter | `LayoutCacheHit` | a dispatcher answer taken from the node's cache instead of a context call |
| old cached-measure counter | `LayoutDispatched` | a `compute_child_layout` call (one per node visited, cache hit or not) |

The four old-engine counters, the old counter header and the network of event callbacks are gone;
no slice before this adds a public counter or edits
`perf_counters.hpp`. The parity baseline columns are renamed in the same change:
`visits <name> computed measured cache_hit dispatched dirtied` and `ledger <name> layout_node_bytes
832` (the node plus its links stays inside the 448+64+320 budget of ADR-143 section 5, item 6).
The old engine arena ledger had 448 bytes per node; the new ledger records `sizeof(ctx::LayoutNode)`
(832), which is the budget's ceiling, not a regression against it.

### 13.1 The incremental pass (2026-12-20)

The swap first measured slower than the slice-1 baseline on this machine (Linux, clang `ci-clang`
Release, 12 000 nodes, 7 runs after 2 warm-ups); each cause below was fixed and the benchmark
re-measured. The after column is the median of two full invocations.

| Metric (ms) | `origin/main` 794722935 | swap before | swap after |
|---|---|---|---|
| first style + layout | 64.20 | 113.10 | **58.1-59.4** |
| layout + paint, one text | 1.11 | 4.37 | **0.97-1.05** |
| layout + paint, one size | 0.63 | 3.66 | **0.44-0.49** |
| layout engine phase, one text | 0.30 | 3.55 | **0.09** |

1. **The measure cache kept six slots; the old engine kept sixteen.** A clean wide container is probed with
   nine constraints in one pass while an ancestor is laid out. The benchmark's `records` container
   (2 338 rows) was re-run every frame: the one-text frame issued 11 729 `ComputeSize` dispatches
   (11 722 hits) because the six-slot block evicted its keys in rotation. `NodeLayoutCache` now
   keeps the old engine's sixteen (`kOverflowMeasureSlots = 14`); all nine probes hit, and
   `layout_context_dispatch` asserts they do not evict each other. Lever 1 is realized in the
   dispatcher's cache, where the retained measurements live, not in a second basis cache.
2. **The cold sync resolved a style per node, not per distinct digest.** `sync_input` was 112 ms,
   `resolve_style` 83 ms. The projection is a pure function of `style_digest_for`'s digest (which
   already gates the clean-skip), so `ContextEngine` memoizes it by digest for one pass; 12 000
   nodes sharing a few dozen styles dropped the sync to 23 ms and the resolves to 1.3 ms. The memo
   is cleared per pass and reuses its buckets, so an every-frame style edit cannot grow it.
3. **The box walk rebuilt all 12 000 boxes every pass.** `patch_boxes`
   (`context_engine_boxes.cpp`) rewrites the box of every node the pass laid out (`box_dirty`, set
   by the dispatcher and by `invalidate`) and leaves a clean subtree whose absolute bounds did not
   move as the previous pass emitted it. A running pre-order index and the recorded box count skip
   a clean subtree, so no per-node offset is added (832 bytes). A structural change, a text-cache
   generation change, or a laid-out table falls back to `collect_boxes`; a failed patch marks the
   result `changed_all`, so a partly rewritten list is never an incremental base. The one-text box
   phase fell from 0.55-0.9 ms to 0.04-0.09 ms; `layout_context_block` pins one-box listing,
   the zero-work steady frame, and equality with a from-scratch layout.

The parity corpus is unchanged (`--skip absolute_child_D2`: 184 cases, 60 edit sequences, 0
problems, D4 included), `layout_retained` still matches a from-scratch layout on all 400 frames,
and the node ledger prints 832 bytes.

## 14. Tests

| Test | Covers |
|---|---|
| `layout_context_cache` | key equality and normalization; layout answers measure; inline and overflow slots; eviction; clear and shrink; the leaf measure-cache compatibility rule |
| `layout_context_dispatch` | counters, hits, layout-answers-measure through the dispatcher, dirty integration, viewport change, hidden, absolute against doubles (insets, padding box, static and positioned wrappers), and nine measure constraints on a clean wide node answered without re-running it (section 13.1) |
| `layout_context_tree` | create/find, splice/reconcile, in-flow iteration, `abs_below` maintenance, invalidation climb and its stop rule, digest handling |
| `layout_context_pool` | slot reuse and chunk order, trim, compaction with links, the node size budget |
| `layout_context_block` | block children stacking and filling, auto-margin centring, no shrink on the block axis, `display: contents` flattening in a block parent, through `ContextEngine`; and section 13.1's incremental contract: a one-row edit lists exactly that box, a steady frame lists none and runs no context, the clean rows are not measured again, and every patched result (including across an insert) equals a from-scratch layout |
| `layout_context_grid` | fixed/`fr`/auto tracks with gaps and spans through `ContextEngine`, and delta D2: an absolute child is out of flow at its insets and the next item takes its cell |
| `grid_lanes_layout` | the lane context through `ContextEngine` (section 8.4): equal and mixed heights, both gaps, auto-fill lanes, `order`-then-source placement, an absolute child, and both nesting directions |
| `layout_context_table` | the corpus geometry by node id (auto and collapsed tables, spans, captions, column widths), and the dispatcher's layout-answers-measure cache rule for a table |
| `layout_context_table_parity` | the committed `table` snapshot: 24 cases and 184 boxes compared by node id, plus the `layout_update`/from-scratch equality; the table node's own box is excluded for the three caption cases (section 8.3) |
| `layout_context_parity` | the committed `flex`, `flex_more`, `block_text`, `grid` and `grid_lanes` snapshots (142 cases; `grid`'s `absolute_child_D2` excluded pending the owner's D2 decision) through `ContextEngine`, byte for byte, plus the from-scratch/incremental equality the driver checks |

The unit-test contexts are doubles (`tests/unit/layout_context_fakes.hpp`: a leaf and a block that
stacks in-flow children, both counting calls); they prove the layer, not any CSS behavior.
`layout_context_block` is the one unit suite with real styles; the parity test is what proves the
flex, leaf and block arithmetic, against snapshots recorded from the old engine.
