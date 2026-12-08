# DataGrid

The tier-4 data grid of [ADR-109](../../../decisions/ADR-109-data-grid.md) (issue #1531), written against the
[template](_template.md). It supersedes [Table](Table.md) for any list that sorts, selects, pages or scrolls.

```text
component: DataGrid (DataGridHeader, DataGridHeadCell, DataGridRow, DataGridCell) and the tessera_data_grid models
family: Table and List
tier: 4
status: current
implementation: partial (packages/tessera-ui/DataGrid*.tsx, datagrid.css; include/tessera/ui/data_grid, src/ui/data_grid)
verified_by: [data_grid_page_model, data_grid_sort_state, data_grid_selection_model, data_grid_column_sizing, data_grid_row_cursor, library_data_grid, gallery_datagrid_runtime, gallery_golden_datagrid_light, gallery_golden_datagrid_dark]
```

## 1. Contract at a glance

| Aspect | Contract | Rules |
|---|---|---|
| Props | Frame: `label`, `total`, `columnCount`, `density`, `selectable`, `loading`, `page`, `pageSize`, `onPageChange`; parts in section 3 | section 3 |
| Behavior | Controlled, keyed by `rowId`; sort, select, resize, page, loading and empty overlay | FR1 to FR9 |
| Accessibility | `table` with counts, `row`, `columnheader`, `cell`, `rowgroup`; keyboard on rows, sort button and handle | AR1 to AR6 |
| Models | C++ paging, sort, selection by id, column sizing, row cursor | section 4.2 |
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
| `DataGridCell.width`, `align` | int px, align | 0, `"start"` | Must match the column's header `width` | none |

Children: `DataGrid` takes one `DataGridHeader` and a body (give it `className="tdg-body"`, and a height for a scrolling one); the body is a `VirtualList role="rowgroup"` of caller row components (long grids; a `VirtualList` takes no `focusGroup`, so its rows are tab stops) or a `View role="rowgroup" focusGroup="vertical"` of
`DataGridRow`s (one page). `DataGridHeader` takes head cells, `DataGridRow` takes cells (the cell template), a cell any content.
The five part hosts are `display: contents` (the type selectors at the top of `datagrid.css`; a component host sizes to its content, so the cell's `width` or flex-grow would never reach the row), and a caller's row component needs the same rule. A row inside a `VirtualList` is a caller component with scalar props that renders `DataGridRow` (the item template takes one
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

## 5. Accessibility rules

| Id | Rule | Criterion |
|---|---|---|
| AR1 | The container is `role="table"` named by `label` with `aria-rowcount` (rows plus the header), `aria-colcount`, `aria-multiselectable` and `aria-busy`. The engine has no `grid` role token ([ADR-109](../../../decisions/ADR-109-data-grid.md)), so the table roles stand in. | 1.3.1, 4.1.2 |
| AR2 | Rows are `row` with `aria-rowindex` (header 1, data `index + 2`) and `aria-selected`; head cells `columnheader`; body cells `cell`; the body `rowgroup`. | 1.3.1 |
| AR3 | Each body row of a paged (eager) body is one stop of a `focusGroup="vertical"`: Up, Down, Home, End move; Space selects; Enter activates. A `VirtualList` body has no focus group, so its realized rows are ordinary tab stops until the engine gives a virtual list one (`move_row_cursor` is the model). | 2.1.1 |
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
| FR7, FR8, FR9, AR1 to AR6 | `gallery_datagrid_runtime` | page 1 and 3, sorted, selected, empty, loading, virtual window | wrong role, name, count or rows |
| compile | `library_data_grid` | lower, validate, generate | diagnostic |
| look | `gallery_golden_datagrid_light`, `gallery_golden_datagrid_dark` (lavapipe) | all four grids | pixel diff |

## 9. Current state

Implemented: the five TSX parts, the stylesheet, the models, the gallery page (`--page datagrid`) and the six `aria-*` schema props.

Not done: cell-level (2D) keyboard navigation; a `Role::Grid` and platform mapping of `aria-sort`, `aria-rowcount` and `aria-rowindex`
(the attributes are stored on the node); a sticky header over a scrolling body (the header is above the body); pointer drag of a
handle is wired but only the key path is tested headless; column reorder, pinned columns, inline editing; RTL mirroring of the
grip (it sits at the physical right edge).

## 10. Decisions and open questions

- DEC1 ([ADR-109](../../../decisions/ADR-109-data-grid.md)): controlled parts plus plain C++ models, no `DataGrid<T>`.
- DEC2: client paging uses an eager body (a page is small); a `VirtualList` source cannot be derived, so a long scrolling grid does not page.
- Open: a numeric `ceil` helper is spelled `floor((a + b - 1) / b)` because the expression language has no integer division.