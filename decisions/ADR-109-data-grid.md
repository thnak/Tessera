# ADR-109: A data grid built from controlled TSX parts and plain C++ models, over the table roles

- Status: Implemented
- Date: 2026-12-08
- Area: components
- Issues: #1531
- Evidence: [sort_state.cpp](../src/ui/data_grid/sort_state.cpp) and the data-grid model tests implement the C++ models and TSX parts over table roles.
- Related: [DataGrid spec](../docs/specs/components/DataGrid.md), [Table spec](../docs/specs/components/Table.md),
  [virtualization-v1](../docs/specs/virtualization-v1.md), [ADR-064](ADR-064-astryx-style-component-system.md) (component
  system), [ADR-087](ADR-087-dormant-subtrees-and-windowing.md) (windowing), [ADR-100](ADR-100-compiler-gaps-from-wave-c.md)
  (the `aria-haspopup` precedent for adding a schema prop), [ADR-075](ADR-075-fetch-shim-and-query-layer.md) (fetch shim and query layer, server data),
  [jsx-subset-v1-jsx](../docs/specs/jsx-subset-v1-jsx.md), [common-and-events](../docs/specs/jsx-intrinsics-v1/common-and-events.md)
- History: **Accepted** (issue #1531; the shape follows the Table, Pagination and VirtualList work already merged)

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

## Update (2026-12-09): completing the open list

The cell-level work, reorder, pinning, editing and the fixed header landed. Choices, for the owner:

1. **`grid` and `gridcell` role tokens, as aliases.** The schema takes `grid` and `gridcell` (38 tokens); the accessibility tree
   maps them to the existing `Role::Table` and `Role::Cell` (`kRoleAliases`), so counts, positions and the UIA, AT-SPI and Android
   mappings apply unchanged. A distinct `Role::Grid` stays a follow-up (done, see the 2027-01-01 update). The DataGrid parts now write
   `grid` and `gridcell`.
2. **Two-dimensional keys are an engine mode, `focusGroup="grid"`** (`FocusGroup::Grid`), not a TSX handler: rows are runs of items under
   the nearest `row` ancestor; Left and Right stay in the row, Up and Down keep the column, Home and End are the row ends, Ctrl+Home
   and Ctrl+End the first and last cell, Page Up and Down ten rows, no wrap; a focused `textbox` keeps its keys.
   `FocusManager::move_in_focus_group` gained an overload taking the Ctrl state. `move_cell_cursor` is the same over the whole result.
3. **Row or cell navigation is the caller's choice of component** (`DataGridRow` and `DataGridCell`, or `DataGridNavRow` and
   `DataGridNavCell`), because `tabIndex` is a compile-time literal and a component has one `Slot`, so one component cannot
   switch focusability. The part hosts are `display: contents`.
4. **Sticky header is structural**: with `DataGrid.scroll` the header sits outside the scrolling body. The engine has no sticky layout
   (`position: sticky` is laid out as `relative`), so a header that scrolls away and sticks is not claimed.
5. **Reorder and pinning are models plus props.** `ColumnLayout` keeps a pinned-start zone, a middle and a pinned-end zone and a
   column never crosses a pin edge; the head cell has a move handle (keys or a pointer drag) reporting `onMove(delta)`; `pin` draws the
   zone edge. Pinned columns do not stay in view under horizontal scrolling because the grid does not scroll sideways.
6. **Inline editing is `EditSession` (one cell, by row id and column) plus a `TextInput` the caller swaps into the cell** (the `tdg-editor`
   look; Enter commits, Escape cancels, no commit on blur). There is no editor component: a callback prop carries only `int`, `float`
   or `bool`, so a component cannot hand the typed text up, and the row that owns the draft must own the `TextInput` (`DataGridEditRow`).
7. **Large data** is checked at one million rows in the models (`data_grid_large`); the TSX body stays the engine's bounded window.

## Update (2026-12-10): column visibility

8. **Column visibility is a model, `ColumnVisibility`, with no new prop.** A column toggle ("Columns" menu) is the usual admin-list need.
   Hidden columns keep their id, order and pin in `ColumnLayout`, so showing one returns it to its place; `visible_order(layout)` is
   what the caller renders (head cells and cells in the same order, FR11) and `aria_col_index` states each `colIndex` among the
   visible columns. At least one column always stays visible, so a grid never loses the header it would restore from. The size
   of the model is a bit per column and it changes only on a user action.

## Update (2027-01-01): grid role, sort state and pinned columns (issue #1909)

9. **`grid` is its own role** (`Role::Grid`, `AriaRole::Grid`): a table role for the counts and positions, a UIA DataGrid and an
   AT-SPI table to the platforms. `gridcell` stays an alias of the cell role (UIA DataItem, AT-SPI table cell).
10. **`aria-sort` is in the accessibility snapshot** (`A11yNode::sort`) and reaches UIA (`ItemStatus` and the `sort=` aria property)
    and AT-SPI (object attribute `sort`). The head cell states it; its sort button keeps the state in its name because focus lands
    on the button. Android, which has no column sort property, is not mapped.
11. **Pinned columns stay in view by horizontal `position: sticky`** in the engine (`left`/`right` in px, resolved against the
    nearest horizontally scrolling ancestor; `scroll-and-gestures-v1` section 6), not by a grid-only mechanism or by splitting
    each row into zones (which would need synchronized scrollers per row). The scroller is an opt-in part,
    `DataGridScroll`, so a grid that does not use it is unchanged. The offset is a prop (`pinOffset`, computed by
    `pin_offset`) because CSS sticky has no "after the previous pinned column" value. Vertical sticky stays out of scope.
