# MonthPicker

A component spec in the [template](_template.md) format (ADR-064 item 4). A twelve-month grid with a year
header for picking one month; the sibling of [Calendar](Calendar.md) one level up, and the body of a
month-and-year popup.

```text
component: MonthPicker (MonthPickerRow, MonthPickerCell)
family: Input
tier: 4
status: implemented-pending-verification
implementation: complete, packages/tessera-ui/{MonthPicker,MonthPickerRow,MonthPickerCell}.tsx, monthpicker.css
verified_by: [date_views_math, library_date_views, date_views_headless (pending registration)]
```

## 1. Contract at a glance

| Aspect | Contract | Rules |
|---|---|---|
| Props | `label`, `value`, `defaultValue`, `controlled`, `today`, `viewYear`, `min`, `max`, `monthNames`, `prevLabel`, `nextLabel`, `disabled`, `onChange`, `onPick` | section 3 |
| Month type | An `int` key `yyyymm`, 0 for none | FR1 |
| Behavior | Year navigation, pick a month, min/max | FR2 to FR6 |
| Accessibility | `group` > `grid` > `row` > `gridcell` with a button per month | AR1 to AR5 |
| Keyboard | Tab enters the grid once, arrows rove, PageUp/PageDown change year | AR3 |

## 2. Intent and ownership

- **Owns:** the shown year, the uncontrolled selection, the month cell states.
- **Does not own:** the clock (`today` is a prop), locale (names are a prop), a day or range, the popup
  (put it in a Popover or an `<Overlay>` as [DatePicker](DatePicker.md) does).

## 3. Public concepts

| Prop | Type | Default | Meaning |
|---|---|---|---|
| `label` | string | required | Group and grid name |
| `value`, `defaultValue`, `controlled` | int, int, bool | 0, 0, false | Selection: uncontrolled from `defaultValue`, or caller-owned |
| `today` | int `yyyymm` | 0 | Marks that month (`aria-current="date"`); 0 marks none |
| `viewYear` | int | 0 | Year shown at mount; else the value, `defaultValue`, `today`, else 1970 |
| `min`, `max` | int `yyyymm` | 0 | Inclusive bounds; 0 is unbounded |
| `monthNames` | string list | English | Twelve unique names, January first |
| `prevLabel`, `nextLabel` | string | English | Header button names |
| `disabled` | bool | false | No picking; year buttons still work |
| `onChange` | `(value: int) => void` | none | The pick, only when it changes |
| `onPick` | `(value: int) => void` | none | Every pick, even of the current month |

**Month key.** `202612` orders and compares like the month; C++ converts with
`DateOnly::make(key / 100, key % 100, 1)` (`include/tessera/time/date_only.hpp`). An invalid key
(month 13) selects nothing.

## 4. Behavior rules

| Id | Rule | Reason |
|---|---|---|
| FR1 | A month MUST be the `yyyymm` int; 0 MUST mean none. | One orderable value |
| FR2 | The grid MUST list the twelve months once each, four rows of three, in `monthNames` order. | Layout is data |
| FR3 | A month outside `min`/`max` MUST be `aria-disabled` and MUST NOT call `onChange`/`onPick`. | Range contract |
| FR4 | The header buttons MUST move one year and MUST be disabled at the year of `min` (previous) or `max` (next). | No dead year |
| FR5 | A pick MUST set the selection (uncontrolled), call `onChange` only when it changed, and call `onPick` always. `controlled` shows `value` and only reports. | Same as Calendar |
| FR6 | The shown year does not follow a later change of `value`/`viewYear`; it is the user's. | No jumps while browsing |

| State | Carried by | Painted by |
|---|---|---|
| selected | `aria-selected` on the cell, `tmp-month-selected` | accent fill |
| current month | `aria-current="date"`, `tmp-month-today` | accent ring |
| disabled | `aria-disabled`, `tmp-month-disabled` | dimmed |

## 5. Accessibility rules

| Id | Rule | Criterion |
|---|---|---|
| AR1 | The widget MUST be a `group` named `label` holding a `grid` of `row`s of `gridcell`s. | 1.3.1 |
| AR2 | Each month MUST be a `button` named "<month name> <year>". | 4.1.2 |
| AR3 | The grid is a `focusGroup="both"`: one Tab stop, arrows move among enabled months; PageUp/PageDown change the year. Enter and Space pick. | 2.1.1 |
| AR4 | The year title is a polite `status` so a year change is announced. | 4.1.3 |
| AR5 | Selection and the current month MUST NOT rely on color alone: a fill plus `aria-selected`, a ring plus `aria-current`. | 1.4.1 |

## 6. Anatomy, parts and theming

`tmp`, `tmp-head`, `tmp-nav` (`-enabled`/`-disabled`), `tmp-title`, `tmp-grid`, `tmp-row`, `tmp-cell`,
`tmp-month` (`-selected`/`-plain`, `-today`/`-other`, `-enabled`/`-disabled`). Tokens: surface-hover, accent,
accent-hover, on-accent, on-surface, border-width, radius-md, control-height, focus-ring(-width),
opacity-disabled, space-1/2/3, font tokens. Only logical properties; the header mirrors in RTL. Light, dark and
density come from the tokens; no motion, so reduced motion needs nothing.

## 7. Relationships

Composes `View`/`Text`; `MonthPickerRow` and `MonthPickerCell` exist for the one-list-level rule. Hooks:
`useState`. Sibling of [Calendar](Calendar.md) and [YearPicker](YearPicker.md).

## 8. Verification map

| Rule | Test |
|---|---|
| FR1, FR2 (key and grid mapping) | `date_views_math` (tests/unit/date_views_math_tests.cpp), against `DateOnly` |
| Lowering, validation, codegen | `library_date_views` |
| FR3 to FR6, AR1 to AR5 | Evidence gap: gallery headless test pending registration (_registration/DateViews.txt) |

## 9. Current state

Implemented, pending verification. Limits:

- **No `%` and no `formatNumber` in generated code yet**: remainders are `x - n * floor(x / n)` and ISO names are built from ints with a zero-pad ternary.
- **Props are scalars or same-type arrays only** (no record props), so dates travel as `int` keys and names as `string[]`; the subset has no date type.
- **One list level per template**: grids are an outer list of row or column components, each holding the inner list.
- **Keyboard grid navigation relies on `focusGroup="both"`** exactly as Calendar's does; Up/Down by row is
  engine ordering and has not been run.
- One month only: no range, no year dropdown (use [YearPicker](YearPicker.md) next to it).
- Month names are not abbreviated for you: pass short names for a narrow grid.

## 10. Decisions and open questions

- **DEC1:** `yyyymm` int over `yyyymmdd` with day 1: no fake day, same orderable property.
- **DEC2:** The cell is its own component so its states are derived once, not repeated per expression.
- **Open:** a header that opens a [YearPicker](YearPicker.md) (needs a shared popup recipe).
