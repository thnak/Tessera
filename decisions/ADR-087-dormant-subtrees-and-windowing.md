# ADR-087: Dormant subtrees and automatically windowed lists

- Status: **Proposed**, gated on measurement (see [Measurement gate](#measurement-gate)). Slices 0, 1 and 6
  are implemented (see Implementation notes); windowing (slice 4) is specified by Amendment 1 and not
  built; the owner decides after the numbers are in.
- Date: 2026-12-02
- Amends: [ADR-080](ADR-080-conditional-instance-keeps-state.md) (a kept-alive branch also keeps its
  retained caches, so showing it again is not a rebuild), [ADR-018](ADR-018-dirty-rendering-and-frame-pacing.md)
  (a node can be dormant: outside every pass until woken). Slice 1 is amended by [ADR-125](ADR-125-born-parked-rows.md) (a row never laid out parks before it is styled; placeholder sizes; scroll anchoring on a wake).
- Related: [UI virtualization v1](../docs/specs/virtualization-v1.md) (the data-source model this
  reuses), [ADR-089](ADR-089-structure-journal.md) (structural changes), [ADR-088](ADR-088-build-time-style-resolution.md),
  [ADR-085](ADR-085-typed-style-values.md), issues #735, #1285, PR #1281 (`samples/guibench`),
  [scroll-and-gestures-v1.md](../docs/specs/scroll-and-gestures-v1.md),
  [accessibility-v1.md](../docs/specs/accessibility-v1.md).
- Terms: a node is **realized** when it exists in the scene graph with its subtree
  (virtualization-v1). A subtree is **dormant** when it exists but takes no part in style, layout,
  paint, hit testing or the accessibility tree; it keeps a cached size. A subtree is **woken** when it
  stops being dormant. **Windowing** is realizing only the items of a list near the viewport. The
  **live count** is the number of nodes the per-frame passes visit.

## Context

### What the measurements say

[ADR-089](ADR-089-structure-journal.md) records the `samples/guibench` probes. The cost of every
structural interaction follows the number of nodes in the scene, not the size of the change:

| Probe (median ms) | 30 rows (558 elements) | 300 rows | 3,000 rows (33,228 elements) |
|---|---|---|---|
| click export (opens a 3-item menu) | 2.2 | 6.9 | 88 |
| click a status filter | 2.1 | 6.4 | 86 |
| key that hides every row | 1.7 | 3.5 | 43 |
| page switch to Messages | 1.9 | 10 | 126 |
| page switch back to Overview | 4.0 | 18 | 206 |

Two things in this table are not addressed by [ADR-089](ADR-089-structure-journal.md). A page switch
replaces thousands of nodes, so a journal that patches a few changes still has thousands of records.
And the work for rows nobody can see is the same as for rows on screen. At 3,000 rows about ten rows
(a few hundred elements) are in the viewport.

Memory points the same way. Idle resident memory is 87 MB at 558 elements and 274 MB at 33,228, so
the 32,670 extra elements cost about 187 MB, roughly 5.7 KB each. That is a rough figure (resident
memory includes allocator slack and caches), but it says each element carries far more than its node
record: the style entry, the retained Yoga node, the layout box, the accessibility node and the
paint cache each add to it, and each whole walk pays cache misses over all of it.

### What the framework already has

- A keyed **virtual list** with a data source, recycling, scroll anchoring, focus and accessibility
  for unrealized items ([virtualization-v1.md](../docs/specs/virtualization-v1.md), `src/ui/virtual`,
  IR node kinds `VirtualList` and `VirtualGrid`). The author must choose it. A `.map` over an array
  inside a scroll container builds every item.
- **Keep-alive branches** ([ADR-080](ADR-080-conditional-instance-keeps-state.md)): codegen builds
  every branch once and attaches or detaches it by condition. A page switch attaches a detached
  subtree of thousands of nodes; every cache sees them as new, because the style tree, the layout
  input and the paint caches drop what is detached.
- Per-subtree skip for **paint** (a cached subtree box rejects a whole subtree, #735 slice C).
  Nothing equivalent exists for style, layout or the accessibility tree.
- `content-visibility` and `contain-intrinsic-size` are not registered properties.

## Decision

Make the number of nodes the passes visit independent of the number of nodes that exist, at two levels.

### 1. Dormant subtrees: `content-visibility`

Register `content-visibility: visible | auto | hidden` and `contain-intrinsic-size` with their CSS
meaning, and give `Node` a dormant bit (kept with the existing input-policy bits).

A dormant subtree:

- is skipped by the style, layout, paint, hit-test, focus and accessibility passes: the walks stop at
  the dormant root, as the paint cull already stops at a culled subtree;
- keeps its last computed style and last layout result, validated by a stamp (section 3), so waking
  it does not recompute what did not change;
- occupies its **intrinsic size**: the last measured size, else `contain-intrinsic-size`, else a
  constant estimate;
- pauses animations and transitions inside it (they resume on wake; a finishing animation is
  completed, not lost);
- accepts state writes. A change to a dormant node marks the subtree dirty at its root and nothing
  below, so a service updating thousands of dormant rows costs a mark per row, not a restyle.

`auto` wakes a subtree when it intersects the viewport of its nearest scroll container plus a margin
(the overscan of virtualization-v1, default one viewport), and makes it dormant again when it leaves
the margin. `hidden` is dormant until the author changes it. A wake is decided in the frame
**before** layout, from the scroll offset and the cached sizes, so no frame paints a dormant region.

A wake that changes a subtree's size from its intrinsic size shifts the content after it. The
scroll-anchoring rule of virtualization-v1 section 6 applies: the anchor is kept and only the suffix
shifts.

### 2. Automatically windowed lists

The compiler lowers an eligible `.map` to the existing virtualization machinery instead of building
every item:

- **Eligible**: the `.map` is a child of a scroll container, over a state array or observable, each
  item has a `key`, and the item's state is held in the keyed item-state store, not in the node.
  Eligibility is decided at compile time and a list that is not eligible gets a diagnostic
  (`TESSERA_WINDOWING_INELIGIBLE: <reason>`) naming the reason, not a silent fallback.
- **Lowered to**: the IR `VirtualList` of virtualization-v1 section 10, with `windowing: auto`: below a
  threshold (default 64 items, a tunable) every item is realized, so a short list is the list the
  author wrote; above it only the window and overscan are.
- **Opt out**: `windowing="off"` on the list, for the cases that need every node (and for measurement,
  see below).
- **Semantics are the list's**, not the window's: the collection reports its full size and each
  item's index to the accessibility tree (`collection_semantics`), `:nth-child` and `:last-child`
  evaluate against the logical index, keyboard navigation moves by index and asks the collection to
  realize the target (`ensure_realized(index)`), and `scrollIntoView` by key works on an unrealized
  item.
- **Size**: until an item is measured it contributes the template's size when the template has a fixed
  main-axis size, else the 32 px estimate of virtualization-v1.

### 3. Kept-alive branches keep their caches

A branch detached by [ADR-080](ADR-080-conditional-instance-keeps-state.md) is not discarded by the
caches. Its style entries, layout result and paint draw list stay, each stamped with the generation
of the inputs it depends on (stylesheet and theme generation, viewport and safe area, and the
parent's constraint). Reattaching it is one `Insert` record in the [ADR-089](ADR-089-structure-journal.md)
journal carrying the stamp. If the stamp is current, the subtree is spliced in without a restyle or
a relayout and is dormant or woken by the same viewport rule as any other. If it is stale, only the
stale part is recomputed. A branch that is large and rarely shown is made `hidden` while detached so
it costs nothing per frame; its memory is the price [ADR-080](ADR-080-conditional-instance-keeps-state.md)
already accepts, reduced by [ADR-085](ADR-085-typed-style-values.md) and [ADR-088](ADR-088-build-time-style-resolution.md).

### 4. What this ADR does not decide

Nodes of dormant subtrees still exist (level 1 saves the per-frame passes, not the memory of the
nodes). Level 2 (lazy realization, section 2) does not build them. A third level, building a
non-list subtree lazily on its first wake, is possible with the same stamp and is left to a follow-up
when level 1 and 2 are measured.

## Alternatives considered

1. **Author-chosen `VirtualList` only (today).** It works and is the right tool when the author
   knows the list is large. It does nothing for the author who writes `.map`, for a page switch, or
   for a list that is long on one device and short on another. The gui-bench `app` scenario is written
   the idiomatic way a React author would write it, and that is the code that has to be fast.
2. **Dormancy without lazy realization (level 1 only).** Removes the per-frame passes over unseen
   nodes but still builds and stores every item, so a page switch still allocates thousands of nodes
   and memory stays at 5.7 KB each. Kept as the first slice because it is smaller and independent of
   the compiler; not the end state for lists.
3. **A scene-wide frustum cull in every pass.** Each pass would test every node against the
   viewport, which is the whole walk this ADR removes.
4. **Tile-based retained rendering.** A GPU-side idea that does not touch the CPU cost, which the
   measurements show is the limit (Nsight Systems: the busiest frame of every probe is 0.4-5.8 ms of
   GPU against 43-206 ms of CPU).

## Consequences

- At 3,000 rows the live count is near that of the 30-row scene, so the figures in the 30-row column
  are the prediction, to be verified by the gate. That is a prediction from the measured scaling, not
  a result.
- A short list or page is unchanged: the threshold keeps it fully realized, and `windowing="off"`
  restores today's behaviour exactly.
- Behaviour that depended on every node existing changes in defined ways: find-in-page and automation
  look up by key through the collection; a selector that depends on siblings or on `:has` over a
  windowed list evaluates over the logical list, not the realized window (see the open questions).
- **gui-bench measures real elements.** The `app` scenario requires non-virtualized rows, so numbers
  compared with other frameworks are taken with `windowing="off"` and level 1 off. The windowed
  figures are reported separately, as a product capability, and are not presented as the like-for-like
  result.
- A dormant node's animations pause: a looping animation inside a dormant subtree does not keep the
  frame loop awake, which also helps the idle-power rule.

## Measurement gate

Accept only when all of these hold; repeat on Linux GCC before the ADR is accepted.

1. **Probes at 3,000 rows with windowing on** (`guibench --bench`, median of 15): export, compare,
   filter, key-search and both page switches at or below 8 ms; hover, wheel and live tick not slower
   than the table above; scroll costs O(visible), checked at 300 and 30,000 rows.
2. **Equivalence.** Pixel equality: a windowed list and the same list with `windowing="off"` render
   identically at a series of scroll offsets (goldens on lavapipe), including after a wake that
   changes a size and with sticky headers.
3. **Semantics.** The accessibility snapshot of a windowed list reports the full set size and the
   correct position for each realized item and matches the unwindowed list for the realized range;
   keyboard navigation reaches every item by index; `scrollIntoView(key)` works for an unrealized
   item.
4. **No lost work.** A dormant subtree's pending animation completes on wake; a state write to a dormant
   node is visible after wake; the item-state store round-trips state across a scroll.
5. **Memory.** The resident-memory slope per element (the 5.7 KB above, measured the same way) and the
   realized node count are recorded; `check_memory_budget.py` pins the node and per-list budgets.
6. **Reattach.** Showing a kept-alive branch whose stamp is current performs no restyle and no layout
   (counters), and one whose stamp is stale recomputes only what changed.
7. **Diagnostics.** An ineligible list produces `TESSERA_WINDOWING_INELIGIBLE` with its reason at
   generation time.

## Migration slices

| # | Slice | Depends on | Risk |
|---|---|---|---|
| 0 | `--bench` probes at 300, 3,000 and 30,000 rows; resident-memory slope as a recorded metric | none | low |
| 1 | `content-visibility`, `contain-intrinsic-size`, the dormant bit; style, layout, paint and hit-test skip; wake from scroll offset | 0 | high |
| 2 | Accessibility and focus for dormant subtrees; animation pause and resume | 1 | high |
| 3 | Stamps on detached branches; reattach as one journal record | 1, [ADR-089](ADR-089-structure-journal.md) slice 1 | high |
| 4 | Replaced by [Amendment 1](#amendment-1-2026-12-04-windowing-against-an-ancestor-scroller), slices 4a to 4f | 1 | high |
| 5 | Logical-index selectors (`:nth-child`) over a windowed list; uniform-size inference | 4 | medium |
| 6 | Build a conditional component instance on its first show (React's mount timing); later: author options | none | medium |

## Open questions for the owner

- **Default.** Is `windowing: auto` on by default above the threshold, or opt-in per list? On by
  default is what makes the idiomatic `.map` fast; opt-in is the conservative start.
- **Threshold.** 64 items, or based on realized cost (measured per item)?
- **Siblings and `:has`.** For a windowed list, may a rule that depends on sibling count or on a
  descendant of an unrealized item be unsupported (a diagnostic), or must it be evaluated over the
  logical list?
- **Accessibility of dormant content.** Expose dormant sections as collapsed landmarks, or omit
  them until woken (as browsers do for `content-visibility: auto`)?
- **Estimates.** Is a wrong estimate acceptable to correct on wake with anchoring (a visible shift
  below the fold), or must a template with variable height require `contain-intrinsic-size`?

## Implementation notes

### Slice 0 and slice 1 (2026-12-04)

Slice 0 is the `bench-memory` line and the size table in
[perf-adr-085-089-baseline.md](../docs/design/perf-adr-085-089-baseline.md): the marginal cost is about
2.9 KB per node (the 5.7 KB above divides the whole process, with its 148 MiB floor, by elements), and an
idle frame costs about 26 ns per node.

Slice 1 differs from the text above in how a dormant subtree is represented, which is what made it
small enough to land:

- **Parking, not a flag the walks test.** `Node::park()` keeps the children owned and in `children()`
  (generated code indexes and mutates them) and sets one bit; `Node::live_children()` returns the
  empty list while it is set, and the 30 whole-scene walks (style capture and sync, layout input,
  layout apply, damage, paint, hit test, accessibility, focus, scroll, animation bridge, the dirty
  pass) iterate that. A walk that was missed only costs time, because it sees a node with its children
  where the others see none, never a dangling one.
- **The node itself is not dormant**, its children are. A parked node styles, lays out and paints as an
  empty box, which is CSS `content-visibility: hidden` size containment, so no pass needs a "dormant
  root" case. The size it keeps is a rewritten border-box `height` (`Dormancy::shape_style`), shared by
  equal rows so the layout's per-style template still applies.
- **Journal.** Parking journals a `Remove` per child and unparking an `Insert`, so every cache that
  already follows the structure journal (style tree, layout input, retained layout, read model) drops or
  rebuilds the subtree with no new mechanism. A write below a parked node marks nothing above it
  (`mark_dirty` stops at the parked node); unparking marks the subtree dirty.
- **Wake is after layout.** `Dormancy::update` compares each `auto` node's committed box with its nearest
  scrolling ancestor's box grown by one scrollport on every side, and the frame's window loop (which
  already re-lays out after a virtual list moved a window) runs another round when something woke or
  parked. A woken subtree is not visited in the pass that woke it: it has no layout yet.
- **Not decided here, and not done:** accessibility of parked content (it is omitted until woken, as
  browsers do), animations inside a parked subtree (not sampled while parked; a running one resumes on
  wake, and one that should have finished does so on the first sample), focus on a parked node (not
  reachable), `content-visibility` set by an inline style (the pass reads the stylesheet only), an
  `auto` row whose width changes while parked (it keeps its old height until woken), and a parked node
  whose entry expired (4,096 passes without a visit) while detached, which re-measures from its collapsed
  box.

Result (slice 1): the heavy probes at 3,000 rows fall by 2.4 to 5.7 times (filter 239 to 99 ms, sort 203 to 88,
search 309 to 126, page switch 342 to 60) and none reaches the gate; see the baseline note for the
remaining per-row cost, which only slice 4 removes.

### Slice 6 (2026-12-04): a conditional instance is built on its first show

Slice 6 as first written ("build a non-list subtree lazily on its first wake, with the stamp") assumed the
compiler would decide to build late on its own. It does not need dormancy or stamps, and it should not
decide alone: ADR-080 gives a hidden branch a lifetime, and an author may rely on its effects having run.
The order of work is React first, then Tessera's own options:

1. **React's rule is the default.** A conditional's subtree does not exist until its condition first
   holds. This is what React does, so no new syntax is needed, and the only difference left from React is
   what ADR-080 already records: a hidden branch is kept, not destroyed. Implemented for the conditional
   component instances that are safe to build late ([compiler-node-state.md](../docs/design/compiler-node-state.md)
   section 2.1); a bare element branch has node-pointer updates in the owner's passes (text, metadata,
   events) that would each need a guard, so it stays eager. A page that is a component of its own, which
   is also the idiomatic split, gets the saving.
2. **Author options** (built, same day): `mount="eager"` on the conditional instance builds it with its
   owner (the first switch is instant, the memory is paid at start-up), `mount="idle"` builds it from the
   owner's `UpdateTicket::idle` hook when the scene is quiet (instant first switch and no start-up cost, the
   memory is paid a moment later), and `<Activity mode={m}>` is React 19.2's name for the keep-alive state
   this engine already has: its element children are conditional branches on `m === "visible"`.
   `mount="lazy"` is the default spelled out. Pre-init does not reduce memory; lazy does. Idle runs one
   branch per turn from the window loop's settled branch (`UpdateScheduler::run_idle`), then returns to
   the top of the loop so input is handled between units; a branch is not sliced, so one very large branch
   is one hitch while the scene is otherwise quiet. An option on an instance that is not eligible for lazy
   building (slot children, behaviors, a form role, size observation, a context it reads) is ignored: the
   instance is built eagerly, which satisfies all three.

Measured on guibench at 3,000 rows (one page of the three each time; 3 runs, same box, old and new binaries
alternated; `OverviewPage` and `MessagesPage` are components, both pages render pixel-identically, md5 of
three captures equal):

| | before | after |
|---|---|---|
| resident at rest | 282 MiB | 266 MiB (-16 MiB, -5.6%) |
| peak resident (`time -v`) | 285 MiB | 269 MiB |
| nodes attached at rest | 48,389 | 48,391 |
| first show of Messages (warm-up iteration) | 259 to 303 ms | 299 to 315 ms (+35 ms: the build moved here) |
| page switch to Messages, steady state (median of 15) | 74.7, 76.7, 73.7 ms | 78.5, 77.0 ms (equal within the box's noise) |
| process start to 3 frames | 0.96 to 1.03 s | 1.00 s |

Two things this table says. The saving is the memory of the 3,000 message cards that were built and never
shown: about 21,000 detached nodes at about 0.75 KB each (a detached node costs a `Node`, its paint data
and strings, not the 2.9 KB of an attached one that also holds style, layout and accessibility state).
That is smaller than the 46 MB of aligned allocations heaptrack attributed to nodes, because most of those
belong to the attached Overview. And the cost moves, it does not disappear: the first visit pays the build
(+35 ms here), which is what option `idle` would hide at the price of the memory.

Memory is better read from the live heap than from the resident set: the allocator keeps about 38 MiB of
freed memory resident, and a branch built later reuses it, so the resident set did not move when the idle
build ran. Live heap in the real window loop (`mallinfo2`, the `heap_in_use_mib` field of the bench
line): eager 217.3 MiB, lazy 200.9, and with `mount="idle"` 217.3 again once its one idle turn had run
(the branch then holds 27,002 nodes), with the resident set at 260 MiB in the lazy and the idle runs and
278 MiB in the eager one.

A trap found on the way: a page component's host node is a flex item of the scroller, and with the default
`flex-shrink: 1` the scroller re-measured the whole page to resolve the shrink (the steady switch went from
75 to 83 ms). The page hosts are styled `flex-shrink: 0` in `cards.css`, which restored the old time.

## Amendment 1 (2026-12-04): windowing against an ancestor scroller

Status: **Proposed**, owner chose this direction (slice 4 below is replaced by 4a to 4f).

### Why the original eligibility does not reach the case it was written for

Section 2 above windows a `.map` that is a direct child of a scroll container, by lowering the pair to a
`VirtualList`, which owns its scroll offset. The code this ADR was written for is not shaped like that.
In `samples/guibench` the orders rows sit in a `.card.table` View and the messages in a `.feed` View,
and both are inside the page's one `Scroll`. A React author writes a list inside whatever box the design
needs, and the scroller is somewhere above it, often in another component. Lowering such a list to a
`VirtualList` would add a second scroller and change the layout, so section 2 would leave it ineligible
and the measured cost (the per-row work of ADR-087 slice 1's remaining column) would stay. This amendment
windows the list **against the viewport of its nearest scrolling ancestor**, and leaves the node tree as
the author wrote it.

### Decision

A `.map` over a keyed list becomes a **windowed list**: the item table realizes a contiguous index range
`[lo, hi)` of the logical list, and the rest of the list is two **spacer** nodes that keep the parent's
geometry.

```text
parent (flex column, gap g)
  spacer_before   height = sum(h[i] for i < lo) + (lo - 1) * g       absent when lo == 0
  item[lo] ... item[hi - 1]                                          realized rows, keyed
  spacer_after    height = sum(h[i] for i >= hi) + (n - hi - 1) * g  absent when hi == n
```

The parent's own gap separates a spacer from the first or last realized row, so the offset of row `lo` is
`sum(h[i] + g for i < lo)`, exactly where the unwindowed list would put it. A spacer is a generated View with an
inline `height`, no paint, `aria-hidden`, and it takes no part in hit testing or focus.

**Range.** The range is a pure function of the committed layout, decided after layout in the post-layout
`UpdateTicket::sync` hook (the one virtual lists already use, `host_settle.cpp`, bounded at four rounds per
frame):

```text
origin  = the list parent's content-space top (from the committed box of the first realized row or
          spacer_before, plus the scroller's scroll offset)
window  = [scroll - overscan, scroll + viewport + overscan]   (overscan: ui.virtualListOverscanPx)
lo, hi  = ItemGeometry::visible_range(window - origin)
```

`virtualization::ItemGeometry` (the Fenwick prefix-sum index of virtualization-v1 section 4) is reused as
is: `item_offset`, `total_extent`, `visible_range` and `refine_measure`. A row's size comes from its
committed box once it is realized and replaces the estimate (`refine_measure`), so only the suffix after
it shifts. A change of range realizes the entering rows and releases the leaving ones through the same
keyed reconcile `apply_list` already runs, restricted to `[lo, hi)`, so reuse by key, the journal records
and every cache that follows them (ADR-089) behave as for any list edit. The hook returns true, and the
host re-lays out in the same frame.

**Sizes.** There is no per-item guess. Before the first layout the list realizes its first `kInitialRows`
(a constant, 16) so that something is measured; the estimate for every unmeasured row is then the
**measured height of the first realized row**, a deterministic function of the data and the layout.
`contain-intrinsic-size` on the row's class, when the stylesheet has one, replaces that estimate (it is
what the author already writes for `content-visibility`). A row measured before the scroll anchor that
differs from its estimate shifts the scroll offset by the same delta (`virtualization::reanchor_scroll`,
virtualization-v1 section 6), written to the scroller through the same scroll API a `VirtualList` uses.

**Where it applies.** Windowing is decided at **run time** from the committed layout, and falls back to
realizing every row, never to an error, when any of these does not hold, each counted in
`perf::Counter::windowing_fallback`:

1. the list's parent is not a flex column with the default `flex-wrap` and `justify-content` (a row,
   wrapping or grid layout has no prefix-sum geometry; a grid is a `VirtualGrid`);
2. no scrolling ancestor is found (the list is not inside a scroller, or is in a dialog that sizes to
   its content);
3. the list has at most `ui.windowedListThreshold` items (default 64, a tunable), so a short list is the
   list the author wrote;
4. the scroller's viewport has no extent yet.

**Compile-time eligibility** (the compiler decides what a row is allowed to be, because that is where run
time cannot recover). A `.map` is windowed when it has a `key` and none of the following holds; if one
holds it is not windowed and generation reports `TESSERA_WINDOWING_INELIGIBLE: <reason>` as a note, not
an error:

- the row template contains a component instance whose component declares state, a reducer, an
  animated value, an effect, a ref or a form role (its state would be lost when the row leaves the
  window; the keyed item-state store of virtualization-v1 section 3 holds payloads the component maps
  itself, it does not hold generated component state, so a row that needs it is a `VirtualList` item);
- the stylesheet of the module uses a structural or sibling selector that can match the row
  (`:nth-child`, `:first-child`, `:last-child`, `:only-child`, `:empty`, `+`, `~`, `:has`) and the row's
  class cannot be shown statically not to match it, because those evaluate over the realized siblings
  (slice 5 evaluates them over the logical list; until then this is a rule, not a limitation to find
  out at run time);
- the list is not the only dynamic child that can change the parent's main-axis content between it and
  a scroller in the same component (a sibling conditional above it is fine: the origin is read from layout,
  not computed).

**Author control.** `windowing="off"` on the parent element keeps every row (and is what like-for-like
comparison with other frameworks uses, see Consequences). `windowing="on"` on the parent element accepts
the state loss of the first rule above (a row's component state resets when it leaves the window, as it
does in react-window) and skips the threshold. The default is `auto`: windowed above the threshold when
eligible. The attribute applies to every `.map` child of that element and lowers to a flag on the loop
node (additive in the IR, like `mount`).

### Semantics a windowed list keeps

- **Order and identity** are the logical list's. Rows are keyed, a reorder or filter changes which keys fall
  in `[lo, hi)`, and a key that stays in the window keeps its node.
- **Accessibility.** The parent reports the full set size and each realized row's position to the
  accessibility tree (`collection_semantics`, the same record a `VirtualList` uses), so a screen reader
  hears "row 1203 of 3000", not "row 4 of 31".
- **Focus.** The focused row is pinned: it stays realized while it has focus, whatever the range says.
  Moving focus by keyboard to a row outside the window realizes it first (`ensure_realized(index)`), and
  `scroll_to_key` of a row outside the window works through the geometry like a `VirtualList`'s. Slice 4e.
- **Dormancy composes.** Rows of a windowed list may still carry `content-visibility`: the rows inside the
  window are subject to level 1, the rows outside do not exist.

### What this does not decide

- Windowing a **grid** or a wrapping layout (a `VirtualGrid`), and windowing against a **horizontal**
  scroller: the geometry is the same with the other axis, left to a follow-up once the vertical case is measured.
- A list **inside a list row** (nested windows): the inner list sees the outer row's scroller. The first slice
  windows the outermost eligible list only.
- Recycling rows' nodes through a pool (`NodeRecycler`): rows are built and released by the keyed reconcile.
  A pool is an optimization to take after measuring the build cost of a row entering the window.
- The O(N) key hash of a data change (`apply_list` hashes the key list before it reconciles). It is cheap
  against building nodes, and is the next cost once nodes no longer dominate.

### Risks, stated

- **Layout feedback.** The range depends on layout and layout depends on the range. The loop is bounded
  (four rounds) and a spent budget asks for another frame, so a scroll can show spacer for one frame when
  rows enter faster than they can be measured. Overscan of one viewport is the margin; the gate below
  measures a fast fling, not a slow scroll.
- **Estimates are wrong for variable rows.** A wrong estimate is corrected on realization with anchoring, which
  is a visible shift only if the anchor row itself changed size. A list whose rows differ widely (a feed with
  images) will show a scrollbar thumb that moves as rows are measured; `contain-intrinsic-size` on the row
  class is the author's remedy and the note names it.
- **Selectors that depend on the realized siblings.** Covered by the compile-time rule; the diagnostic is
  the only protection until slice 5.

### Measurement gate for this amendment

In addition to the gate above, on Linux GCC and on lavapipe:

1. **Probes.** `guibench --rows 3000 --bench 15` with windowing on: the filter, sort, search, key-search and both
   page-switch probes at or below 8 ms of UI CPU, and the same probes at 30,000 rows within 1.5 times the
   3,000-row figure (the cost is O(window), checked, not assumed).
2. **Equivalence.** Pixel equality, windowing on against `windowing="off"`, at scroll offsets 0, one
   viewport, mid, the bottom, and after a resize, for the orders table and the messages feed.
3. **No jump.** A scripted fling and a scripted scroll to the bottom and back leave the same anchor row at the
   same viewport offset (a unit test over `reanchor_scroll` and a guibench capture).
4. **Counters.** A frame that scrolls within the realized window realizes and releases nothing; the number of
   realized rows stays within the window plus overscan plus the pinned row at 300, 3,000 and 30,000 rows.
5. **Fallback.** Each fallback reason of the list above is exercised by a test and counted.
6. **Accessibility and focus.** The snapshot of a windowed list reports the full set size and the right
   position for each realized row; a focused row survives a scroll away; keyboard focus to an unrealized row
   realizes it.
7. **Diagnostics.** Each compile-time rule produces its `TESSERA_WINDOWING_INELIGIBLE` note, and an ineligible
   list renders as it does today.

### Slices (replace slice 4 of the table above)

| # | Slice | Depends on | Risk |
|---|---|---|---|
| 4a | `WindowedRange`: a pure type over `ItemGeometry` that turns (scroll, viewport, origin, overscan) into `[lo, hi)` and the two spacer sizes; unit tests, no scene | none | low |
| 4b | The scene side: read the nearest scrolling ancestor's viewport and offset and the list parent's content-space origin from committed layout, and write the scroller's offset for anchoring; the fallback checks and their counters | 4a | medium |
| 4c | Codegen: the windowed `apply_list` (reconcile over `[lo, hi)`, spacers, position accounting in `apply_children`) and the `sync` hook; a hand-built IR fixture, runtime tests | 4a, 4b | high |
| 4d | Compiler: the `windowing` flag on the loop node, eligibility analysis, `TESSERA_WINDOWING_INELIGIBLE`; IR, lowering, validation, spec | 4c | medium |
| 4e | Accessibility set size and position, focus pin, `ensure_realized`, `scroll_to_key` | 4c | high |
| 4f | guibench with windowing on; the gate above, recorded in the baseline note | 4d | medium |

**Slice 4c as built (measured on gcc, 1129 of 1129 tests).** The windowed `apply_list` reconciles over
`[lo, hi)` with the same keyed reuse; `sync_windowed_lists()` runs in the ticket's `sync` hook with
`sync_virtual_lists()`. The runtime test stacks the children as a flex column and checks, at four scroll
offsets, that every realized row sits exactly where the full list puts it, that the parent keeps its
extent (7246 px for 200 rows), that the end and the return to the top are right, and that a short list and
a list with no scroller realize every row and bump their counters. Differences from the text above, each
chosen while building:

- A viewport with no extent (a hidden or not-yet-laid-out scroller) keeps the current window instead of
  realizing every row; realizing everything there would undo what dormancy saved. It is the one fallback
  that is not counted.
- A fallback decided from layout (no scroller, not a column) is sticky for the component's life. Re-probing
  on every data change would rebuild the window each time for a list that can never be windowed.
- The anchor is kept inline in the sync hook (the offset of the row at the viewport start before and after
  the measurements, applied with `shift_scroll_y`), not through `reanchor_scroll`, because that function
  works on a `VirtualRange` that a windowed list does not have.
- A data change keeps the measured heights by index (`set_count`); they self-correct as rows realize, and
  an append, the common case, loses nothing. The geometry is sized to the list, not capped at 4096.
- `ui.windowedListThreshold` and the overscan are constants for now (`kWindowedListThreshold` 64,
  `kWindowedOverscanPx` 200, asserted equal to a `VirtualList`'s); the config keys come with 4d.
- A spacer's `height` is an inline style, whose value the node borrows, so the string lives in the list's
  member (the same rule as interpolated styles).
- The IR carries the decision as `loop.windowing` (`auto` or `on`); nothing sets it yet, so no existing
  output changed. Slice 4d sets it.

**Slice 4d as built.** Lowering marks every top-level `.map` `windowing = "auto"` (a list inside a row is
left alone: the outermost list only); the parent's `windowing` attribute turns it `on` or clears it for
`off`. After the whole project is lowered (library components included), `decide_windowing` clears the
mark of a list that cannot be windowed and emits `TESSERA_WINDOWING_INELIGIBLE` as a warning at the row:

- **State** (skipped by `on`): the row holds a component that keeps state, an effect, a ref, an animated
  value, a behavior, a service, a resource or an observable (directly or through the components it
  renders), a text field, or an element a `ref` points at.
- **Siblings** (not skipped by `on`): a scan of every stylesheet of the project finds selectors that read
  the position among siblings or the existence of descendants (`:nth-child` and the other structural
  pseudos, `+`, `~`, `:has`, and any of them inside `:not`/`:is`); a compound that needs a class the row
  never carries is ignored, a row with a dynamic `className` can be any class, and a CSS module's scoped
  name is matched by containment. The scan is deliberately conservative: a false positive only keeps a list
  from being windowed, and the note says which selector.
- The third rule above (another dynamic child above the list) was dropped: the origin is read from layout,
  so nothing there can go wrong at run time.
- The config keys for the threshold and the overscan are not added yet; they come with 4f, where the
  measurement says whether anyone needs to tune them.
- Generated code that uses a list now needs `tessera_virtual` at link time (`tessera_app` has it; three
  test targets gained it).

**Slice 4e as built.**

- **Accessibility.** A realized row of a windowed list carries `aria-posinset` (its 1-based source index) and
  `aria-setsize` (the whole list), written when the window is reconciled. The text lives in a per-slot
  buffer in the list's members, because a node's aria pairs borrow their value. The accessibility builder
  reads the two attributes as a fallback when no `collection_position` source claimed the node, so a
  screen reader hears "row 1203 of 3000"; a hand-written `aria-posinset`/`aria-setsize` on any element now
  works the same way. The spacers are `aria-hidden`.
- **Focus pin.** When the window is about to change, a realized row that is leaving it and holds focus
  (`PseudoState::Focus` on the row or a descendant) stays: the range is stretched to include it
  (`pin_row`), up to `kWindowedPinMaxRows` = 128 rows from the window. The range is contiguous, so a row
  farther away is released instead of realizing everything in between; focus is then lost the way it is in
  react-window. Stepping focus with Tab or the arrows needs nothing more: the overscan has already realized
  the next row.
- **`ensure_list_<n>_row(index)`** returns the row's node when it is realized and otherwise pins the index
  and marks the parent for layout; the next layout realizes it and a second call returns the node (the
  caller then requests focus, and the focus pin takes over). The pin ends when the scroller moves by more
  than a pixel after the row was realized. It is a request over frames, not a synchronous call, because a
  row has no bounds before the layout that follows its creation.
- **`scroll_list_<n>_to(index, align)`** moves the scroller so row `index` sits at `align` (0 top, 1 bottom)
  of the viewport using the geometry (`windowed_scroll_target`), so it works for a row that is not
  realized; false for a list that fell back to every row (the row exists and the ordinary scroll-into-view
  applies) or for an index past the list. Both methods are generated per windowed list, named by the list's
  ordinal like `apply_list_<n>`.
- Deviation from the text above: there is no separate `scroll_to_key`; a key is resolved to an index by the
  author's own data, which the component already holds.

**Slice 4f: measured (Linux GCC, lavapipe, `guibench --bench 15`, main-thread CPU median in ms).**

| probe | before windowing, 3,000 | windowing, 3,000 | windowing, 30,000 |
|---|---|---|---|
| filter | 99 | 10.1 | 31.9 |
| sort | 88 | 10.0 | 32.1 |
| search | 126 | 10.9 | 30.6 |
| page-messages | 60 | 13.8 | 8.1 |
| idle / struct3 | 4.3 / 7.6 | 2.9 / 3.3 | 2.9 / 3.3 |

- **Per-row work is gone.** A filter resolves style for about 500 nodes (12,000 before) and the page switch
  does not grow with N (13.8 ms at 3,000, 8.1 at 30,000).
- **Filter, sort and search still grow with N** (about 3 times from 3,000 to 30,000 rows): the 1.5 times
  gate is not met by those three. A main-thread profile at 30,000 rows puts the growth in the benchmark's own
  model (`publish_orders`: the order and amount text of every order, rebuilt per query, O(N) by
  construction); `apply_list`, `ItemGeometry::set_count` and the key hash are each under 0.2 percent.
- The 8 ms bar is not met at 3,000 rows (10 to 14 ms); what is left is the window's own style and layout
  round plus the data publish.
- **What the first measurement got wrong.** The first numbers were taken with every windowed list stuck on its
  initial 16 rows (a component host has no box of its own, so the probe saw zero boxes and waited): a win
  that measured nothing, found by a blank scrolled screenshot. Fixed: a row is measured and placed through
  `row_surface` (the host's one child when the host has no box).
- **Bugs the screenshots found, all fixed:** (1) a row with no box yet, or a page a conditional detached,
  made the probe decide a fallback for good; both now wait. (2) The scroll anchor was read from the
  estimates, so the first sync after a scroll jumped by their error (thousands of pixels); it is now the
  first realized row that ends below the viewport top, read from the committed layout.
- **Layout-produced content size (new, prerequisite).** The engine had no content size for an ordinary
  scroller (scroll-and-gestures-v1 section 2 listed it as deferred): a `<Scroll>` with plain children
  clamped every offset to 0, windowing or not. `apply_layout` now sets a `Scroll` element's content size
  to the extent of its children (full and incremental apply). Only the `Scroll` element: a
  `VirtualList`/`VirtualGrid` owns its size, and a node whose caller declared one (the harness fixtures)
  keeps it. Padding at the end of the scroller is not included yet.
- **Equality, windowing on against `windowing="off"`** (`guibench --rows 3000`, 1280x800, scripted wheel;
  one wheel notch is 40 px): the **orders table** (fixed-height rows) is pixel-identical at the top, 200 px,
  one viewport, 20,000 px, the bottom (once and settled) and after a resize. The **messages feed**
  (one- and two-line cards) is identical at the top, 200 px, one viewport, after a resize and at the bottom
  after a second scroll. It is not identical at a deep offset reached in one jump, nor at the bottom after a
  single jump: the rows between were never measured, so the estimate decides which row sits at that
  offset and where the end is, and one more scroll corrects it. This is the cost the amendment already
  states for variable rows, and `contain-intrinsic-size` on the row class is the remedy. A four-step
  fling over the orders table differs, and not because of windowing: both builds report the same scroll
  offset (11,600 px) when the script ends and then move different distances, because the wheel's inertia
  advances with the frame time and a build with fewer rows has cheaper frames.
- **Engine against app** (guibench prints `act_cpu_median_ms`, `engine_cpu_median_ms`; ms, 3,000 then 30,000 rows):
  filter engine 6.9 then 7.8 (app 2.4 then 22.6), sort 6.7 then 6.8, idle 2.38 then 2.38: **the 1.5 times gate
  holds for the engine**, the growth is the app's O(N) service. Pinned to one core (`bench-isolated.sh`) every
  figure is 2.6 times lower, the 8 ms bar holds at 3,000 rows and the page switch is 5.1 ms: baseline note.
- **Not measured:** an in-engine fling harness with a fixed clock (the scripted wheel runs on wall time).
The original slice 4 (lowering to a `VirtualList`) is not built: an author who wants a list that owns
its scroller writes `VirtualList`, which already exists.
