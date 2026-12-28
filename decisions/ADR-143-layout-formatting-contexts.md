# ADR-143: A formatting-context layer for layout: one `LayoutContext` interface, native flex and block replacing Yoga, grid and table as contexts, grid lanes as the proof

- Status: Accepted
- Date: 2026-12-16
- Area: layout
- Issues: #1840, #1851, #1853, #1854
- Supersedes: ADR-005, ADR-096
- Evidence: Accepted (owner, 2026-12-16); slice 1 parity corpus landed ([layout-parity-corpus.md](../docs/design/layout-parity-corpus.md)); slices 2-8 are implemented and tested against the corpus snapshots ([layout-contexts.md](../docs/design/layout-contexts.md)); slice 8 removed Yoga from the build. The owner approved delta D2 on 2026-12-28; the corpus case `absolute_child_D2` records it and no case is skipped.
- Related: [ADR-005](ADR-005-yoga-layout-adapter.md) (Yoga for Flexbox, a small Grid subset; its
  Yoga half is superseded by this ADR),
  [ADR-096](ADR-096-yoga-maintained-fork.md) (the Yoga fork and its patches 1 to 17; superseded, and
  its measured reasons are the performance requirements of section 6),
  [ADR-079](ADR-079-html-table-layout-engine.md) (the table engine; becomes a context),
  [ADR-041](ADR-041-layout-observation.md) (layout observation, the read model, container queries;
  kept), [ADR-123](ADR-123-interaction-cost-independent-of-off-screen-rows.md) and
  [ADR-125](ADR-125-born-parked-rows.md) (cost independent of parked rows; both lean on Yoga
  patches that this layer must reproduce), [ADR-087](ADR-087-dormant-subtrees-and-windowing.md),
  [ADR-136](ADR-136-component-host-display-contents.md) (`display: contents` component hosts),
  [ADR-018](ADR-018-dirty-rendering-and-frame-pacing.md) (dirty rendering),
  [`layout.md`](../docs/design/layout.md), [`grid-v1.md`](../docs/specs/grid-v1.md),
  [`table-layout.md`](../docs/design/table-layout.md),
  `yoga-node-roles.md` (removed in slice 8). Tracking:
  [#1840](https://github.com/thnak/Tessera/issues/1840). Order of the structural refactors:
  [AGENTS.md, Implementation priority](../AGENTS.md#implementation-priority) item 3 (platform layer
  #1853, frame graph #1854, then this one).
- History: Accepted (owner, 2026-12-16: the five decisions in section 2 are the owner's, recorded on [#1851](https://github.com/thnak/Tessera/issues/1851); the owner also confirmed the integration branch reading of section 9 item 5 and that Yoga removal is its own PR right after the swap, and chose the `display: grid-lanes` spelling. Slices 2 to 6 are implemented and tested. Slice 7 is implemented on `issue-1851-engine-swap`: `LayoutEngine` runs the dispatcher, the Yoga adapters are deleted, the counters are renamed as section 13 describes, and the table box walk keeps the wrapper box and the rows-before-cells order that [`table-layout.md`](../docs/design/table-layout.md) section 5 mandates. The owner accepted one further intended delta (D4): `contents_in_block_and_grid` recorded Yoga's grid half of a `display: contents` host (the host took the 200x60 cell, its children zero boxes); the layer flattens the host per ADR-136 and section 8.2 of the layout-contexts note, and that one case's snapshot was re-recorded to the new boxes (host 0x0, the two children the 200x60 cells). No other corpus case changed. `born_parked` fails on `origin/main` too, from the `overflow-anchor`/`anchor_woken` double compensation of #1861, not from the swap. On 2026-12-20 the owner kept the committed budgets and required section 5 item 4's medians: the per-node measure cache now keeps Yoga's sixteen slots (a six-slot block thrashed the benchmark's wide `records` container, re-running 2 338 rows every frame), `sync_input` memoizes `resolve_style` by the layout digest for one pass (the cold sync's 83 ms `resolve_style` became 1.3 ms), and the box walk patches only the boxes a pass laid out and skips a clean subtree by its recorded box count without adding a node field. On the reference Linux clang machine the medians went from 113.1 / 4.37 / 3.66 ms (first style+layout / one text / one size) to 58-59 / 0.97-1.05 / 0.44-0.49, against `origin/main`'s 64.2 / 1.11 / 0.63; the node ledger still prints 832 bytes and the parity corpus passes with 0 problems (`--skip absolute_child_D2`). The mechanism is recorded in section 13.1 of [`layout-contexts.md`](../docs/design/layout-contexts.md). Slice 8 landed on `issue-1851-yoga-removal` on 2026-12-20: `third_party/yoga`, the `tessera_yoga` target, the oracle-only wiring, the old-engine internals tests and the probe that linked them are deleted; the dependency and notice entries are removed and the generated SBOM and license bundle regenerated; ADR-096 is superseded and ADR-005 amended by this ADR; `yoga-node-roles.md` is removed and its index entry dropped; [`layout.md`](../docs/design/layout.md) is rewritten for this layer. The wasm budget is unchanged: the vendored fork was already out of every product binary after slice 7, so no measured decrease was available to record. Slice 9 landed on `issue-1851-grid-lanes` on 2026-12-20: `display: grid-lanes` is a distinct `DisplayKind`/`ContextKind` mapping to `GridLanesContext`, the lane axis reuses `GridLayout::size_axis` with item contributions off so each item is measured once at its lane width, and placement is shortest-lane (ties earliest) in `order`-then-source order with the tallest lane end as the block size; the earlier `masonry` spellings are rejected (`display: masonry` gets the unsupported-value diagnostic) and `grid-lanes` is in `@supports`; `grid_lanes_layout` and the `grid_lanes` corpus group with `tests/golden/layout/grid_lanes.txt` pin eight cases (equal and mixed heights, both gaps, auto-fill, an auto-fit collapse, both nesting directions, an absolute child); spanning above one lane, subgrid and dense packing stay out of scope, and a span is placed as one lane because the layer has no layout-time diagnostic channel.)

## 1. Context

Tessera has three layout algorithms and one of them owns the tree. Yoga lays out flex (and, because
the adapter maps `display: block` to a column flex container, block). Grid and table are guests:

- a grid or table container is a Yoga **leaf** whose measure callback runs the grid or table engine
  and reports its content size (`is_grid_container`, `measure_grid_box` in
  `src/ui/layout/layout_measure.cpp`);
- each grid item and table cell is then laid out as an **independent Yoga root** at its area size
  through a function pointer (`GridItemLayouter`, `layout_grid_item`, which re-enters
  `layout_cold` with `as_grid_item = true`);
- an inner grid therefore contributes only its own content size to an outer content-sized track
  ([`grid-v1.md`](../docs/specs/grid-v1.md) section 6: "give the inner grid an explicit size"),
  a grid costs one Yoga layout per item plus one max-content measure per item for content-sized
  tracks, absolute children of a grid are placed as normal items (`grid-v1.md` section 7), and
  grid lanes is out of scope because the track model cannot do a nested sizing pass.

The code that carries this today (sizes read on `main` at 859e1b40f):

| Area | Files | Lines |
|---|---|---|
| Yoga adapter: style mapping, cold tree, retained tree, pool, compaction, measure seam | `src/ui/layout/layout_style.*`, `layout_length.*`, `layout_cold.*`, `layout_measure.*`, `layout_retained*.{cpp,hpp}`, `layout_block_fill.cpp`, `layout_font_size.cpp`, `layout_yoga_counters.cpp` | about 4,100 |
| Grid engine | `grid_*.cpp`, `grid_engine.hpp` | about 1,900 |
| Table engine | `table_*.cpp`, `table_engine.hpp`, `anonymous_table.*` | about 1,300 |
| Layout services kept by this ADR | `layout_scheduler`, `layout_signature`, `layout_settle`, `layout_observer*`, `layout_read_model`, `container_query_tracker`, `apply_layout`, `pixel_snap`, `damage_*` | about 3,300 |
| Vendored Yoga fork (`third_party/yoga`, 99 files, 17 local patches) | node arena, role types and cache-line groups, clean-children keep | about 12,200 in `.cpp`/`.h` |
| Tests that name Yoga | `tests/unit/yoga_*` (10 files), `layout_retained_*`, `born_parked_tests.cpp` | n/a |

The consequences are structural, not local. Every engine has its own cache, its own intrinsic
sizing and its own nesting path; a fourth algorithm (grid lanes, section 2 decision 4) would be a
fourth copy of all three. Each patch to Yoga for speed (ADR-096 patches 1 to 17: measure cache,
arena, role types, clean-children keep) is work done inside a dependency whose algorithm we cannot
change where it is wrong for us, and the retained tree, the pool and the compactor
(`layout_retained_*`) exist mostly to mirror the scene into Yoga's node model.

The owner chose a serious refactor over more patches (2026-12-16). The prior art is Taffy
(`LayoutPartialTree`, `compute_child_layout`, the `RunMode` cache), Chromium LayoutNG (constraint
space in, fragment out, a cache keyed on the constraint) and Servo.

## 2. Decision

These five are the owner's decisions recorded on #1851; they are not reopened here.

1. **One internal formatting-context layer.** Every layout algorithm implements one
   `LayoutContext` interface: `compute(node, input) -> output`. The input carries known
   dimensions, available space (definite, min-content or max-content) and a run mode (measure only,
   or full layout). There is one per-node cache keyed on those inputs, tied to the existing dirty
   flags. Nesting always goes through one dispatcher, `compute_child_layout`; no context hosts
   another as a leaf plus an independent root.
2. **Yoga is replaced by native flex and block contexts.** During the refactor Yoga runs only as a
   test oracle (differential tests on the corpus). Once parity holds it is removed from the build,
   from `third_party/`, from [`dependencies.md`](../docs/specs/dependencies.md) and from
   [`THIRD_PARTY_NOTICES.md`](../THIRD_PARTY_NOTICES.md).
3. **Replace wholesale behind a parity gate.** The engine is redesigned on `LayoutContext` in one
   effort and merged only when every golden is byte-identical and the CPU benchmark (#241) is not
   slower. No old and new path run in parallel on `main`. While this is in flight other layout work
   targets the new engine (section 8, the freeze list).
4. **Grid lanes is V1**, a fourth context after the layer lands, with a real intrinsic sizing pass and
   no settle-loop workaround. It is the proof that the layer extends cleanly.
5. **The public custom-layout API is post-V1**, opened only when at least two real apps need it.
   `LayoutContext` is internal and free to change until then.

Scope from the issue that this ADR also fixes: the contexts in V1 are **block, flex, grid, table,
grid lanes (after parity), leaf (text, images, measured elements) and hidden (`display: none`)**;
absolute positioning is handled **once, in the dispatcher**, for every context; per-context layout
and measure counters replace `yoga_counters`.

## 3. Target design

Everything in this section is internal to `src/ui/layout/` (a new `src/ui/layout/context/`
folder). Public headers keep their present types (section 3.7). Names below are the ADR's; the
slice-2 design note (`docs/design/layout-contexts.md`, written in slice 2)
may refine spelling but not the shape.

### 3.1 Input and output

The issue calls the context input `LayoutInput` and the output `LayoutOutput`. `LayoutInput` is
already the public name of the scene-side style tree record
(`include/tessera/ui/layout/layout_engine.hpp`), so the new types are named `ContextInput` and
`ContextOutput` (section 9, item 1).

```cpp
namespace tessera::ui::layout::ctx {

enum class RunMode : std::uint8_t {
    ComputeSize,   // measure only: the output size is valid, no child layout is stored
    PerformLayout, // full layout: every in-flow child, absolute child and baseline is placed
};

// One axis of available space. Definite carries the number; the other two are the CSS
// min-content and max-content constraints. Replaces Yoga's Exactly / AtMost / Undefined.
struct AvailableSpace {
    enum class Kind : std::uint8_t { Definite, MinContent, MaxContent } kind;
    float value;  // meaningful for Definite only
};

struct ContextInput {
    OptionalSize known;        // dimensions the parent has already decided (a stretched item,
                               // a grid area, a flex-resolved main size); empty axis = not known
    OptionalSize parent_size;  // the containing block, to resolve percentages (empty = cyclic)
    AvailableSpaceSize avail;  // width and height
    RunMode mode;
};

struct ContextOutput {
    Size size;                 // border box
    Size content_size;         // scrollable overflow extent (for `overflow`, scroll containers)
    std::optional<float> first_baseline;  // from the top of the border box
};

class LayoutContext {
public:
    virtual ~LayoutContext() = default;
    // Pure function of the tree, the node's style and `input`; writes the node's and its
    // descendants' unrounded layouts only when `input.mode == PerformLayout`.
    [[nodiscard]] virtual ContextOutput compute(LayoutTree& tree, NodeId node,
                                                const ContextInput& input) const = 0;
};

} // namespace tessera::ui::layout::ctx
```

The sketch is the shape, not final code. Two constraints are binding: **no virtual call and no RTTI
on the per-node hot path** (the dispatcher switches on a one-byte `ContextKind` stored on the node
and calls a free function per kind; the abstract class above is the documentation of the contract
and may be a concept or a table of function pointers in code), and **no allocation per call**
(scratch vectors live in the engine's per-pass arena and are reused).

### 3.2 The dispatcher

`compute_child_layout(tree, node, input)` is the only way any code computes a node. It, and only
it:

1. returns the hidden result (zero box at the parent's origin, descendants zero, as
   `emit_zero_boxes` does today) for `display: none`;
2. looks the `(node, input)` pair up in the node's cache (section 3.4) and returns on a hit;
3. selects the context from the node's `ContextKind` (decided once when the node's style is
   applied: `display` and, for a replaced or text node, leaf) and calls it;
4. stores the result in the cache;
5. when `input.mode == PerformLayout`, resolves **absolutely positioned children** after the
   context returns (section 3.5), so no context implements absolute positioning.

A context lays out only the node's **in-flow** children. It reaches a child only through
`compute_child_layout`. There is no "leaf whose measure callback runs another engine" and no
"independent root for each item": the grid asks its item for a min-content size with
`{mode: ComputeSize, avail: MinContent}` and later places it with
`{mode: PerformLayout, known: area size}`, both through the dispatcher, both cached.

### 3.3 The contexts

| Context | Replaces | Notes |
|---|---|---|
| `FlexContext` | Yoga flex | Direction, wrap, grow/shrink/basis, justify, align, gap, `order`, min/max, aspect ratio, baseline alignment, margins including `auto`, `display: contents` children looked through (ADR-136). The CSS flexbox algorithm; reference behavior is "what Yoga produces on the corpus" (section 6), CSS Flexbox where the two agree. |
| `BlockContext` | `display: block` as a column flex container, `layout_block_fill.cpp` | Reproduces today's block behavior exactly: a block child's width fills its container unless sized (the block-fill rules), no margin collapsing, no floats. See section 9, item 3. It shares the flex core where the behavior is the same (a column flex container with stretch). |
| `GridContext` | `GridEngine` + `measure_grid_box` + `GridItemLayouter` | Track parsing, placement and sizing code (`grid_*.cpp`) is kept and moved; what changes is that item sizes come from `compute_child_layout`, not from a function pointer into a fresh Yoga root. |
| `TableContext` | `TableEngine` + the same seam | `table_*.cpp` kept and moved; cells sized through the dispatcher; `wrap_stray_table_parts` (anonymous boxes) stays a pre-pass. |
| `GridLanesContext` | new (slice 9) | Section 7. |
| `LeafContext` | the Yoga measure callbacks for text, images and measured elements | Calls `TextMeasureCache` (`src/ui/text/text_measure_cache.cpp`) with known/available space translated from `ContextInput`; provides the first baseline; fills the text-fit fact (`TextFit`, #490) the way `measure_text_fit` does. |
| `HiddenContext` | `display: none`, `emit_zero_boxes` | Handled in step 1 of the dispatcher; listed as a context because it has its own counter and its own cache behavior (always a hit). |

### 3.4 One cache per node

Today there are four caches that cannot see each other: Yoga's per-node measurement cache (patches
1 and 4), the retained tree's layout digest (`layout_retained_style.cpp`), the text measure cache,
and each engine's local memo of item layouts. They collapse into one:

```text
NodeLayoutCache
  final     : (ContextInput key, ContextOutput) for the last PerformLayout
  measure[] : a small set of (ContextInput key, ContextOutput) for ComputeSize
              slots 0..1 inline in the node; further slots in a lazy overflow block
              (the same budget as Yoga patch 4: a leaf or ordinary container never allocates it)
key = (known.w, known.h, avail.w kind+value, avail.h kind+value)
```

Two rules from the prior art are adopted verbatim: a `PerformLayout` result also answers a
`ComputeSize` query with the same key (a full layout implies the size), and a `ComputeSize`
result never answers a `PerformLayout` query. A key compares equal when both known dimensions are
equal and the available space of an axis is equal in kind and, for `Definite`, in value; a known
dimension makes the available space of that axis irrelevant, and the key is normalized so it is
ignored.

**Dirty integration.** The cache is invalidated by the same events that mark layout dirty today:
a node whose layout digest changed (the digest that `layout_retained_style.cpp` keeps), a child-list
splice, and a viewport or font-size change (which invalidates the whole store, as `apply_style`
baking `vw`/`vh`/`rem` does today). Invalidating a node clears its cache and marks its
ancestors `child-dirty` until it reaches an ancestor already marked. The ancestors are *not*
cleared: an ancestor re-runs only when the size a dirty child reports to it changes (the
size-stable rule, section 6.1). `LayoutScheduler`'s subtree signature
(`layout_signature.hpp`) keeps deciding whether the whole result is reused before the engine runs
at all.

### 3.5 Absolute positioning, once

`position: absolute`/`fixed` children are removed from every context's child list by the store's
child iterator (the same place `display: contents` is looked through). After the context returns,
the dispatcher resolves each absolute child against its containing block, the padding box of the
nearest positioned ancestor (the node itself when it is positioned, else the nearest ancestor
that is; the root's is the viewport), by calling `compute_child_layout` on the child with the
inset-derived known dimensions. This replaces the Yoga step "layoutAbsoluteDescendants" and the
grid rule that places absolute children as items. The second one is an intended behavior change
(section 6.3, delta D2).

### 3.6 Tree, ownership, threads

- **`LayoutTree`** is the retained store: one `LayoutNode` per scene node id, in pointer-stable
  pooled storage (the `RetainedNodePool` idea: acquire/release with a bounded free list and
  `trim`, compaction when chunks empty, because ADR-125's born-parked rows and ADR-095's parking
  depend on them). A `LayoutNode` holds the `ContextKind`, the resolved layout style (what
  `layout_style.cpp` derives from the computed style today, with the same style-sharing so a
  sibling with the same style storage does not re-derive it), the `NodeLayoutCache`, the unrounded
  layout (position relative to the parent, size, `first_box`/`box_count` as the box walk needs
  them) and the tree links. The Yoga node (448 bytes in seven cache-line groups) and the retained
  node (64 plus a 320-byte aux) are replaced by this one record, whose budget is **no larger than
  the sum of both today** and whose per-pass touched cache lines are no more (section 5, item 6).
- **One path.** `LayoutEngine::layout`, `layout_update` and `layout_subtree` all run the
  dispatcher on a root. `layout_subtree` today uses the from-scratch `layout_cold` path so as not
  to disturb the retained tree; it becomes a dispatcher run on the subtree root with a scoped cache
  that is discarded. `layout_cold.*` is deleted. The two tree builders become one.
- **Threads.** Layout runs on the UI thread, as today (AGENTS.md non-negotiables; the engine "is not
  shared across threads"). Contexts hold no state: they are functions of (tree, node, input), and
  every mutable thing (cache, scratch arena, counters) hangs off the node or the engine. Nothing is
  static. This is what would let independent subtrees lay out in parallel later; this ADR does not
  do that and does not preclude the render-thread spike (#1855), which does not touch layout.
- **Rounding.** Contexts produce fractional float results and never round, exactly as the current
  config does (Yoga point scale factor 0); paint snaps (`pixel_snap.cpp`, unchanged).
- **Errors and hot path.** No exceptions (a malformed style value was already resolved to a default
  when the style was applied), no allocation per node after warm-up, no RTTI.

### 3.7 What stays and what changes at the public edge

Kept as they are (the refactor changes what is below them, not what they promise):
`LayoutEngine` (`layout`, `layout_update`, `layout_subtree`, `text_cache`), `LayoutInput`,
`LayoutBox`, `LayoutResult`, `LayoutViewport`, `LayoutScheduler`, `layout_signature`,
`LayoutReadModel`, `LayoutObserverSet`, the settle loop, `ContainerQueryTracker`, `apply_layout`,
`pixel_snap`, damage derivation, `TextMeasureCache`.

Changed:

- `include/tessera/ui/layout/yoga_counters.hpp` becomes `layout_counters.hpp`: arena statistics are
  replaced by the layout store's own (nodes, bytes, chunks), and the four `LayoutYoga*` perf
  counters (`perf_counters.hpp`) become per-context counters, below. Every test, budget file and
  doc that names the old counters is updated in slice 7 with before and after values side by side.
- `layout_retained_style.cpp` remains the place that maps `ComputedStyle` to a resolved layout
  style, but the target is a Tessera struct, not `YGStyle` calls.

Per-context counters (replace `LayoutYogaLaid`, `LayoutYogaMeasured`, `LayoutYogaCachedLayout`,
`LayoutYogaCachedMeasure`):

| Counter | Meaning |
|---|---|
| `LayoutComputed[kind]` | a context ran `PerformLayout` (miss) |
| `LayoutMeasured[kind]` | a context ran `ComputeSize` (miss) |
| `LayoutCacheHit[kind]` | the dispatcher answered from the cache (layout or measure) |
| `LayoutDispatched` | calls into `compute_child_layout` in the pass |

with `kind` one of block, flex, grid, table, grid lanes, leaf, hidden. They are always on (an
increment on a field of the pass, not an event subscription), so the `enable_yoga_event_counters`
switch is deleted.

### 3.8 How the existing consumers plug in

- **Text measurement.** `LeafContext` is the only caller of the text measurer for layout. Yoga's
  `Exactly/AtMost/Undefined` measure modes map to `known` / `Definite` / `MaxContent`; `MinContent`
  for text is the longest unbreakable run, as `item_min_content_width` computes it today.
  `TextMeasureCache` stays below the leaf and is unchanged.
- **`@container` and container units.** Container units resolve from the last published layout
  (`ContainerUnits` in `LayoutInputExtras`), before the context runs, exactly as now. The
  settle loop and `ContainerQueryTracker` are unchanged. The documented limitation that lengths
  resolved outside Yoga (grid/table tracks) do not accept `cq*` ends as a side effect of one length
  resolver, but turning it on is a stylesheet change outside this ADR (section 9, item 6).
- **Layout observation.** The read model is published after `apply_layout` from the same
  `LayoutResult`; nothing in it knows how the boxes were computed.
- **Virtual-list item-size inference.** Virtualization still measures realized items after layout
  and feeds sizes back ([`virtualization-v1.md`](../docs/specs/virtualization-v1.md)). The layer
  adds a capability, not a change: a measure-only run of an item at a definite width, through the
  dispatcher and cached. Using it is #1380's business and is not done here.
- **Pixel snap.** Unchanged and after the layout.
- **Dirty flags.** The scene's layout dirty flag and the layout signature stay the triggers; the
  per-node cache is the new thing below them (section 3.4).

## 4. Migration plan: landing slices

Strategy (decision 3): the engine is replaced wholesale, so slices 2 to 8 are built and verified on
one long-lived integration branch, `feature/layout-contexts`, kept rebased on `main`, and reach
`main` **in one merge** when the parity gate (section 5) is green. Nothing on `main` ever has two
layout paths. Slices 0 and 1 are the only ones that land on `main` before the merge, because they
add no layout path: a document and a test-only corpus. Each slice below has its own acceptance
(checked on the branch, with the corpus and differential tests as the gate between the engine swap
and the end), so the swap in slice 7 is not the first time anything is verified. The integration
branch is a deliberate departure from "one landing per PR" in
[AGENTS.md](../AGENTS.md#landing-size-and-ci-load), and is the one the owner's decision 3 asks for
(section 9, item 5).

| Slice | Lands on | What | Acceptance |
|---|---|---|---|
| 0 | `main` | This ADR. | `scripts/check_docs.py` 0 errors; owner merges. |
| 1 | `main` | **Parity corpus and baselines**, test-only. A deterministic corpus of layout cases (flex, wrap, order, gap, min/max, percent, aspect ratio, baseline, `display: contents`, absolute, block fill, text with the stub and the font measurer, grid including content tracks and nesting, tables with spans and captions, `layout_subtree`, retained edits) with expected boxes recorded from today's engine as a checked-in snapshot, **plus the randomized edit sequences** of `yoga_clean_children_fuzz` expressed as engine-neutral scripts. Records the baselines of section 5: benchmark medians on both build machines, the counters of `cpu_benchmark.txt`, the node ledger, the visit counts of the clean-children tests. | The corpus passes on the current engine on Windows and Linux CI; baseline numbers are in `tests/golden/perf/` and quoted in the PR; no engine file is touched. |
| 2 | branch | **The layer**: `ctx::` types, `LayoutTree`/`LayoutNode` store and pool, the dispatcher (hidden, cache, absolute), `NodeLayoutCache`, counters, the design note `docs/design/layout-contexts.md` and its entry in `docs/README.md`. Contexts are test doubles. | Unit tests of the cache (key equality, normalization, the layout-answers-measure rule, invalidation climbs, overflow slots), the dispatcher (hidden, absolute against fakes) and the pool (the `layout_retained_compact` scenarios); `node_ledger` budget holds. |
| 3 | branch | **`FlexContext`** and the **size-stable keep** (section 6.1). | Flex part of the corpus equal to the snapshot; differential test against the Yoga oracle on the corpus and on the randomized sequences (60 sequences of 120 steps, as `yoga_clean_children_row_fuzz`); the visit counts of `yoga_clean_children_tests` / `..._row_tests` equal or lower. |
| 4 | branch | **`BlockContext`, `LeafContext`, `HiddenContext`**; `display: contents`; the text-fit fact. | Corpus (block, text, images, contents) equal; `layout_block_fill_tests`, `layout_text_fit_tests`, `layout_paint_text_wrap_tests`, `layout_intrinsic_tests` pass; differential on text with both measurers. |
| 5 | branch | **`GridContext`**: `grid_*.cpp` moved onto the dispatcher; `GridItemLayouter` deleted. | `grid_layout`, `grid_*_tests` pass unchanged; the grid-in-grid test (section 6.3, D1) passes; the 1,000-item grid timing of `grid_layout` is not above the recorded one; one measure per item for content tracks is now a cache hit in the placement pass (counter assertion). |
| 6 | branch | **`TableContext`**: `table_*.cpp` moved; `anonymous_table` stays a pre-pass. | `table_layout`, `table_gap`, `table_row_border`, `table_collapsed_border_paint` pass unchanged. |
| 7 | branch | **Engine swap**: `LayoutEngine` runs the dispatcher; `layout_cold.*` and the Yoga adapter files are deleted; `layout_subtree` on the new path; counters renamed everywhere; compaction and pool re-based. Yoga stays in the build **only** as the test oracle. | The whole parity gate of section 5. This is the merge candidate. |
| 8 | `main`, after the merge | **Yoga removal**: delete `third_party/yoga`, the oracle target, the `yoga_*` tests that tested Yoga internals (their scenarios live on as engine tests from slice 3), the dependency and notice entries, ADR-096 status, `yoga-node-roles.md`; rewrite `layout.md`. | Clean build on Windows and Linux with no `yoga` string in the build; wasm size budget does not grow (it should shrink); `check_docs.py` 0 errors; ADR-005 and ADR-096 carry the supersession. |
| 9 | `main` | **Grid lanes** (section 7), after slice 8. | Section 7 acceptance. |

Slice 8 is a separate PR from the swap for one reason only: it gives the swap one green cycle on
`main` with the oracle still buildable if a regression surfaces after merge. It is not a second
layout path (the oracle is in the test tree and nothing in a product binary links it), and it is
opened as soon as the swap is green on both operating systems.

Docs updated along the way, by slice: `grid-v1.md` sections 6, 7 and 8 (slices 5 and 9),
`table-layout.md` section 1 (slice 6), `stylesheet-v1.md` (the Yoga mentions, the `cq*` note,
`float`, the grid lanes property rows; slices 8 and 9), `layout.md` (slice 8), the docs index and
the decisions index (slices 0 and 2).

## 5. The parity gate

The swap (slice 7) merges only when all of the following hold, measured against the baselines
recorded in slice 1 on the same machines. A single failure keeps it on the branch.

1. **Goldens byte-identical.** Every golden in `tests/golden/` (GPU/lavapipe, gallery, CPU,
   corpus) passes without regeneration, on Windows (MSVC) and on Linux (gcc and clang, lavapipe).
   No golden file in the swap's diff. A golden that changes for an intended reason is a stop: the
   slice does not edit it, the PR asks the owner (section 6.3).
2. **Layout tests pass unchanged**: `grid_layout`, every `grid_*`, every `table_*`, `layout_*`
   (cache, gate, incremental, retained, scheduler, signature, observer, settle, text fit, block
   fill, intrinsic), `born_parked`. A test that must change because it asserts an internal (a
   Yoga node count, a Yoga visit counter) is rewritten to assert the same property on the new
   counters, in the same slice, with the reason in the commit.
3. **Idle tests unchanged.** A static scene still idles with zero presents; a clean frame runs
   zero contexts (`LayoutComputed`, `LayoutMeasured` and `LayoutDispatched` all 0 when the
   signature is unchanged, the new spelling of today's zero Yoga visits); a paint-only style change
   runs none.
4. **Benchmarks not slower.** `cpu_benchmark` (#241): the median of the 7 runs after 2 warmups of
   first style+layout, the steady one-text and one-size frames, and the container frame is at most
   the slice-1 baseline median on the same machine, and every counter in `cpu_benchmark.txt` is at
   most its baseline. The 3,000-row guibench frames of ADR-123/125 and the memory goldens
   (`tests/golden/memory`, `node_ledger`: bytes per node, peak live nodes, chunks) are equal or
   lower. "Not slower" is read with the noise of the baseline: a median above baseline by more than
   the larger of 2 percent and the baseline's own run-to-run spread fails; a median within that is
   recorded, not waved through (section 9, item 4).
5. **Differential against Yoga** passes on the whole corpus and on the randomized sequences:
   boxes equal within 0.001 px before snapping and **exactly equal after snapping**; any
   post-snap difference is investigated, never absorbed by the epsilon.
6. **Footprint.** `node_ledger_probe`: the layout node plus its tree links is at most the sum of
   today's Yoga node (448) and retained node (64 plus aux 320) budgets; lines touched per node per
   pass in the steady frames are no higher (counted with the cache-line probe the node-footprint
   work already uses, `docs/design/node-footprint.md`).
7. **Hygiene.** `TESSERA_WARNINGS_AS_ERRORS=ON` on gcc, clang and MSVC; clang-tidy; format; the
   wasm build and its size budget; no RTTI; `check_duplicate_sources.py`; no allocation per node in
   steady frames (the allocation ratchet of `performance-cpu-benchmark.md`).
8. **One path.** No `#if`, flag or runtime switch selects between engines; the oracle is a
   separate test-only target.

## 6. Requirements the new engine inherits

### 6.1 The performance the Yoga patches bought

ADR-096 and ADR-123/125 are measured reasons, and the swap must not lose them. They become tests in
slices 1 and 3, not intentions:

- **Size-stable keep (patches 14 and 17).** A dirty child whose recomputed output size is equal to
  its cached size stops the climb: the parent keeps its cached result and no clean sibling is
  visited. The dispatcher implements it generally: after a dirty child recomputes, if its outer
  size (and baseline, when the parent aligns by baseline) is unchanged, the parent's cache stays
  valid and only the child's subtree is re-placed. The context declares when the argument does not
  hold (wrap, percentages against content, baseline alignment, space-distributing `justify-content`
  in a row, an absolute descendant), the same exclusions patches 14 and 17 prove. The acceptance
  is the visit counts and the bit-equality fuzz of slice 3.
- **No pass over untouched children** of a 3,000-row list for 3 changed rows; **born-parked rows
  cost nothing** (ADR-125: no nodes are built for a parked row); the **compaction** that returns
  arena chunks (patch 12, `layout_retained_compact`) is re-based on the new pool.
- **Pass over `display: contents`** looks through hosts without reading each child's display
  twice (patch 13), by the count kept on the parent.
- **Child-list splice in one step** (patch 10): the store's `splice_children` is O(changed), not
  O(children) per edit.
- **Node footprint** (patches 7, 8, 16; ADR-096 "Patch 16"): section 5, item 6.

### 6.2 Float parity with Yoga

Byte-identical goldens are pixel goldens after snapping, so tiny float differences do not show
unless a coordinate lands on a snap boundary. Contexts are written to follow Yoga's operation order
where the result is observable (flex-basis, line breaking, free-space distribution, then
`justify`/`align` offsets), kept in single-precision `float`, with no `fma` contraction across
the compilers (`-ffp-contract=off`, `/fp:precise`, as the goldens already require). Where Yoga
deviates from CSS and a golden shows it, the corpus records the Yoga result and the deviation is
listed in the design note (a "Yoga errata we keep" table); it is not silently fixed.

### 6.3 Intended behavior deltas

Exactly four behaviors change; everything else is parity. Each has its own test, and none may
change an existing golden.

| | Change | Where recorded |
|---|---|---|
| D1 | A grid or table inside a content-sized track of another grid contributes its real intrinsic size (min/max-content through the dispatcher), not "its own content size as a measured leaf". The limitation text in `grid-v1.md` section 6 is deleted. | test in slice 5 |
| D2 | An absolutely positioned child of a grid (or table, or grid lanes) container is out of flow and positioned against its containing block; it no longer occupies a grid cell. `grid-v1.md` section 7 is updated. | test in slice 5; corpus case marked D2 |
| D3 | Grid lanes exists. | slice 9 |
| D4 | A `display: contents` host inside a grid is flattened: the host has no box and its children are the grid items. The old engine gave the host a grid cell and zero-sized its children. Owner-decided 2026-12-20 (issue #1851); `contents_in_block_and_grid` re-recorded, no other case changed. | corpus `contents_in_block_and_grid`; `layout_context_grid` |

If the corpus or a golden depends on the old D1 or D2 behavior, the slice stops and the owner is
asked; it is not decided by the implementing agent (section 9, item 2).

## 7. Grid lanes (slice 9)

Grid lanes is the fourth context and the first thing built on the layer after parity. Its acceptance
is that it needs **no new mechanism**: it uses `compute_child_layout` for item intrinsic sizes and
for placement, the cache, and the dispatcher's absolute handling.

- **Algorithm.** Columns (lanes) come from the existing track list (`grid-template-columns`,
  `repeat(auto-fill/auto-fit, ...)`, `gap`, `column-gap`); the track-sizing code of `GridContext`
  is shared for the lane axis. Each item is measured with `{mode: ComputeSize, known.w: lane
  width}` through the dispatcher (a real intrinsic block size for that width, one measure per
  item, cached and reused by the placement pass), then placed in the lane whose current end is
  smallest (ties: the earliest lane), item order following `order` and source order. The
  container's block size is the tallest lane end. There is no settle loop and no second layout pass.
- **Spelling (owner, 2026-12-16).** `display: grid-lanes`: the CSS Working Group renamed the
  feature from "masonry" to "grid lanes" and moved it to its own `display` value (section 9, item
  7). The old `grid-template-rows: masonry` form and `display: masonry` are not accepted: a distinct
  value maps to a distinct context (decision 4), and an unknown value gets the existing
  unsupported-value diagnostic.
  The property rows go into `stylesheet-property-status-v1.md`.
- **Out of scope** for the first grid lanes slice: spanning items across lanes (`grid-column: span n`
  is accepted for `n = 1` and treated as 1 above that, with a diagnostic), subgrid, and lane
  `dense` packing.
- **Acceptance.** Lavapipe goldens for: equal-height items, mixed heights, `gap`, auto-fill
  lanes, a grid lanes container inside a grid track and a grid inside a grid lanes item (the nesting
  that the old track model could not do), an absolute child; `grid_lanes_layout` unit tests; the
  docs (`grid-v1.md` or a `grid lanes-v1.md` spec, stylesheet property rows, docs index).

## 8. Freeze list, coordination and what waits

**Freeze (effective when this ADR merges).** Until the swap merges, nothing new lands in: the
Yoga adapter (`layout_style.*`, `layout_length.*`, `layout_cold.*`, `layout_measure.*`,
`layout_retained*`, `layout_block_fill.cpp`, `layout_font_size.cpp`, `layout_yoga_counters.cpp`),
the grid and table engines (`grid_*`, `table_*`, `anonymous_table.*`), `third_party/yoga`
(no patch 18, no perf patches), `yoga_counters.hpp`, and the `LayoutYoga*` perf counters. Allowed:
a fix for a red `main` or a correctness bug reported with a corpus test, which must then also be
carried to the branch by the same author (the PR says so); changes to files this ADR keeps
(scheduler, signature, read model, observers, container-query tracker, `apply_layout`, pixel snap,
damage) that do not depend on Yoga types; style-engine changes that add a longhand to the computed
style without making layout read it. A new layout feature (a new property that layout reads, a new
`display` value) is written against the branch's `LayoutContext` once slice 2 exists, or waits.
The farm coordinator labels the issues below `blocked: layout-contexts`.

**What waits on this ADR or on the swap.**

| Issue | Why |
|---|---|
| [#1851](https://github.com/thnak/Tessera/issues/1851) itself | slices 1 to 9; `Closes #1851` only on the last slice. |
| [#1093](https://github.com/thnak/Tessera/issues/1093) table height excluding captions, percentage padding in caption width, column borders | table engine work lands on `TableContext` (slice 6), not on the old seam. |
| [#1809](https://github.com/thnak/Tessera/issues/1809) `layout-animation` (FLIP) and [#1320](https://github.com/thnak/Tessera/issues/1320) animating layout properties | read layout results through `LayoutReadModel`, which does not change, so they are not blocked; but they must not add a Yoga-side hook, and "budgeted size animation" re-layouts through the dispatcher once it exists. |
| [#1380](https://github.com/thnak/Tessera/issues/1380) virtual list item sizes | may use the measure-only run after the swap; until then unchanged. |
| grid lanes | slice 9; the spelling question is closed here: `display: grid-lanes`. |
| `float`, `clear`, multi-column, subgrid | stay out of V1 (`stylesheet-v1.md`); a new context can add them later. |

Order against the other structural refactors: the platform layer (#1853) and the frame graph
(#1854) land first, per AGENTS.md; this refactor touches neither, so slices 1 and 2 may be written
in parallel with them, and only the swap waits for a quiet window on `main`.

## 9. Open questions resolved conservatively

The issue is silent or ambiguous on these. Each took the narrowest reading that keeps the owner's
decisions intact; each is cheap to reverse, and the owner can overrule any of them in the PR.

1. **Type names.** The issue's `LayoutInput`/`LayoutOutput` clash with the public scene-side
   `LayoutInput`. Read: the new types are `ctx::ContextInput`/`ContextOutput`; the old record
   keeps its name. A later rename of the old one is a mechanical follow-up, not part of this.
2. **Intended deltas versus "byte-identical".** D1 (grid-in-grid) and D2 (absolute in grid) are
   behavior changes the issue itself asks for, and goldens must stay byte-identical. Read: they are
   allowed only where no existing golden or corpus case depends on the old behavior; where one does,
   the work stops and the owner decides. No third delta is allowed.
3. **Block.** "Native flex and block contexts" could mean real CSS block layout (margin
   collapsing, floats, inline formatting). Read: block reproduces today's behavior (a column flex
   container with block fill, no margin collapse, no floats) because byte-identical goldens require
   it. CSS block semantics beyond that would be a separate decision and PR after the swap.
4. **"Not slower" and noise.** Read: the baseline is the slice-1 median on the same machine, the
   tolerance is the larger of 2 percent and the baseline's own spread, and a number inside the
   tolerance is recorded in the PR rather than hidden.
5. **Integration branch versus "one landing per PR".** Decision 3 forbids two paths on `main`, so
   slices 2 to 8 cannot each land on `main`. Read: one long-lived branch, merged once; slices 0
   and 1 (docs and a test-only corpus) land on `main` first because they add no path; Yoga's
   removal (slice 8) is a separate PR right after the merge, with the oracle kept in the test tree
   for that one cycle. The owner may prefer the removal inside the same merge; it changes nothing
   else here.
6. **`cq*` units in tracks.** The one-resolver design makes it possible for grid and table
   lengths to accept `cq*`, which they cannot today. Read: not enabled; parity first, and it is a
   stylesheet decision.
7. **Grid lanes spelling.** The issue offers `grid-template-rows: masonry` or `display: masonry`
   and asks the ADR to record one. **Decided by the owner (2026-12-16):** the feature is "grid
   lanes", spelled `display: grid-lanes`, a distinct value mapping to the fourth context
   (`GridLanesContext`). The issue's "masonry" wording is the earlier name. Neither masonry spelling
   is accepted (section 7).
8. **Design note timing.** The issue lists the design note `layout-contexts.md` in the ADR's
   scope. Read: this PR is the ADR only (the task of the first PR is a docs change with no
   unreferenced file), and slice 2 writes the note with the interface, where the details are
   settled against real code.
9. **Scope of counters.** The issue says per-context counters replace `yoga_counters`. Read: the
   four perf counters become the four of section 3.7, and the arena statistics become store
   statistics; the benchmark budget file is renamed in slice 7 with the numbers unchanged.

## 10. Consequences

Good:

- One nesting path and one cache for four algorithms; the grid-in-grid limitation and the
  per-item Yoga root are gone; absolute positioning is implemented once and right for grid.
- The retained tree, the cold tree and the pool/compactor stop mirroring a foreign node model:
  about 4,000 lines of adapter and about 12,000 lines of vendored fork are removed (the new
  contexts add more than the flex part's share, so the net saving is smaller; measured at slice 8
  and written in the PR).
- Grid lanes becomes an addition, not a rewrite. The wasm artifact loses Yoga.
- A path to a public custom layout API exists without committing to one.

Costs and risks:

- **Reimplementing flex to byte-identical results is the largest risk.** Mitigation: a corpus
  recorded before anything changes (slice 1), a live Yoga oracle with a randomized differential
  until the swap, and exact equality after snapping as the gate; the flex slice is first among the
  contexts so the risk is retired early or the branch is abandoned cheaply.
- **Losing the 17 patches' gains.** Mitigation: section 6.1 turns each into a counter or a
  fuzz test before the swap; a gate failure is a stop.
- **A long-lived branch drifts from `main`.** Mitigation: the freeze list, the coordinator label,
  daily rebases, and every non-layout change flowing through unchanged files. If `main` gains
  a layout fix during the freeze, it is carried by its author.
- **Undocumented Yoga behavior the goldens depend on** (errata modes, rounding order, baseline
  edge cases). Mitigation: the "errata we keep" table; unexplained diffs are investigated, never
  epsilon-ed.
- **Two operating-system lanes for a gate.** The Linux build box is not available today; the gate
  reads the CI lanes and the Windows build, and the goldens are lavapipe/CPU only.
- **Size.** The swap PR will be far above the usual landing size; section 4 is the justification
  and the slice commits are the review path.

## 11. Alternatives considered

1. **Keep Yoga and add a nested-sizing hook for grid and grid lanes.** Fixes nothing structural (three
   caches, two nesting paths) and grid lanes would still need a settle loop. Rejected by the owner.
2. **Patch the seam: make grid report intrinsic sizes to Yoga more carefully.** Addresses the
   documented limitation but not the per-item roots, the absolute rule or grid lanes. Rejected.
3. **Old and new engines side by side behind a flag, migrating context by context on `main`.**
   Two paths on `main`, doubled goldens and a long tail where nothing is deleted. Rejected by
   decision 3.
4. **A public custom layout protocol now.** The issue's first version. Rejected: no app needs it
   yet, and a public interface freezes the one this ADR expects to change (decision 5).
5. **A full CSS block formatting context now (margin collapse, floats, inline layout).** Breaks
   byte-identical goldens and is a larger project; see section 9, item 3.
6. **Adopt Taffy as a dependency.** It is Rust; Tessera links C++ statically with no Rust toolchain
   in the build. Its design is adopted (section 1) rather than its code.

## 12. Follow-up

1. Merge this ADR; add the row to the decisions index (done in this PR); the farm coordinator
   applies the freeze (section 8).
2. Slice 1 (parity corpus and baselines) is the first implementation PR and is independent of any
   engine file. It landed as a test-only corpus; see
   [`layout-parity-corpus.md`](../docs/design/layout-parity-corpus.md).
3. The integration-branch reading (item 5) is confirmed by the owner (2026-12-16): slices 2-7 on one long-lived branch merged once; Yoga removal is the next PR. (The grid lanes
   spelling was decided on 2026-12-16, section 9 item 7.)
4. Slice 2 writes [`docs/design/layout-contexts.md`](../docs/design/layout-contexts.md) (interface, cache slots,
   dirty integration, rounding, the plug-in points of section 3.8, the "errata we keep" table).
5. After slice 8: ADR-005 gets "Superseded in part by ADR-143" (Yoga), ADR-096 gets "Superseded by
   ADR-143", ADR-079's table engine note names `TableContext`.
