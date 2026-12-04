# ADR-087: Dormant subtrees and automatically windowed lists

- Status: **Proposed**, gated on measurement (see [Measurement gate](#measurement-gate)). Nothing
  here is implemented; the owner decides after the numbers are in.
- Date: 2026-12-02
- Amends: [ADR-080](ADR-080-conditional-instance-keeps-state.md) (a kept-alive branch also keeps its
  retained caches, so showing it again is not a rebuild), [ADR-018](ADR-018-dirty-rendering-and-frame-pacing.md)
  (a node can be dormant: outside every pass until woken).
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
| 4 | Compiler eligibility analysis, `windowing` lowering to `VirtualList`, diagnostics | 1 | high |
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
