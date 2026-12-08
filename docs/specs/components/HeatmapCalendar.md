# HeatmapCalendar

A component spec in the [template](_template.md) format (ADR-064 item 4). A contribution-style activity grid:
weeks as columns, weekdays as rows, each day a square shaded by a level from 0 to 4. A read-only data view
(no selection) with month and weekday labels and a legend.

```text
component: HeatmapCalendar (HeatmapColumn, HeatmapCell)
family: Input
tier: 4
status: implemented-pending-verification
implementation: complete, packages/tessera-ui/{HeatmapCalendar,HeatmapColumn,HeatmapCell}.tsx, heatmap-calendar.css
verified_by: [date_views_math, library_date_views, date_views_headless (pending registration)]
```

## 1. Contract at a glance

| Aspect | Contract | Rules |
|---|---|---|
| Props | `label`, `start`, `levels`, `weeks`, `firstDay`, `weekdays`, `monthNames`, `showWeekdays`, `showMonths`, `showLegend`, `legendLabel`, `lessLabel`, `moreLabel` | section 3 |
| Data | `levels: int[]` aligned to `start` (`yyyymmdd`): `levels[i]` is day `start + i` | FR1 |
| Behavior | Layout by weekday, cap 53 weeks, clamp levels 0 to 4 | FR2 to FR5 |
| Accessibility | Tooltip-free: a `group`, each day an `img` named "yyyy-mm-dd: level" | AR1 to AR4 |
| Theming | Level 0 sunken, levels 1 to 4 accent at rising opacity | section 6 |

## 2. Intent and ownership

- **Owns:** the layout (which day sits in which column and row), the labels and the legend.
- **Does not own:** the data (the app supplies one level per day, already bucketed), the clock, locale,
  selection or drill-down (V1 is read-only), a tooltip (the name of each cell replaces it).

## 3. Public concepts

| Prop | Type | Default | Meaning |
|---|---|---|---|
| `label` | string | required | Group name |
| `start` | int `yyyymmdd` | required | The date of `levels[0]` |
| `levels` | int list | required | One level per consecutive day from `start`; clamped to 0..4 |
| `weeks` | int 1..53 | 53 | Columns shown; clamped (a year is 53 weeks at most) |
| `firstDay` | int 0..6 | 1 | First row: 0 Sunday to 6 Saturday; clamped |
| `weekdays` | string list | Su..Sa | Seven unique names, Sunday first (label column) |
| `monthNames` | string list | Jan..Dec | Twelve unique names (column heads) |
| `showWeekdays`, `showMonths`, `showLegend` | bool | true | Decorations |
| `legendLabel`, `lessLabel`, `moreLabel` | string | English | Legend group name and its two end labels |

**Layout.** The first column holds `lead` blanks (`lead` = weekday offset of `start` from `firstDay`, 0 to 6) so
`levels[0]` sits in the row of its weekday. Slot `s = lead + i` is column `s / 7`, row `s % 7`. At most
`weeks * 7 - lead` values are shown (371 at most); later values are ignored. Each cell's day is
`start + i`, computed from the `DateOnly` day count (floor and multiply only). A month name heads the column
that holds the 1st of a month.

## 4. Behavior rules

| Id | Rule | Reason |
|---|---|---|
| FR1 | `levels[i]` MUST describe day `start + i`; `start` is `yyyymmdd`. | One aligned array |
| FR2 | Each value MUST sit in exactly one column, in the row of its weekday for `firstDay`. | Proved by `date_views_math` |
| FR3 | The grid MUST show at most 53 columns; excess values are ignored. | Bounded work (371 cells) |
| FR4 | A level outside 0..4 MUST paint as the nearest of 0 and 4; the cell name keeps the given number. | Safe data |
| FR5 | A month name MUST head the column that contains the 1st, and only while that column has values. | Orientation |

| State | Carried by | Painted by |
|---|---|---|
| level n | `thm-l<n>` on the cell, the number in its name | level 0 sunken surface, 1 to 4 accent opacity .3, .5, .75, 1 |
| leading blank | `thm-blank`, `aria-hidden` | transparent |

## 5. Accessibility rules

| Id | Rule | Criterion |
|---|---|---|
| AR1 | The widget MUST be a `group` named `label`. | 1.3.1 |
| AR2 | Each day MUST be an `img` named "yyyy-mm-dd: level" so the value is readable without hover (no tooltip). | 1.1.1 |
| AR3 | Weekday labels, month heads, blanks and legend squares MUST be `aria-hidden`; the legend is a named group. | 1.3.1 |
| AR4 | Level MUST NOT rely on color alone: the number is in each cell's name, and the legend explains the scale. A table version of the data is the app's job for readers who need to scan it. | 1.4.1 |

Not focusable and not keyboard-operable in V1: it has no action to perform.

## 6. Anatomy, parts and theming

`thm`, `thm-scroll`, `thm-body`, `thm-weekdays`, `thm-wd`, `thm-grid`, `thm-col`, `thm-colhead`, `thm-month`,
`thm-cell`, `thm-l0` to `thm-l4`, `thm-blank`, `thm-legend`, `thm-legend-text`. Tokens: surface-sunken, border, accent,
radius-sm, space-1/2, control-height-compact, font label tokens, on-surface-muted. The 12 px square and 2 px
gap are data-density sizes. Levels 1 to 4 use opacity steps over the accent token, so every theme, accent and
dark mode works with one rule set. Logical properties only; no motion.

## 7. Relationships

Composes `View`/`Text`/`Scroll`; `HeatmapColumn` (one week) holds a `HeatmapCell` list, so the grid is two list
levels in two components. `windowing="off"` on the grid because the columns keep state.

## 8. Verification map

| Rule | Test |
|---|---|
| FR1, FR2, FR3, FR5 (slot layout, day numbers, 53 weeks, month rule) | `date_views_math` against `DateOnly` |
| Lowering, validation, codegen | `library_date_views` |
| FR4, AR1 to AR4 | Evidence gap: gallery headless test pending registration (_registration/DateViews.txt) |

## 9. Current state

Implemented, pending verification. Limits:

- **No `%` and no `formatNumber` in generated code yet**: remainders are `x - n * floor(x / n)` and ISO names are built from ints with a zero-pad ternary.
- **Props are scalars or same-type arrays only** (no record props), so dates travel as `int` keys and names as `string[]`; the subset has no date type.
- **One list level per template**: grids are an outer list of row or column components, each holding the inner list.
- **At most 53 weeks and 371 values**; at that size the grid is 53 column components of up to 7 cells, built with
  `windowing="off"`. Past a year a caller pages the data.
- **Not pixel verified**: month labels are wider than a 12 px column and rely on overflow visible; the opacity
  steps are literal, not tokens.
- No selection, hover, tooltip or keyboard in V1; no per-cell custom label.
- The indexed slice `levels.slice(a, b)` is the only list access (the subset rejects indexing).
- Levels are given, not computed: bucketing counts into 0 to 4 is the app's job.

## 10. Decisions and open questions

- **DEC1:** `levels` aligned to `start` instead of a list of records: props are scalar or same-type arrays.
- **DEC2:** `role="img"` cells named with the value replace a tooltip (a11y without hover).
- **Open:** an interactive mode (`onPick(date)` with roving focus) once the library has a roving-grid recipe for 371 cells.
