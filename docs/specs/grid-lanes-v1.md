# Grid lanes v1

Normative specification of the grid lanes formatting context (`display: grid-lanes`), the fourth
context of the formatting-context layer ([ADR-143](../../decisions/ADR-143-layout-formatting-contexts.md)
section 7 and section 9 item 7). The layout is sometimes called "masonry" in older material; that
name is not accepted as a value here.

## 1. Spelling and context

- The container is `display: grid-lanes`. It is a distinct `display` value and maps to the distinct
  `ContextKind::GridLanes` (`GridLanesContext`), never to `grid`.
- `display: masonry` is rejected by the declaration validator with the unsupported-value diagnostic
  naming `display: grid-lanes`; `grid-template-rows: masonry` is rejected by the grid template
  grammar for the same reason.
- `@supports (display: grid-lanes)` is true.
- The context is registered in `ContextEngine` (`src/ui/layout/context/grid_lanes_context.cpp`).

## 2. The lane axis

The lanes are the inline axis, taken from the columns template:

- `grid-template-columns` with the same value grammar as [grid-v1](grid-v1.md) section 3: fixed
  lengths, percentages, `fr`, `auto`, `min-content`/`max-content`, `minmax()`, `fit-content()` and
  `repeat(<integer>, ...)`.
- `repeat(auto-fill, ...)` and `repeat(auto-fit, ...)` expand from the container's inline size,
  exactly as the grid context expands them. An `auto-fit` repetition no item occupies is collapsed
  before the final lane widths are written.
- `column-gap` (and the `gap` shorthand's column half) separates the lanes.

The lane widths are computed by the grid context's track sizing (`GridLayout::size_axis`), with
item content contributions disabled: the widths are a function of the track list and the container
size, so they are known before any item is measured. `row-gap` is the vertical distance between two
items stacked in one lane; a percentage `row-gap` resolves against the container's block size when
that size is known and otherwise contributes zero.

The container's inline border-box size follows the grid context's rule: an exact (stretch-fit)
inline size is kept, a fit-content inline size is clamped to the content, and a max-content inline
size is the sum of the lanes and gaps. The content inline extent is that sum.

## 3. Item measurement and placement

Only in-flow children are items. `display: contents` hosts are flattened into the item list in
place; hidden children are not items; absolutely positioned children are out of flow (section 6).

Items are processed in `order` then source order (stable for equal `order`). Each item is measured
once through the dispatcher (`compute_child_layout`) with a known inline size equal to its lane's
inner width (the lane width less the item's horizontal margins) and an unconstrained block axis, so
its block size is its real intrinsic height at that width. The dispatcher's per-node cache answers
the measure pass and the layout pass from the same entry; there is no second layout pass and no
settle loop.

Each item is placed in the lane whose current end is smallest, ties going to the earliest lane. Its
block position is the lane end, and the lane end then advances by the item's outer block size
(margins included) plus `row-gap`. The inline position is the lane offset plus the item's left
margin plus the `justify-self` offset when the item has a definite width and the lane has free
space. The block axis is always the lane top: vertical alignment does not move an item out of its
stack position.

The container's block border-box size is the tallest lane end (without the trailing `row-gap`),
clamped by an authored `height`/`min-height`/`max-height`. A definite `height` keeps its size even
when the lanes are shorter or taller; the lanes never stretch their items to fill it.

## 4. Ordering example

Three 100px lanes and four 20px items: the first three items take lanes 0, 1 and 2; the fourth takes
lane 0 again (all three ends are 20, the earliest wins) and starts at `y = 20`. A later source item
with a smaller `order` is placed before earlier source items, but the box walk still emits children
in `order` order.

## 5. Out of scope

- Spanning an item across lanes. A `grid-column` value other than `span 1` is accepted by the style
  grammar but placed as a single lane. The layout layer has no per-node diagnostic channel, so this
  does not emit one; `@supports` and the declaration validator still accept `grid-column`.
- `subgrid`.
- Dense lane packing (the `dense` keyword has no effect here).

## 6. Absolute children and `display: contents`

An absolutely positioned child is out of flow and takes no lane; the dispatcher's shared pass
places it against the container's padding box once the container's context returns from
`PerformLayout` (the same rule as grid, ADR-143 section 6.3 delta D2). A `display: contents` host's
children join the item list in the host's place.

## 7. Interaction with the grid properties

- `grid-template-rows`, `grid-auto-rows`, `grid-auto-flow`, named lines and `grid-template-areas`
  are not read by this context. The grid placement grammar is otherwise shared with `grid`, so the
  same declarations parse; they simply have no effect on a grid lanes container.
- `justify-items`/`justify-self` choose the inline position inside a lane. `align-items`/
  `align-self` do not move an item within a lane stack.

## 8. Tests

- `grid_lanes_layout` (`tests/unit/grid_lanes_layout_tests.cpp`): equal and mixed heights, column
  and row gaps, `repeat(auto-fill, ...)` lanes, `order`-then-source placement, an absolute child,
  and both nesting directions.
- The `grid_lanes` parity group (`tests/layout_parity/corpus_grid_lanes.cpp`) against the committed
  snapshot `tests/golden/layout/grid_lanes.txt`, generated by
  `layout_context_parity_tests --update --groups grid_lanes`. `layout_parity` and
  `layout_context_parity` both pin it.
