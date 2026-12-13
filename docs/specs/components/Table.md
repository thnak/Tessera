# Table

The tier-3 static data table component of [ADR-064](../../../decisions/ADR-064-astryx-style-component-system.md) item 3,
written against the [template](_template.md).

```text
component: Table
family: Table and List
tier: 3
status: implemented-pending-verification
implementation: complete (packages/tessera-ui/Table.tsx, TableRow.tsx, TableCell.tsx, TableHeadCell.tsx, table.css)
verified_by: []
```

## 1. Contract at a glance

| Aspect | Contract | Rules |
|---|---|---|
| Props | `Table`: `caption`, `showCaption`; `TableRow`: `header`, `striped`, `selected`; `TableCell`/`TableHeadCell`: `align` | section 3 |
| Behavior | Static, stateless; equal-width columns; no sorting, selection input or virtualization | FR1 to FR5 |
| Accessibility | `table` named by `caption`; `row`, `columnheader`, `cell` | AR1 to AR3 |
| Theming | Parts `ttbl*` in `table.css`, tokens only | section 6 |
| Compatibility | A closed prop shape is never removed in a minor release | AV1 |

## 2. Intent and ownership

A Table shows a small grid of static facts (a spec sheet, a settings summary). It is not a data grid
(no sort, edit, resize or virtual rows; see [DataGrid](DataGrid.md)) and not the HTML `table` alias, which the engine lays out with
its own table engine.

- **Owns:** the table name and role, the row and cell roles, the column sharing, the header, band and selected looks.
- **Does not own:** the row data, the selection (the caller sets `selected` on a row), sorting, or the zebra index (the caller sets `striped` on every second row).

## 3. Public concepts

| Concept | Closed values or type | Default | Meaning | Invalid value |
|---|---|---|---|---|
| `Table.caption` | text | required | Accessible name and visible title | Compile error when missing |
| `Table.showCaption` | boolean | true | Draws the caption above the grid; the name stays either way | n/a |
| `TableRow.header` | boolean | false | Header row look (sunken surface) | n/a |
| `TableRow.striped` | boolean | false | Alternate band | n/a |
| `TableRow.selected` | boolean | false | Highlight and `aria-selected` | n/a |
| `TableCell.align`, `TableHeadCell.align` | `"start"`, `"center"`, `"end"` | `"start"` | Inline-axis alignment; `end` for numbers | An unknown value has no rule (start) |

Children: `Table` takes rows, a row takes cells, a cell takes any content (usually `<Text>`).

## 4. Behavior rules

| Id | Rule | Reason |
|---|---|---|
| FR1 | Every cell MUST take an equal share of its row (`flex: 1 1 0`), so a column lines up across rows that have the same cell count. | No table engine under library host nodes. |
| FR2 | `showCaption=false` MUST hide the caption but keep the table named. | Name and look are separate. |
| FR3 | `header` MUST only change the look of a row; the header cells are `TableHeadCell`s. | Role comes from the cell. |
| FR4 | `selected` MUST set `aria-selected` and the raised look; it MUST NOT call anything. | Rows are display-only. |
| FR5 | Nothing in Table MUST take focus or a tab stop. | No operable content. |

| State | Carried by | Painted by |
|---|---|---|
| header | `ttbl-row-head` | `ttbl-row-head` |
| striped | `ttbl-row-alt` | `ttbl-row-alt` |
| selected | `aria-selected`, `ttbl-row-on` | `ttbl-row-on` |

ORD1: `selected` beats `striped`, which beats `header`'s tint only by source order (selected is last). AV1: a theme may change
tints and spacing, not roles. PR1: a table allocates one node per row and cell once; nothing per frame.

## 5. Accessibility rules

| Id | Rule | Criterion |
|---|---|---|
| AR1 | The container is `role="table"` named by `caption`. | 1.3.1 |
| AR2 | Rows are `row`, header cells `columnheader`, body cells `cell`; the a11y tree derives positions. | 1.3.1 |
| AR3 | Header text is muted but bold; contrast comes from `--on-surface-muted` on `--surface-sunken`. | 1.4.3 |

## 6. Anatomy, parts and theming

| Part | Mapping | Notes |
|---|---|---|
| `ttbl` | target | The bordered column |
| `ttbl-caption` | target | Title row |
| `ttbl-row` (+ `-head`, `-alt`, `-on`) | target | Row and its states |
| `ttbl-cell`, `ttbl-hcell`, `ttbl-cell-<align>` | target | Cells |

- **Attributes:** `role`, `aria-label`, `aria-selected` (rows).
- **Tokens read:** `--border`, `--border-width`, `--radius-md`, `--surface`, `--surface-sunken`, `--surface-raised`, `--accent`, `--on-surface`, `--on-surface-muted`, `--space-2`, `--control-height`, `--control-padding-x`, font and line-height tokens.

## 7. Relationships

Composes View and Text only. No hooks. Sibling of List/ListItem.

## 8. Verification map

| Rule | Test | States | Failure signal |
|---|---|---|---|
| FR1 to FR5, AR1 to AR3 | Evidence gap: headless test and gallery page pending integration (registration note) | all | wrong role or name |

## 9. Current state

Implemented, not yet built or registered. Gaps: no `display: table` layout (host nodes sit between table and rows),
no `aria-sort`, no row header cells, no zebra by index.

## 10. Decisions and open questions

- DEC1: flex rows with equal cells instead of the table engine, because component hosts break `display: table-row` parentage.
- Open: component hosts are `display: contents` by default now (ADR-136), so the type-selector question is answered; whether the real table engine's parentage survives a contents host is still open (the grid engine today treats a contents item as a plain item, see ADR-136's consequences).
