# ADR-156: Grid editing is a `GridEditor` with its own save queue; inline and dialog are two presentations

- Status: Proposed
- Date: 2026-12-28
- Area: components
- Issues: #1531
- Evidence: [cell_edit.hpp](../include/tessera/ui/data_grid/cell_edit.hpp) tracks one draft and leaves saving to the caller; [mutation_cell.hpp](../include/tessera/ui/pending/mutation_cell.hpp) refuses a second call while one is in flight.
- Related: [ADR-029](ADR-029-interaction-completeness.md), [ADR-109](ADR-109-data-grid.md), [ADR-115](ADR-115-use-mutation.md), [ADR-155](ADR-155-data-grid-footer-slot-and-variants.md); spec [data-grid-editing-v1](../docs/specs/data-grid-editing-v1.md).

## Context

The owner asked for inline and dialog editing, a validation and save policy, and a place in the API to
validate and to save.

## Decision

1. A `GridEditor` outside the row components owns drafts, cell states and a save queue: one save at a time
   per row, several rows in parallel, and no committed edit is dropped.
2. The app implements one `GridEditDelegate` to validate and save.
3. When to send (`cell`, `row`, `manual`) and what to show meanwhile (`optimistic`, `confirmed`) are
   options of the editor.
4. Inline and dialog modes are components over the same editor. `DataGrid` gains no editing props.

The normative rules are in the spec.

## Consequences

- Edits survive virtualization, sorting and paging.
- The app has to guard navigation with `has_unsaved()`.
- The TSX binding needs compiler work that is not designed yet.

## Alternatives

- `useMutation` per save. Rejected: one call per method at a time, and no per-cell state.
- Editor state in each row, as the gallery sample does. Rejected: a save and its error belong to the data,
  not to a row that can be removed from the screen.
