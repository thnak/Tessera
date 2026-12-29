# TreeTable

The data grid with hierarchical rows of the stage 4 catalogue
([component-library](../../design/component-library.md) section 3), written against the
[template](_template.md). It builds on [`DataGrid`](DataGrid.md) and follows the [`Tree`](Tree.md)
branch/leaf split.

```text
component: TreeTable
family: Table and List
tier: 4
status: current
implementation: complete (packages/tessera-ui/TreeTable.tsx, TreeTableRow.tsx, TreeTableLeaf.tsx, tree-table.css)
verified_by: [gallery_data_views_runtime, gallery_golden_data_views_light]
```

## 1. Contract at a glance

| Aspect | Contract | Rules |
|---|---|---|
| Props | `TreeTable`: a `DataGrid` without paging; rows: `rowId`, `index`, `name`, `level`, `expanded`, `selected` | section 3 |
| Behavior | Expansion and selection are controlled; the caller renders the visible rows | FR1 to FR5 |
| Keyboard | Up/Down/Home/End rove; Right/Left open and close; Space selects; Enter activates | AR3 |
| Accessibility | `treegrid` of `row`s with `aria-level`; branches add `aria-expanded` | AR1 to AR4 |

## 2. Intent and ownership

A TreeTable shows records that nest (files, tasks, a bill of materials) with columns.

- **Owns:** the first column (indent, twisty, name), the row roles and states, the row keys.
- **Does not own:** the data, which rows are visible, expansion or selection state, sorting, the
  other cells (`DataGridCell`s) or the header (`DataGridHeader`).

## 3. Public concepts

| Concept | Closed values or type | Default | Meaning | Invalid value |
|---|---|---|---|---|
| `label`, `total`, `columnCount` | text, int, int | required | As `DataGrid`; `total` is the number of visible rows | Compile error when missing |
| `density`, `scroll`, `selectable`, `loading`, `loadingLabel`, `emptyLabel` | as `DataGrid` | `selectable` is "single" | As `DataGrid` | As `DataGrid` |
| `rowId`, `index` | int | required | Stable key; 0-based position among the visible rows | n/a |
| `name` | text | required | First column text and the row's accessible name | Compile error when missing |
| `level` | 1 to 6 | 1 | Depth: indent and `aria-level` | Clamped to 1..6 |
| `nameWidth` | px | 0 | Width of the first column; equals the first head cell's `width` | 0 shares the free width |
| `expanded` (`TreeTableRow`) | boolean | false | Open state, caller owned | n/a |
| `onToggle`, `onSelect`, `onActivate` | `(id: int) => void` | none | Toggle asked; row chosen; row opened | n/a |
| `expandLabel`, `collapseLabel` | text | "Expand", "Collapse" | Twisty name, followed by `name` | n/a |
| `children` | nodes | required | `TreeTable`: header and row group; rows: the other cells | n/a |

## 4. Behavior rules

| Id | Rule | Reason |
|---|---|---|
| FR1 | The component MUST NOT keep expansion or selection state. | A long tree is windowed by the caller's list. |
| FR2 | A click on the twisty MUST call `onToggle` and MUST NOT select the row. | Two targets, two intents. |
| FR3 | A click on the row MUST call `onSelect` and MUST NOT toggle. | Same. |
| FR4 | Right MUST toggle only a closed branch and Left only an open one. | Treegrid keys are not toggles. |
| FR5 | A `TreeTableLeaf` MUST carry no `aria-expanded`. | It has nothing to open. |

| State | Carried by | Painted by |
|---|---|---|
| expanded | `aria-expanded` | twisty "-" |
| selected | `aria-selected`, `tdg-row-on` | raised surface, accent edge |

PR1: one row is one row node, a name cell and the caller's cells; nothing per frame.

## 5. Accessibility rules

| Id | Rule | Criterion |
|---|---|---|
| AR1 | The container is a `treegrid` (`DataGrid` with `tree`) named by `label`; rows are `row` named by `name`. | 1.3.1 |
| AR2 | Each row carries `aria-level`, which the accessibility tree hands to UIA and AT-SPI; a branch also `aria-expanded`. | 4.1.2 |
| AR3 | The row group (`focusGroup="vertical"`) is one Tab stop; keys act only while the row holds focus. | 2.1.1 |
| AR4 | The twisty is a named `button` outside the Tab order (Right/Left are its keyboard form). | 2.1.1 |

## 6. Anatomy, parts and theming

| Part | Mapping | Notes |
|---|---|---|
| `tdg-row` | target | As `DataGrid` |
| `tdtt-name`, `tdtt-level-<n>` | target | First column box and its indent (`--space-4` per level) |
| `tdtt-twisty`, `tdtt-spacer`, `tdtt-label` | target | Glyph box, its blank on a leaf, the name |

- **Tokens read:** `--space-1`, `--space-4`, `--on-surface`, `--on-surface-muted`, and those of `datagrid.css`.

## 7. Relationships

Composes `DataGrid`, `DataGridCell`; the caller composes `DataGridHeader`, `DataGridHeadCell` and a
`View` or `VirtualList` with `role="rowgroup"`. A `VirtualList` item needs a caller component with
scalar props around the row (#1219), as for `DataGridRow`.

## 8. Verification map

| Rule | Test | States | Failure signal |
|---|---|---|---|
| FR1 to FR5, AR1 to AR4 | `gallery_data_views_runtime` (generated page, real `InputRouter`) | open, closed, selected, windowed | Wrong rows, state or focus |
| Look | `gallery_golden_data_views_{light,dark,high_contrast}` | per theme | Pixel difference |

## 9. Current state

Implemented. Gaps:

- The accessibility tree records only that a node is expanded, so a closed branch looks like a
  leaf to assistive technology (the same for `Tree` and `Details`): no AT-SPI `EXPANDABLE` and
  no UIA ExpandCollapse pattern.
- Android has no level property, so its mapping does not carry the depth.
- No Left-to-parent or Right-to-first-child focus moves; six levels of indent; no flattening model
  (the caller decides which rows are visible).

## 10. Decisions and open questions

- DEC1: controlled expansion, unlike `TreeItem`, because rows are siblings in one row group and a
  list windows them.
- DEC2: role `treegrid` (owner decision 2026-12-29).
