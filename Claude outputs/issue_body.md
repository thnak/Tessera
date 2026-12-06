## Summary

Give virtual lists **exact or near-exact item sizes before an item is realized**, using what the
compiler knows about the item template and the closed-world stylesheet. Also bring two related list
features into the same design: **infinite scroll in both directions** (including an unknown total
count) and **resizing a realized item** without the content jumping.

Today a virtual list has a single guessed size for every unmeasured item (`estimateSize`, default
32 px, `virtualization-v1.md` section 5). Real sizes replace it only after an item is realized and
measured (`ItemGeometry::refine_measure` plus scroll re-anchoring). This is the same "guess, render,
measure, correct" loop that browser virtualizers use. The usual symptoms follow: the scroll bar
jumps when an unusually tall item shows up, and a fast drag to the middle lands in the wrong place
because the estimate error of every item above it adds up.

A browser library cannot do better because it knows nothing about an item's structure. Tessera can:
the item template is a static IR subtree (dynamic component types are already rejected), and the
stylesheet is closed-world.

## Motivation

- Scroll bar and drag-to-position accuracy in long lists whose items differ in height (feeds, chat,
  mail, settings pages with section headers).
- Fewer anchor corrections, and so less visible jumping, while scrolling fast.
- A real differentiator over web virtualization, and something we can show with evidence in the
  V1 write-up.

## Decided (owner, 2026-12-06)

1. **Several item types are declared as several templates chosen by a discriminant.**
   `getItemType(item)` picks the template. Each type has its own size function and its own recycler
   pool, so a recycled node is only ever rebound to an item of the same type. Conditionals inside one
   template are still analysed (each branch combination becomes a size variant), but the discriminant
   is the main way to express "type A is tall, type B is short".
2. **Authors may declare the size as a function.** `itemSize={(item, width) => number}`, or one per
   item type. **The declared function wins** over anything the compiler infers. Debug builds compare
   it with the measured size after layout and warn when they differ (beyond a pixel-snapping
   tolerance), naming the item type and index.
3. **Compiler-inferred sizes, by class:**
   - *Constant*: every input to the main-axis size is a constant (fixed height, single-line text with
     a known line height, no wrapping). Emitted as a `static constexpr`; no measurement needed.
   - *Function of the data*: the size depends on a few data inputs, such as the line count of a bound
     string at the item's width, or whether an optional field is present. The compiler emits a
     **size function** that computes the size from the item record without realizing any node: line
     breaking goes through `TextMeasureCache`, and each conditional branch adds its constant part.
     A width change only re-runs the text part.
   - *Not provable*: for example an image without an aspect ratio, a child component with dynamic
     layout, `flex-wrap`, or a style rule the proof cannot rule out.
4. **A not-provable item with no declared function is a compile error.** The diagnostic names the
   cause and the template location (for example "image has no `aspectRatio`, so the item height
   cannot be computed") and tells the author to declare `itemSize` as a function or set
   `estimateSize`. Setting `estimateSize` is an explicit opt-in to today's measure-and-correct path.
5. **When the size function runs: lazily, in batches, within a per-frame budget.** Items near the
   viewport (realized window plus overscan, and the target of a scroll-to or drag) are computed first.
   The rest are computed in batches inside a fixed per-frame budget and fed into the Fenwick tree;
   uncomputed items keep their type's estimate until then. This keeps a data change on a 100k-item
   list off the critical path and follows the existing rule that bookkeeping is bounded and
   allocation-free once warm.
6. **Infinite scroll: both directions, and the total may be unknown.**
   - Append at the end (`onEndReached`-style threshold).
   - Prepend at the start with the scroll anchor preserved, so the visible content does not move
     (chat history). The geometry needs to grow at the front without a full rebuild.
   - An unknown total count: placeholder items or a growing extent, plus a clear rule for what the
     scroll bar shows before the end is known.
   - This interacts with #1244 (items beyond 4096 are dropped), which must be fixed or lifted first.
7. **Resizing a realized item keeps the anchor; animation is opt-in.** When a realized item changes
   size (expand/collapse, an image finishes loading, text edited), the default is an immediate change
   that keeps the scroll anchor stable, so content above the viewport changing size never moves what
   the user is looking at. Authors can opt in to an animated resize, built on the layout-animation /
   FLIP work in #1320.
8. **Fused rows are a follow-up of #1298, not part of this issue.** When a row's layout is provably
   static, the whole row could become one physical node with precomputed child offsets and one paint
   record. The size function in this issue is the main-axis half of that same computation, and both
   use the same closed-world style proof, so the proof pass should be written once and shared.

## Open questions (to settle in the design note)

- Exact TSX surface: prop names (`itemSize`, `getItemType`, per-type templates), and how a declared
  function is lowered to IR and codegen (it must be pure and must not capture component state).
- The placeholder model for an unknown total, and what `scrollToIndex` means past the known end.
- The per-frame budget for size-function batches, and how it is shared with the frame pipeline.
- Whether grids (`VirtualGridRows`) get the same treatment in the first slice or later.
- The tolerance for the debug mismatch warning.

## Acceptance

- Design note under `docs/design/` plus spec changes in `docs/specs/virtualization-v1.md` and the
  IR spec for the new list attributes; ADR if the TSX surface is contentious.
- Constant and data-function size classes inferred by the compiler, with unit tests on the
  classification and on the emitted size functions.
- Compile error for a not-provable template with no `itemSize`/`estimateSize`, with a test.
- Multi-type lists with per-type recycler pools.
- Bidirectional infinite scroll with anchor-preserving prepend, and an unknown-total mode.
- Anchor-preserving resize of realized items; opt-in animation once #1320 lands.
- A guibench-style measurement: number of anchor corrections and scroll-position error after a
  drag to the middle, before and after, on a list with mixed item heights.

## Related

- #1298: composite node kinds (fusion); shares the closed-world style proof
- #1244: VirtualList drops items beyond 4096 and needs a Scroll ancestor
- #1239: list item templates cannot generate handlers that read the loop record
- #1320: animating layout properties and FLIP
- `docs/specs/virtualization-v1.md`, `docs/design/layout-observation.md` section 2.6
