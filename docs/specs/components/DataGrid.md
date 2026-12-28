# DataGrid

The tier-4 data grid of [ADR-109](../../../decisions/ADR-109-data-grid.md) (issue #1531), written against the
[template](_template.md). It supersedes [Table](Table.md) for any list that sorts, selects, pages or scrolls.

```text
component: DataGrid (DataGridHeader, DataGridHeadCell, DataGridRow, DataGridCell, DataGridNavRow, DataGridNavCell) and the tessera_data_grid models
family: Table and List
tier: 4
status: current
implementation: partial (packages/tessera-ui/DataGrid*.tsx, datagrid.css; include/tessera/ui/data_grid, src/ui/data_grid)
verified_by: [data_grid_page_model, data_grid_sort_state, data_grid_selection_model, data_grid_column_sizing, data_grid_row_cursor, data_grid_cell_cursor, data_grid_column_layout, data_grid_column_visibility, data_grid_cell_edit, data_grid_large, focus_scope, library_data_grid, gallery_datagrid_runtime, gallery_golden_datagrid_light, gallery_golden_datagrid_dark]
```

## 1. Contract at a glance

| Aspect | Contract | Rules |
|---|---|---|
| Props | Frame: `label`, `total`, `columnCount`, `density`, `scroll`, `selectable`, `loading`, `page`, `pageSize`, `onPageChange`; parts in section 3 | section 3 |
| Behavior | Controlled, keyed by `rowId`; sort, select, resize, page, loading and empty overlay | FR1 to FR9 |
| Accessibility | `grid` with counts, `row`, `columnheader`, `gridcell`, `rowgroup`; keyboard on rows or cells, sort button, handles and editor | AR1 to AR8 |
| Models | C++ paging, sort, selection by id, column sizing, row and cell cursor, column order and pinning, column visibility, edit session | section 4.2 |
| Theming | Parts `tdg*` in `datagrid.css`, tokens only | section 6 |
| Compatibility | The closed prop shapes and `rowId` as an `int` key are not removed in a minor release | AV1 |

## 2. Intent and ownership

A DataGrid shows a result set the user works with: it sorts, selects rows, resizes columns, pages or scrolls and says when it is
loading or empty.

- **Owns:** the roles and counts, the header and row looks, the density, the sort and resize controls, the select check boxes,
  the two overlays, the paging footer, row focus.
- **Does not own:** the rows (the caller's list, keyed by `rowId`), the sort order of the data, the page contents, the selection,
  the column widths (all the caller's state), the cell content (the caller's `DataGridRow` children).

## 3. Public concepts

| Concept | Closed values or type | Default | Meaning | Invalid value |
|---|---|---|---|---|
| `DataGrid.label` | text | required | Accessible name | Compile error when missing |
| `DataGrid.total` | int | required | Rows in the whole result (`aria-rowcount` is `total + 1`) | 0 shows the empty overlay |
| `DataGrid.columnCount` | int | required | `aria-colcount` | none |
| `DataGrid.density` | `"comfortable"`, `"compact"` | `"comfortable"` | Row height and cell padding | Anything else is comfortable |
| `DataGrid.selectable` | `"none"`, `"single"`, `"multiple"` | `"none"` | `aria-multiselectable` is true for `multiple` | Anything else is none |
| `DataGrid.loading` | bool | `false` | Busy: loading overlay, `aria-busy` | n/a |
| `DataGrid.loadingLabel`, `emptyLabel` | text | "Loading", "No rows" | Overlay text and name | none |
| `DataGrid.page`, `pageSize`, `onPageChange` | int (1-based), int, `(page: int) => void` | 1, 0, unset | `pageSize` 0 hides the footer | page past the end: no page button is current |
| `DataGrid.pagesLabel`, `ofLabel` | text | "Pages", "of" | Footer name and the "1-5 of 12" word | none |
| `DataGridHeader.selectable`, `selected`, `onSelectAll` | bool, `"none"`/`"some"`/`"all"`, callback | false, `"none"` | Leading select-all check box and its state | unknown state is none |
| `DataGridHeadCell.label`, `width`, `align` | text, int px, `"start"`/`"center"`/`"end"` | required, 0, `"start"` | Column title, fixed width (0 = share the free width), alignment | unknown align has no rule |
| `DataGridHeadCell.sortable`, `sort`, `onSort` | bool, `"none"`/`"ascending"`/`"descending"`, callback | false, `"none"` | Sort button; the caller cycles the state | none |
| `DataGridHeadCell.resizable`, `minWidth`, `maxWidth`, `resizeLabel`, `onResize` | bool, int, int, text, `(width: int) => void` | false, 48, 640, "Resize" | Drag handle; needs `width` above 0 | none |
| `DataGridRow.rowId`, `index` | int, int | required | Stable key (payload of the callbacks); 0-based position in the whole result | none |
| `DataGridRow.selectable`, `selected`, `onSelect`, `onActivate`, `label` | bool, bool, `(id: int) => void`, same, text | false, false, unset, unset, "" | Check box, selected look, row name | unset callbacks are skipped |
| `DataGrid.scroll` | bool | `false` | The frame fills its parent's height and only the body scrolls (the header stays: sticky header) | n/a |
| `DataGridNavRow.rowId`, `index`, `label`, `selectable`, `selected`, `onSelect` | as `DataGridRow` | as `DataGridRow` | A row that takes no focus; its cells are the stops of a `focusGroup="grid"` body; a check cell is a stop | as `DataGridRow` |
| `DataGridCell.width`, `align` | int px, align | 0, `"start"` | Must match the column's header `width` | none |
| `DataGridNavCell.width`, `align`, `pin`, `colIndex`, `label`, `onActivate` | as `DataGridCell`, text, `() => void` | as `DataGridCell`, "", unset | A grid stop (`tabIndex` 0); Enter or F2 calls `onActivate` (start editing) | unset is skipped |
| `DataGridCell.pin`, `DataGridHeadCell.pin` | `"none"`, `"start"`, `"end"` | `"none"` | The column's zone from `ColumnLayout`; draws the zone edge | anything else is none |
| `DataGridCell.colIndex`, `DataGridHeadCell.colIndex` | int, 1-based | 0 | `aria-colindex` (0 = not stated; set it when columns move or pin) | none |
| `DataGridHeadCell.reorderable`, `moveLabel`, `onMove` | bool, text, `(delta: int) => void` | false, "Move column", unset | Move handle; Left, Right or a pointer drag across columns report the delta | none |

Children: `DataGrid` takes one `DataGridHeader` and a body (cell navigation: a `View role="rowgroup" focusGroup="grid"` of `DataGridNavRow`s of `DataGridNavCell`s) (give it `className="tdg-body"`, and a height for a scrolling one); the body is a `VirtualList role="rowgroup"` of caller row components (long grids; a `VirtualList` takes no `focusGroup`, so its rows are tab stops) or a `View role="rowgroup" focusGroup="vertical"` of
`DataGridRow`s (one page). `DataGridHeader` takes head cells, `DataGridRow` takes cells (the cell template), a cell any content.
The part hosts are `display: contents` by the component-host default (ADR-136; the type selectors at the top of `datagrid.css` restate it, so the cell's `width` or flex-grow reaches the row), and a caller's row component gets the same default with no rule of its own. A row inside a `VirtualList` is a caller component with scalar props that renders `DataGridRow` (the item template takes one
component instance, #1219; see `samples/gallery/DataGridDemoRow.tsx`).

## 4. Behavior rules

| Id | Rule | Reason |
|---|---|---|
| FR1 | The grid MUST hold no data or selection state; every visible change is a prop the caller changed. | Server paging and sorting need the caller to hold them. |
| FR2 | Clicking a sortable head cell (or Enter or Space on its button) MUST call `onSort` once; the grid MUST show the `sort` it is given (arrow glyph, state in the button name). | One sorted column; the cycle is `next_sort`. |
| FR3 | A head cell and the body cells of one column MUST be given the same `width`; `0` means an equal share of the free width. | One width state, one re-render. |
| FR4 | Pointer drag on a handle MUST call `onResize(width + delta)` clamped to `[minWidth, maxWidth]`; Left and Right on the focused handle MUST step 16 px. | A drag adds the pointer delta to the start width. |
| FR5 | A row click or Space MUST call `onSelect(rowId)` when `selectable`; Enter MUST call `onActivate(rowId)`. A row never changes its own `selected`. | Selection is by key and the caller's. |
| FR6 | The select-all check box MUST call `onSelectAll`; its state is `"mixed"` for `"some"`. | The caller counts the rows in view with `SelectionModel::state_of`. |
| FR7 | `loading` MUST show the loading overlay over the body and set `aria-busy`; `total === 0` and not loading MUST show the empty overlay. | Two distinct empty-ish states. |
| FR8 | With `pageSize` above 0 the footer MUST show "first-last of total" and a `Pagination` of `ceil(total / pageSize)` pages; `onPageChange(page)` is the only output. | Client paging slices the caller's list; server paging fetches. |
| FR9 | A virtualized body MUST realize only the window of rows (virtualization-v1); selection and focus targets in unrealized rows belong to the models. | O(window) nodes. |
| FR10 | With `scroll` the header MUST stay outside the scroll container, so it does not move while the body scrolls. | The sticky header, without a `position: sticky` engine feature. |
| FR11 | A reorder MUST be the caller applying `onMove(delta)` with `ColumnLayout::move_by`; a column MUST NOT cross a pin edge; the head cell and the body cells of a column MUST be rendered in the same order. | One order state. |
| FR12 | Inline editing MUST be one cell at a time named by row id and column (`EditSession`); Enter MUST commit, Escape MUST cancel, and the editor MUST keep its own arrow keys. | An edit survives a sort under it. |
| AV1 | A theme may change colors, spacing, glyphs and the two row heights; it may not change roles or the controlled contract. | Behavior is layout. |

| State | Carried by | Painted by |
|---|---|---|
| selected | `aria-selected`, `tdg-row-on` | raised surface and accent edge |
| sorted | `tdg-sort-on`, glyph | header text color |
| resizing | `tdg-grip-active` | accent grip |
| loading, empty | `tdg-loading`, `tdg-empty` | overlay |
| compact | `tdg-compact` | 28 px rows |

### 4.2 The C++ models (`tessera_data_grid`, namespace `tessera::ui::data_grid`)

| Header | Contract |
|---|---|
| `page_model.hpp` | `page_count`, `clamp_page`, `page_window` (rows [first, last) of a page, the offset and limit of a server request), `page_of_row`; page size 0 is "no paging". |
| `sort_state.hpp` | `SortState`, `next_sort` (ascending, descending, none; another column starts ascending), `aria_sort`, `stable_sort_rows` over an index permutation (ties keep input order in both directions). |
| `selection_model.hpp` | `SelectionModel`: none, single or multiple, by stable `int64` id; plain, toggle and range click, select-all and deselect for the rows in view, `state_of`, a capacity bound. Persists across pages and virtual scrolling. |
| `column_sizing.hpp` | `ColumnSizing`: clamped widths, `resize_by`, `drag_width` (start width plus delta, no accumulated rounding), `total_width`. |
| `row_cursor.hpp` | `move_row_cursor`: Up, Down, Home, End, PageUp, PageDown over the whole result, no wrap. |
| `cell_cursor.hpp` | `move_cell_cursor`: the same over rows by columns (Left, Right, row Home and End, Ctrl+Home and Ctrl+End), no wrap. |
| `column_layout.hpp` | `ColumnLayout`: stable column ids, `order()`, `move_by` and `move_to` inside a zone, `set_pin` (start, end, none; a pinned column joins the inner edge of its zone). |
| `column_visibility.hpp` | `ColumnVisibility`: show or hide a column by stable id (the last visible column cannot be hidden), `visible_order(layout, out)` (the visible ids in layout order) and `aria_col_index(layout, id)` (the 1-based `aria-colindex` among the visible columns, 0 when hidden). A hidden column keeps its id, order and pin, so showing it returns it to its place. The caller renders only the cells `visible_order` lists and states each `colIndex` from `aria_col_index`; no TSX prop is added. |
| `cell_edit.hpp` | `EditSession`: `begin` (one cell, by row id and column), `set_draft`, `commit(valid)` (Committed or Rejected), `cancel`. |

## 5. Accessibility rules

| Id | Rule | Criterion |
|---|---|---|
| AR1 | The container is `role="grid"` named by `label` with `aria-rowcount` (rows plus the header), `aria-colcount`, `aria-multiselectable` and `aria-busy`. The tokens `grid` and `gridcell` are aliases of the table and cell roles in the accessibility tree ([ADR-109](../../../decisions/ADR-109-data-grid.md)), so counts and positions are derived as for a table. | 1.3.1, 4.1.2 |
| AR2 | Rows are `row` with `aria-rowindex` (header 1, data `index + 2`) and `aria-selected`; head cells `columnheader` (with `aria-colindex`); body cells `gridcell`; the body `rowgroup`. | 1.3.1 |
| AR3 | Each body row of a paged (eager) body is one stop of a `focusGroup="vertical"`: Up, Down, Home, End move; Space selects; Enter activates. A `VirtualList` body has no focus group, so its realized rows are ordinary tab stops until the engine gives a virtual list one (`move_row_cursor` is the model). | 2.1.1 |
| AR7 | With cell navigation each cell is a stop of a `focusGroup="grid"` body: one Tab stop, Left and Right move in the row, Up and Down keep the column, Home and End are the row ends, Ctrl+Home and Ctrl+End the first and last cell, Page Up and Down ten rows, no wrap. A focused `textbox` (the cell editor) keeps its keys. Enter or F2 starts editing. | 2.1.1 |
| AR8 | The editor is a `TextInput` (`tdg-editor`) the caller swaps into the cell (see `DataGridEditRow`: a callback prop cannot carry a string, so the caller holds the draft); it is a `textbox` that takes focus when it appears; the move handle is a `button` named "<moveLabel> <label>". | 2.1.1, 4.1.2 |
| AR4 | The sort control is a `button` named "<label>" or "<label>, sorted ascending|descending" (no bridge maps `aria-sort` yet); the resize handle is a focusable `separator` named "<resizeLabel> <label>" with `aria-valuenow/min/max`. | 2.1.1, 4.1.2 |
| AR5 | The select-all box is a `checkbox` named by `selectAllLabel` with `aria-checked` true, mixed or false; the per-row mark is `aria-hidden` (the row carries `aria-selected`). | 4.1.2 |
| AR6 | The loading and empty overlays are `status` regions named by `loadingLabel` and `emptyLabel`. | 4.1.3 |

## 6. Anatomy, parts and theming

| Part | Mapping | Notes |
|---|---|---|
| `tdg`, `tdg-comfortable`, `tdg-compact` | target | Bordered frame and density |
| `tdg-frame`, `tdg-grid` | target | Overlay anchor and the table |
| `tdg-body` | target | Class the caller gives the body rowgroup: a column of non-shrinking rows (a scrolling body also gets a height and `overflow-y: auto`) |
| `tdg-fixed`, `tdg-flex` | target | A cell with a `width` and one that shares the free width |
| `tdg-row` (+ `-head`, `-body-row`, `-on`) | target | Rows |
| `tdg-cell`, `tdg-hcell`, `tdg-align-<align>` | target | Cells |
| `tdg-sortbtn`, `tdg-sorticon`, `tdg-grip` | target | Header controls |
| `tdg-checkcell`, `tdg-check` | target | Selection column |
| `tdg-scroll`, `tdg-pin-start`, `tdg-pin-end`, `tdg-cell-nav`, `tdg-mover`, `tdg-editor` | target | Scrolling frame, pinned zone edge, focusable cell ring, move handle, the editor text box look |
| `tdg-overlay` (+ `-loading`, `-empty`), `tdg-foot`, `tdg-summary` | target | Overlays and footer |

- **Attributes:** `role`, `aria-label`, `aria-rowcount`, `aria-colcount`, `aria-rowindex`, `aria-multiselectable`, `aria-busy`, `aria-selected`, `aria-checked`, `aria-valuenow`, `aria-valuemin`, `aria-valuemax`.
- **Tokens read:** `--border`, `--border-strong`, `--border-width`, `--radius-md`, `--radius-sm`, `--surface`, `--surface-sunken`, `--surface-raised`, `--accent`, `--on-accent`, `--on-surface`, `--on-surface-muted`, `--focus-ring`, `--space-1`, `--space-2`, `--control-height`, `--control-padding-x`, font and line-height tokens.

## 7. Relationships

Composes `View`, `Text` and `Pagination`. Hosts a `VirtualList` supplied by the caller. Sibling of [Table](Table.md) (static) and `List`.
The models are for a developer-owned class or service; they feed the props.

## 8. Verification map

| Rule | Test | States | Failure signal |
|---|---|---|---|
| FR8, section 4.2 paging | `data_grid_page_model` | empty, partial last page, stale page | wrong window |
| FR2 | `data_grid_sort_state`; `gallery_datagrid_runtime` (sort cycle on the page) | none, ascending, descending | wrong order or state |
| FR5, FR6 | `data_grid_selection_model`; `gallery_datagrid_runtime` | single, multiple, range, across pages | wrong ids |
| FR3, FR4 | `data_grid_column_sizing`; `gallery_datagrid_runtime` (key resize) | clamp, drag delta | wrong width |
| AR3 | `data_grid_row_cursor` | ends, pages | wrong row |
| FR10 to FR12, AR7, AR8 | `gallery_datagrid_runtime` (editable grid), `focus_scope` (grid group), `data_grid_cell_cursor`, `data_grid_column_layout`, `data_grid_column_visibility`, `data_grid_cell_edit` | pinned, flipped, editing | wrong focus, order or edit |
| FR9 at scale | `data_grid_large` (one million rows) | page, range select, capacity, 200k sort | wrong window or ids |
| FR7, FR8, FR9, AR1 to AR6 | `gallery_datagrid_runtime` | page 1 and 3, sorted, selected, empty, loading, virtual window | wrong role, name, count or rows |
| compile | `library_data_grid` | lower, validate, generate | diagnostic |
| look | `gallery_golden_datagrid_light`, `gallery_golden_datagrid_dark` (lavapipe) | all five grids | pixel diff |

## 9. Current state

Implemented: the seven TSX parts, the stylesheet, the models, the gallery page (`--page datagrid`), the six
`aria-*` schema props, the `grid` and `gridcell` role tokens, `focusGroup="grid"` two-dimensional roving, the fixed-header scrolling frame,
column reorder, pinned zones (order and edge), inline editing and a one-million-row model check.

Not done: a distinct `Role::Grid` and platform mapping of `aria-sort`, `aria-rowcount` and `aria-rowindex` (the attributes are stored
on the node; `grid` reuses the table role); a `VirtualList` takes no `focusGroup`, so a virtualized body keeps tab stops and
`move_cell_cursor` is the model for it; pinned columns do not stay in view under horizontal scrolling (the engine has no sticky
positioning, so a pinned zone is an ordering and an edge, and the grid does not scroll sideways); pointer drag of a handle is wired
but only the key path is tested headless; RTL mirroring of the grip (it sits at the physical right edge); a typed row adapter once
record props exist.

### 9.1 Server data gaps (proposed, not implemented)

The frame takes one `loading` flag and a required `total`. Server data needs more
([async-data-v1](../async-data-v1.md) sections 5, 6 and 8.1):

| Gap | Today | Proposed |
|---|---|---|
| Failed first load | `total === 0` and not `loading` shows the empty overlay, so a failure reads as "No rows" unless the caller swaps `emptyLabel` | `errorLabel` (non-empty means failed), `retryLabel`, `onRetry`; the error replaces the empty overlay |
| Failed refresh | Nothing to show | Keep the rows and show a bar with the error and retry |
| Refresh or next page with rows shown | `loading` covers the body | `refreshing`: rows stay, a thin bar shows, `aria-busy` is set |
| Measured progress | Text overlay only | `progress` (int, -1 unknown), drawn as `ProgressBar`; values from [`useProgress`](../async-status-v1.md) |
| Cursor paging, unknown total | `total` drives the page count, the summary and `aria-rowcount` | `total` -1 (`aria-rowcount` -1); previous and next from `CursorDataGrid` (section 9.2) |

The previous page's rows stay until the new page arrives ([async-status-v1](../async-status-v1.md) ST10, not
implemented), so a page change is a `refreshing` state.

### 9.2 Footer slot and variants (accepted, not implemented)

[ADR-155](../../../decisions/ADR-155-data-grid-footer-slot-and-variants.md) keeps the frame small: it takes
a `footer` slot, and paging moves to components that fill it. Until that is built, sections 1 to 9 describe
the code, with the paging props on `DataGrid`.

| Component | Adds to the frame | Footer |
|---|---|---|
| `DataGrid` | `footer?: ReactNode` | The caller's content, or none |
| `PagedDataGrid` | `page`, `pageSize`, `onPageChange`, `pagesLabel`, `ofLabel` | Summary and `Pagination` |
| `CursorDataGrid` | `hasPreviousPage`, `hasNextPage`, `onPreviousPage`, `onNextPage` and their labels | Previous and next buttons |

### 9.3 Editing (proposed, not implemented)

Save behaviour, validation, save policy and the inline and dialog modes are proposed in
[data-grid-editing-v1](../data-grid-editing-v1.md).

### 9.4 String row keys (accepted, not implemented)

[ADR-160](../../../decisions/ADR-160-option-collections.md): a row key is an integer or a string. The grid
receives no records, so it needs no `getKey`: each row component passes its own key, `rowId={code}`, and its
prop type declares the type.

- The type of `rowId` picks the row variant, and `onSelect` and `onActivate` report that type. Integer
  callers do not change (AV1).
- A row callback annotated with another type is a compile error. There is no grid-wide check that all rows use
  one type.
- The C++ models keep their integer ids. A `RowKeyTable` gives each string key an id, stable across sorting and
  paging, and converts back at the boundary, so no string is compared per frame. It is cleared with the
  selection and drafts.

### 9.5 Summary row (proposed, not implemented)

A row of totals under the columns, such as a sum or a count. It is not the `footer` slot of section 9.2, which
is below the grid and holds paging.

```tsx
<DataGrid label="Orders" total={total} columnCount={2} scroll summaryRows={1}>
  <DataGridHeader>...</DataGridHeader>
  <VirtualList role="rowgroup">...</VirtualList>
  <DataGridSummary>
    <DataGridSummaryCell width={200}><Text>Total</Text></DataGridSummaryCell>
    <DataGridSummaryCell width={120} align="end"><Text>{amountTotal}</Text></DataGridSummaryCell>
  </DataGridSummary>
</DataGrid>
```

| Id | Rule |
|---|---|
| SR1 | A summary cell takes the same `width`, `align`, `pin` and `colIndex` as its column, so it follows resize, reorder and hiding. Its content is any node. |
| SR2 | With `scroll`, the summary stays outside the scrolling body, at the bottom, like the header at the top. |
| SR3 | It is a `rowgroup` with a `row`; `summaryRows` on the grid adds it to `aria-rowcount`, and its `aria-rowindex` follows the last data row. |
| SR4 | A summary row is not selectable and is not counted in `total` or in paging. |
| SR5 | The grid computes nothing. The caller passes the values; with server paging the totals of the whole result must come from the server, and a total of one page is labelled as such. |

## 10. Decisions and open questions

- DEC1 ([ADR-109](../../../decisions/ADR-109-data-grid.md)): controlled parts plus plain C++ models, no `DataGrid<T>`.
- DEC2: client paging uses an eager body (a page is small); a `VirtualList` source cannot be derived, so a long scrolling grid does not page.
- DEC3 (ADR-109 update): the grid uses `grid`/`gridcell` tokens that alias the table roles; cell navigation is a `focusGroup="grid"` engine mode, not a model the TSX calls.
- DEC4: the sticky header is structural (the header sits outside the scroll container), because the engine lays `position: sticky` out as `relative`.
- Open: a numeric `ceil` helper is spelled `floor((a + b - 1) / b)` because the expression language has no integer division.