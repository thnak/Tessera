# Layout contexts: the formatting-context layer

Status: slice 4 of [ADR-143](../../decisions/ADR-143-layout-formatting-contexts.md) (issue
[#1851](https://github.com/thnak/Tessera/issues/1851)). The flex, leaf and block contexts now run
against the committed `flex`, `flex_more` and `block_text` parity snapshots (105 cases) through
`ContextEngine`; nothing in `LayoutEngine` calls the layer yet. The Yoga-backed engine described in
[`layout.md`](layout.md) stays the only production path until slice 7 swaps it. The ADR is the
normative source for the decisions; this note records the interface as it is in code, the rules the
code settled, and what each later slice plugs in.

Code: `src/ui/layout/context/`. Tests: `tests/unit/layout_context_*_tests.cpp` (registered in
`src/ui/layout/CMakeLists.txt`) and `tests/layout_parity/layout_context_parity_tests.cpp`.

## 1. Files

| File | Holds |
|---|---|
| `context_types.hpp/.cpp` | `RunMode`, `ContextKind`, `AvailableSpace`, `ContextInput`, `ContextOutput`, `ContextKey`, `make_key` |
| `node_layout_cache.hpp/.cpp` | `NodeLayoutCache`: final slot, two inline measure slots, lazy overflow block |
| `context_counters.hpp` | `ContextCounters`: computed, measured, cache hit per kind, dispatched |
| `layout_node.hpp` | `LayoutNode`, `NodeLayout`, `Position`, transient calculation fields, leaf text payload |
| `resolved_style.hpp` | `ctx::ResolvedStyle`, the box/flex/align enums, `Edges` |
| `length_types.hpp` | `Length`, shared with the Yoga-backed engine so context headers need no Yoga header |
| `style_math.hpp` | umbrella: `style_math_core.hpp` (float, length, physical-edge and dimension arithmetic) + `flex_math.hpp` (flex axis mapping) |
| `style_resolve.hpp/.cpp` | `ComputedStyle` -> `ResolvedStyle`: display kind, flex factors, margins, boxes, insets |
| `style_resolve_edges.cpp` | the edge half: logical-to-physical collapse, declared source values, borders, scrollbar gutter (`style_resolve_internal.hpp`) |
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
| `style_fill.hpp/.cpp` | `ParentFill`: the block-fill and flex-column containment rules the old adapter wrote onto a child's Yoga node |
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
header and the context headers do not pull in the vendored Yoga header.

### 2.1 Contexts are functions in a table

A context is `ContextOutput (*)(LayoutTree&, LayoutNode&, const ContextInput&)`. The tree owns one
pointer per `ContextKind` (`set_context`), the dispatcher indexes it with the node's one-byte kind
and calls it: no virtual call, no RTTI, no allocation per call, no state in the context. The
abstract `LayoutContext` class of the ADR sketch is the contract those functions implement; making
it a class would add a vtable load per node for nothing, which section 3.1 of the ADR rules out.
A kind without a registered function answers a zero output. Slices 3 and 4 register `Flex`, `Leaf`
and `Block`; `Grid`, `Table` and `GridLanes` wait for slices 5, 6 and 9 (a hidden node is handled by
the dispatcher before any context runs). `ContextEngine::reset_tree` is the one place that registers
them, so the swap in slice 7 reuses it.

### 2.2 The keep table

Alongside the context table the tree holds one `KeepFn` per kind: `bool (*)(const LayoutNode&)`.
It answers "may this child-dirty node keep its last layout and only re-lay out its dirty
descendants" (the size-stable keep, ADR-143 sections 3.4 and 6.1). Null means never keep. The flex
context supplies `flex_detail::can_keep_clean_children`; slice 4 registers the same rule for
`Block`, and the dispatcher's dirty-child walk accepts `Flex` and `Block` children.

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
allocated block of four more. A leaf or an ordinary container measured with one or two keys never
allocates the block (the budget of Yoga patch 4). Once all six measure slots are taken the oldest
is replaced (round robin from slot 0; a refresh of an existing key does not consume the cursor).
`clear` keeps the block for reuse, `shrink` frees it.

Rules, all covered by `layout_context_cache_tests.cpp`:

- A `PerformLayout` entry answers a `ComputeSize` query with the same key. A `ComputeSize` entry
  never answers a `PerformLayout` query.
- The **leaf** context is the one exception, and it does not go through `lookup`: a leaf's output is
  purely its measured size, so `lookup_compatible_measure` applies Yoga's measure-func rule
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
  classified per kind (section 2.2) and, like Yoga's `layoutNodeInternal`, only applies after a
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

`position: absolute` and `fixed` nodes (the old engine maps both to one Yoga mode, and so does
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
the insets leave). As Yoga's `layoutAbsoluteChild` does, a child missing a definite dimension is
measured once and then laid out, so an auto-sized absolute child costs two dispatches; a
fixed-size one costs one. It then positions the margin box: start inset, else end inset against the
end edge, else the **static position**. The flex context supplies the static position of an
absolute child of a flex container (the position of a zero-sized item at the container's content
origin, after alignment), matching Yoga. The position is stored relative to the child's own
parent. Hidden absolute nodes are dispatched (zeroed) and not positioned.

This is the one place absolute layout lives; the grid rule "absolute children are placed as items"
is the ADR's delta D2 and is removed when `GridContext` lands (slice 5). `position: relative`
offsets (`left` and `top` on a relative node) are applied by the flex position pass (a paint-time
shift in the old engine) and are not touched here for non-flex kinds.

## 6. Style resolution

`resolve_style(computed, element_viewport, inherited)` maps a `ComputedStyle` onto `ResolvedStyle`
the way `layout_style.cpp` maps it onto a Yoga node, so the contexts reproduce the old engine's
boxes byte for byte:

- `resolve_display` picks the kind: `none` hidden, `contents` contents, `grid`/`inline-grid` grid,
  `table`/`inline-table` table, the block-ish values block, everything else flex (the old adapter's
  default).
- Flex container and item properties use the typed readers (`effective_typed`, `read_keyword`,
  `number_property`) and mirror Yoga's defaults: `flex-shrink` initial 1 from the registry, a root
  node never flexes, `flex-basis` defaults to auto.
- Margins, padding, borders and insets are written physical plus logical inline-start/end by the
  mapping and collapsed here against `direction`, exactly as Yoga's `Style` resolves them. Padding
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
until the highest chunk cannot be emptied; emptied chunks are returned. It is the re-based
`layout_retained_compact` scenario (1,500 rows of 14 children, most parked: the survivors spread over
every chunk, then packed into a handful), and it does nothing when the pool is dense. `trim` keeps
at least 1,024 free slots, or a quarter of the live count, and returns whole trailing chunks beyond
that. The policy of when to call them (once per pass, gated on sparseness) is slice 7's, with the
engine.

Size budget (ADR-143 section 5, item 6): `sizeof(LayoutNode)` is asserted by a test to stay under
the sum of today's Yoga node and retained node with its aux block (448 + 64 + 320 bytes); the test
prints the actual numbers. Slice 3 adds the flex style fields, the transient calculation fields and
the leaf text payload; the budget test still passes. Slices 4 to 6 must keep it (the probe in slice
7 measures lines touched per pass).

## 8. The flex context

`flex_detail::compute_flex` is a native port of Yoga's flexbox steps, not a new algorithm: the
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
child's Yoga node. The delegation has an explicit entry so a native block algorithm can replace it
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

## 9. The leaf context

`compute_leaf` reproduces `measureNodeWithMeasureFunc`: a text leaf or a `field-sizing: content`
element is measured through `TextMeasureCache` (the bounded cache the layout engine already uses)
with the same three modes as Yoga's measure callback, chosen from `known`/`avail`:
`StretchFit` (both axes known: no measurement), `FitContent` (a definite available axis) and
`MaxContent`. It applies box-sizing, padding/border and the min/max bounds with `style_math`, so a
text box is byte-identical to the old engine's. The `LayoutNode` leaf payload (`text`, `text_style`,
runs, wrap, indent) is filled by the retained sync. Before measuring, `lookup_compatible_measure`
applies Yoga's measure-func cache rule (section 4): a looser or equal earlier measurement answers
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
| 5 grid | item sizes through `compute_child_layout`; the absolute rule D2; deleting `GridItemLayouter` |
| 6 table | cells through the dispatcher |
| 7 swap | `LayoutEngine` runs the dispatcher on the tree root; style sharing across siblings; `layout_subtree` as a scoped run; counters and pool policy; `apply_layout` reads `NodeLayout` |

## 12. Yoga errata we keep

The contexts reproduce the old engine's boxes byte for byte, so every Yoga behavior the corpus pins
is kept rather than "corrected". Slice 3 recorded no case where the snapshot differs from CSS in a
way worth calling out; the arithmetic Yoga quirk visible in the code is that `margin_for_axis` sums
physical left+right (or top+bottom) without a direction flip, which the later slices preserve
unless a corpus case proves otherwise. Slice 4 added one errata: Yoga's measure cache can answer a
call at an exact width with a measurement made at a looser width, and the committed font corpus
records the result. Measuring the same text again at exactly the width a previous measurement
returned can wrap one line further (the wrap's fit test and its width update associate the gap and
the unit differently, `(current + gap) + width` vs `current + (gap + width)`, a one-ulp difference
at the boundary). The leaf context therefore reproduces Yoga's `canUseCachedMeasurement` rule
(section 4); the wrap arithmetic itself is left unchanged, because changing it would deviate from
the recorded snapshots (`text_letter_and_word_spacing_font` and `text_max_width_wraps_font` pull in
opposite directions at the boundary).

| Behavior | Yoga result kept | Corpus case |
|---|---|---|
| A measure at an exact width equal to the last measured width reuses that measurement, so "spaced word gaps" at `word-spacing: 6px` stays one line | one line | `text_letter_and_word_spacing_font` |
| The text-fit fact re-measures at the box width and can report an overflow the layout's own wrap did not produce | `fit=O` on a box whose lines fit it by the layout measurement | `text_max_width_wraps_font` |

## 13. Counters

`ContextCounters` is a plain struct of per-kind arrays (`computed`, `measured`, `cache_hit`) and
`dispatched`, owned by the tree and always on. A clean frame is `dispatched == 1` with one hit and
no computed or measured. Slice 7 publishes them as the perf counters that replace `LayoutYoga*`, and
renames the benchmark budget file; no slice before it adds a public counter or edits
`perf_counters.hpp`.

## 14. Tests

| Test | Covers |
|---|---|
| `layout_context_cache` | key equality and normalization; layout answers measure; inline and overflow slots; eviction; clear and shrink; the leaf measure-cache compatibility rule |
| `layout_context_dispatch` | counters, hits, layout-answers-measure through the dispatcher, dirty integration, viewport change, hidden, absolute against doubles (insets, padding box, static and positioned wrappers) |
| `layout_context_tree` | create/find, splice/reconcile, in-flow iteration, `abs_below` maintenance, invalidation climb and its stop rule, digest handling |
| `layout_context_pool` | slot reuse and chunk order, trim, compaction with links, the node size budget |
| `layout_context_block` | block children stacking and filling, auto-margin centring, no shrink on the block axis, `display: contents` flattening in a block parent, through `ContextEngine` |
| `layout_context_parity` | the committed `flex`, `flex_more` and `block_text` snapshots (105 cases) through `ContextEngine`, byte for byte, plus the from-scratch/incremental equality the driver checks |

The unit-test contexts are doubles (`tests/unit/layout_context_fakes.hpp`: a leaf and a block that
stacks in-flow children, both counting calls); they prove the layer, not any CSS behavior.
`layout_context_block` is the one unit suite with real styles; the parity test is what proves the
flex, leaf and block arithmetic, against snapshots recorded from the Yoga-backed engine.
