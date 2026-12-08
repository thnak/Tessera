# ADR-109: A data grid built from controlled TSX parts and plain C++ models, over the table roles

- Status: **Accepted** (issue #1531; the shape follows the Table, Pagination and VirtualList work already merged)
- Date: 2026-12-08
- Related: [DataGrid spec](../docs/specs/components/DataGrid.md), [Table spec](../docs/specs/components/Table.md),
  [virtualization-v1](../docs/specs/virtualization-v1.md), [ADR-064](ADR-064-astryx-style-component-system.md) (component
  system), [ADR-087](ADR-087-dormant-subtrees-and-windowing.md) (windowing), [ADR-100](ADR-100-compiler-gaps-from-wave-c.md)
  (the `aria-haspopup` precedent for adding a schema prop), [ADR-075](ADR-075-fetch-shim-and-query-layer.md) (fetch shim and query layer, server data),
  [jsx-subset-v1-jsx](../docs/specs/jsx-subset-v1-jsx.md), [common-and-events](../docs/specs/jsx-intrinsics-v1/common-and-events.md)

## Context

`Table` is static: no sorting, selection input, resize, paging or virtualization. Every list page of an admin app needs
those, with a row key, a loading and an empty state, keyboard use and an accessible name. The component model has limits
that shape the answer: props are scalars or arrays of one scalar type (no record or array-of-record props), a component
has one `Children` slot, a `VirtualList` item template takes one component instance and cannot be derived (`.slice`,
`.filter`), and the schema has no `grid` role token. The engine already has the table roles and a roving-focus group.

## Decision

1. **No generic `DataGrid<T>` that owns rows.** A grid is a *frame* plus *parts*, all controlled, in the style of
   `Pagination`: `DataGrid` (frame: roles, counts, density, overlays, paging footer), `DataGridHeader` and
   `DataGridHeadCell` (sort, resize, select-all), `DataGridRow` and `DataGridCell` (the **cell template slot**: a row's
   Children are the caller's cells, any content). The caller keeps rows, sort, page, selection and widths and passes them in.
2. **Rows are the caller's list, keyed by a stable int `rowId`.** A long grid puts `VirtualList role="rowgroup"` of caller row components in the body (virtualization stays the engine's, ADR-087 and
   virtualization-v1); one page of a paged grid is an eager `.map` of the page's slice. Both are the caller's, so the frame
   needs no record type.
3. **Client and server paging are one component.** The frame takes `total`, `page`, `pageSize` and reports
   `onPageChange`; the caller slices its own list (client) or fetches the page and sets `loading` (server).
4. **The models are plain C++ in `tessera_data_grid`** (`include/tessera/ui/data_grid/`): page arithmetic, the sort cycle
   and a stable index order, a row selection by stable id (single, multiple, toggle, range, select-all of the rows in view,
   persistence across pages and virtual scrolling), column widths with clamping and drag deltas, and keyboard row movement over
   the whole result. A developer-owned class (ADR-040) or a service holds them and feeds the TSX props; they allocate on a
   change, never per frame, and know nothing of the scene.
5. **Accessibility rides the existing table roles**, not a new `grid` role: `table`, `row`, `columnheader`, `cell`,
   `rowgroup`, plus six new common schema props: `aria-sort`, `aria-multiselectable`, `aria-rowcount`,
   `aria-colcount`, `aria-rowindex`, `aria-colindex` (the `aria-haspopup` route of ADR-100: schema row, spec row, goldens).
   The accessibility tree stores them as attributes; mapping them to platform bridges and a `Role::Grid` is a follow-up.
6. **Keyboard is the engine's.** The rows of an eager body are focusable stops of a `focusGroup="vertical"` (Up, Down, Home, End; a `VirtualList` takes no focus group yet, so its rows are tab stops); Space
   selects, Enter activates, the sort button and the resize handle are keyboard-operable (Left and Right resize by 16 px).

## Consequences

- No record or generic typing is needed in the compiler; the cost is that a caller writes a small row component (scalar props,
  `cells`) per grid, the same cost as the notes sample's `ListRow`.
- A virtualized grid keeps the O(window) node bound; selection and focus over unrealized rows are the models' job
  (`SelectionModel` is keyed by id, `move_row_cursor` runs over the count).
- Screen readers get table semantics and row positions through attributes now; sort state is also in the sort button's
  name until a bridge maps `aria-sort`.
- Six more common props widen `CommonProps` (schema count 38 to 44) and the `tessera.d.ts` and `intrinsics.json` goldens.

## Alternatives

- **A `rows: Row[]` prop with `columns: Column[]`.** Rejected: records are not a prop type and a generic template slot
  per cell has no lowering.
- **A new `Role::Grid`/`GridCell`.** Deferred: it touches the accessibility tree, the UIA, AT-SPI and Android mappings
  and table derivation; the table roles already give names, counts and positions.
- **Owning the sort and page state inside the component.** Rejected: server paging and sorting need the caller to hold them
  anyway, and a controlled part is testable without a clock.
- **Cell-level (2D) keyboard navigation.** Deferred: row focus covers the operable actions; a cell cursor needs a focus
  group over a virtualized window.

## Follow-up

Cell-level navigation; a `Role::Grid` with platform mappings and `aria-sort` bridging; sticky header while the body scrolls;
column reorder and pinned columns; a typed generated row adapter once record props exist; inline editing.