# ADR-123: Interaction cost does not depend on the rows outside the scrollport

- Status: Implemented
- Date: 2026-12-09
- Area: runtime
- Issues: none
- Evidence: [perf-scale-with-rows.md](../docs/design/perf-scale-with-rows.md) and the widened hit-test/index paths implement interaction cost independent of off-screen rows.
- Related: [ADR-087](ADR-087-dormant-subtrees-and-windowing.md) (parked rows),
  [ADR-089](ADR-089-structure-journal.md) (the journal), [ADR-095](ADR-095-park-removed-list-rows.md),
  [perf-scale-with-rows.md](../docs/design/perf-scale-with-rows.md) (measurements)
- Number: the next free after ADR-121 on `origin/main` when this was written; ADR-122 is held by an open
  documentation pull request.

## Context

`samples/guibench` at 3 000 non-virtualized rows showed hover 0.50 to 0.74 ms, menu 2.0 to 3.5, compare 3.3
to 5.0 and scroll 2.4 to 5.3 of UI-thread CPU from 1 000 rows. The rows are parked (ADR-087) and painted
through the wide parent's index, but a steady frame still ran whole-scene walks over the parked rows
themselves: the three scroll stepping walks, the id search that resolves the previous hover target, the
hit test from the last child, the scheduler's ticket loops and the content-visibility walk. Static UI must
idle with zero work and an interaction must cost what it touches.

## Decision

1. **Scroll stepping visits scroll containers.** The nodes that can hold a smooth scroll, a fling or a
   scrollbar fade are kept in a thread-local registry (`scroll_registry`); the frame steps that list. A
   node registers when it becomes scrollable or gains activity and is forgotten by its destructor.
2. **A pointer move resolves its previous hover target in O(1)** while the scene's identity epoch has
   not moved, and by the id search only after a change.
3. **A hit test over a wide parent searches its vertical index** and asks the children in the window and
   the pinned ones, topmost first.
4. **The update scheduler keeps per-hook lists** (tick, sync, idle) and detaches in O(1) with a hole that
   is compacted once; hook function pointers must be set before `attach` (the generated code does).
5. **The content-visibility walk uses the wide parent's index after a pass that saw every child**, as
   described in the design note: a pruned pass is allowed only on an exact restyle scope and a structure
   journal that shows no insert or remove under that parent, and is forced full once per 4 096 passes.

## Design questions chosen

* *Registry or per-node summary bit?* A registry: `Node` is 64 bytes by budget, and the scrollers are few.
  Thread-local, like the detached-row table, so no lock and no foreign pointer.
* *Is a scroller inside a parked row stepped?* Yes, unchanged (the old walks visited `children()`).
* *How is a skipped parked row kept from expiring in the dormancy entry table?* The forced full pass every
  4 096 passes refreshes every entry before the sweep.
* *What counts as an exact restyle?* One restyle round since the last pass on an incrementally patched
  selector tree, at most 4 096 restyled nodes; anything else walks every child.
* *Window fallback threshold.* `kWindowedListThreshold` stays 64: the seven `window_fallback_small` counts
  of guibench are small lists, and the table and feed are `windowing="off"` by the benchmark's design.
* *Idle frame cost.* The 1.2 ms of an idle bench iteration is the forced-frame mode of
  `WindowHost::run(max_frames)`, not a steady-state cost; no change.

## Consequences

- Hover, menu, compare and idle no longer grow with the row count; scroll lost 85 percent of its slope.
- Not done: the Yoga re-visit of a dirty parent's clean children (scroll settled, filter, sort, search, page
  switch), which belongs to the Yoga fork (ADR-096).
- A ticket whose hook pointers are assigned after `attach` would not be on the hook lists until the next
  attach or detach; nothing in the tree does that.
