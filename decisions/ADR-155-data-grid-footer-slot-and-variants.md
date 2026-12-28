# ADR-155: `DataGrid` is a frame with a footer slot; paging lives in variant components

- Status: Accepted
- Date: 2026-12-28
- Area: components
- Issues: #1531
- Evidence: owner decision, 2026-12-28 (paging moves out of the frame into `PagedDataGrid`). [DataGrid.tsx](../packages/tessera-ui/DataGrid.tsx) builds its own footer and page arithmetic, so another kind of paging means more props and branches in the frame.
- Amends: ADR-109
- Related: [ADR-109](ADR-109-data-grid.md) (decision 3: paging leaves the frame), [ADR-131](ADR-131-named-and-indexed-slots.md) (named slots and forwarding), [ADR-064](ADR-064-astryx-style-component-system.md) (item 8, a plugin model), [ADR-154](ADR-154-async-status-timing-progress-hooks.md); spec [DataGrid](../docs/specs/components/DataGrid.md).

## Context

The owner wants to keep `DataGrid` from carrying so many features that it is hard to control, and to
offer variants of it instead. Numbered pages, cursor paging and "load more" need different props. ADR-109
decision 3 put client and server paging in the one frame.

## Decision

1. `DataGrid` keeps what every grid needs: roles and counts, density, scrolling, selection mode and the
   states drawn over the rows (loading, empty; error and refresh when built).
2. It gains one named slot, `footer?: ReactNode`, drawn below the grid and outside `role="grid"`.
3. The paging props (`page`, `pageSize`, `onPageChange`, `pagesLabel`, `ofLabel`) and the summary move to
   `PagedDataGrid`, which composes `DataGrid`, forwards its children and fills the footer.
4. `CursorDataGrid` does the same with previous and next only (`hasPreviousPage`, `hasNextPage`).
5. A variant only fills slots and passes props. It copies no frame markup and holds no data.

"Load more" is a later variant. An app writes its own the same way.

## Consequences

- A new kind of paging adds a component and leaves the frame alone.
- Moving the props breaks callers that page through `DataGrid`; they change to `PagedDataGrid`. The
  project is pre-alpha, and the gallery page and tests move in the same change.
- Each variant declares the frame props it passes on. Whether a prop spread can shorten that was not checked.

## Alternatives

- A `footer` slot with the paging props kept as the default footer. No caller breaks, but the frame keeps
  the features this decision removes.
- Named plugin prop groups on one grid (ADR-064 item 8). Rejected here: every option still passes through
  the frame.
