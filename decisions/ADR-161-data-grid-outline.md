# ADR-161: Grouped and tree grids are one flat outline of visible rows

- Status: Accepted
- Date: 2026-12-28
- Area: components
- Issues: #1531
- Evidence: owner decision, 2026-12-28 (ticking a parent selects its rows, count only, one sorted column). [sort_state.hpp](../include/tessera/ui/data_grid/sort_state.hpp) sorts a flat index list; nothing models levels or open rows.
- Related: [ADR-109](ADR-109-data-grid.md), [ADR-155](ADR-155-data-grid-footer-slot-and-variants.md), [ADR-160](ADR-160-option-collections.md); spec [data-grid-outline-v1](../docs/specs/data-grid-outline-v1.md).

## Context

The owner asked for group rows and a tree view with sorted columns.

## Decision

1. A `RowOutline` model produces the visible rows for both grouping and trees.
2. Sorting orders siblings only.
3. TSX builds the outline with a `useRowOutline` hook; `DataGrid` gains no grouping props, only two row parts.
4. An outline grid is a `treegrid` to assistive technology.
5. Ticking a group or parent selects its rows. One column sorts at a time, and a group computes only its count.

## Consequences

- Virtualization works unchanged, because the grid sees a flat list.
- The compiler gains a hook, and the accessibility schema a role token and two props.

## Alternatives

- Nested components per group, like `Tree`. Rejected: every row is built and it cannot be virtualized.
- Grouping and tree props on `DataGrid`. Rejected by ADR-155: the frame stays small.
