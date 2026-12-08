# Calendar

A component spec in the [template](_template.md) format (ADR-064 item 4). A month grid for picking one
date, with min and max, a configurable first weekday and keyboard navigation. `DatePicker`
([DatePicker.md](DatePicker.md)) puts it in a popup.

```text
component: Calendar (CalendarRow, CalendarDay)
family: Input
tier: 4
status: implemented-pending-verification
implementation: complete, packages/tessera-ui/{Calendar,CalendarRow,CalendarDay}.tsx, calendar.css
verified_by: [calendar_math, library_calendar_toast (both pending registration), calendar_headless (pending registration)]
```

## 1. Contract at a glance

| Aspect | Contract | Rules |
|---|---|---|
| Props | `label`, `value`, `defaultValue`, `controlled`, `today`, `viewDate`, `min`, `max`, `firstDay`, `weekdays`, `monthNames`, `prevLabel`, `nextLabel`, `disabled`, `onChange`, `onPick` | section 3 |
| Date type | An `int` key `yyyymmdd`, 0 for none | FR1 |
| Behavior | Month navigation, pick a day, min/max, six-row grid | FR2 to FR7 |
| Accessibility | `group` > `grid` > `row` > `gridcell` with a button per day | AR1 to AR5 |
| Keyboard | Tab enters the grid once, arrows rove, PageUp/PageDown change month | AR3 |

## 2. Intent and ownership

- **Owns:** the shown month, the uncontrolled selection, the grid math and the day states.
- **Does not own:** the clock (`today` is a prop), locale (names and first weekday are props),
  range selection (V1 is one date), time of day, or time zones. Those belong to `tessera::time`.

## 3. Public concepts

| Prop | Type | Default | Meaning |
|---|---|---|---|
| `label` | string | required | Group and grid name |
| `value`, `defaultValue`, `controlled` | int, int, bool | 0, 0, false | Selection: uncontrolled from `defaultValue`, or caller-owned |
| `today` | int | 0 | Marks that day (`aria-current="date"`); 0 marks none |
| `viewDate` | int | 0 | Month shown at mount; else `value`, `defaultValue`, `today`, else 1970-01 |
| `min`, `max` | int | 0 | Inclusive bounds; 0 is unbounded |
| `firstDay` | int 0..6 | 1 | First column: 0 Sunday to 6 Saturday; 1 is Monday (ISO 8601); clamped |
| `weekdays` | string list | Su..Sa | Seven unique names, Sunday first; rotated by `firstDay` |
| `monthNames` | string list | English | Twelve names, January first |
| `prevLabel`, `nextLabel` | string | English | Header button names |
| `disabled` | bool | false | No picking; month buttons still work |
| `onChange` | `(value: int) => void` | none | The pick, only when it changes |
| `onPick` | `(value: int) => void` | none | Every pick, even of the current day (a popup closes on it) |

**Date key.** The subset has no date type and cannot split a string, but an `int` orders and compares like
the date. C++ converts with `DateOnly::make(key / 10000, key / 100 % 100, key % 100)`
(`include/tessera/time/date_only.hpp`); an invalid key such as 20260230 is the caller's error and
selects nothing in the grid.

## 4. Behavior rules

| Id | Rule | Reason |
|---|---|---|
| FR1 | A date MUST be the `yyyymmdd` int; 0 MUST mean none. | One orderable value |
| FR2 | The grid MUST show the days of the shown month in the column of their weekday for the `firstDay` column order, six rows maximum, leading cells empty; a row with no day is `display: none`. | Layout is data |
| FR3 | A day outside `min`/`max` MUST be `aria-disabled` and MUST NOT call `onChange`/`onPick`. | Range contract |
| FR4 | The header buttons MUST move one month, rolling the year, and MUST be disabled at the month of `min` (previous) or `max` (next). | No dead month |
| FR5 | A pick MUST set the selection (uncontrolled), call `onChange` only when it changed, and call `onPick` always. `controlled` shows `value` and only reports. | Same as Rating |
| FR6 | Days in month and the weekday of the 1st MUST be correct for 1900 to 2200 (leap years incl. 1900, 2000, 2100). | Proved by `calendar_math` against `DateOnly` |
| FR7 | The shown month does not follow a later change of `value`/`viewDate`; it is the user's. | No jumps while browsing |

| State | Carried by | Painted by |
|---|---|---|
| selected | `aria-selected` on the cell, `tcal-day-selected` | accent fill |
| today | `aria-current="date"`, `tcal-day-today` | accent ring |
| disabled | `aria-disabled`, `tcal-day-disabled` | dimmed |
| outside the month | `tcal-cell-out`, `aria-hidden` | empty |

## 5. Accessibility rules

| Id | Rule | Criterion |
|---|---|---|
| AR1 | The widget MUST be a `group` named `label` holding a `grid` of `row`s of `gridcell`s. | 1.3.1 |
| AR2 | Each day MUST be a `button` named by its ISO date `yyyy-mm-dd` (locale-neutral). | 4.1.2 |
| AR3 | The grid is a `focusGroup="both"`: one Tab stop, arrows move among enabled days and wrap inside the month, Home/End jump to the ends; PageUp/PageDown change month. Enter and Space pick (the button's keyboard click). | 2.1.1 |
| AR4 | The month title is a polite `status` so a month change is announced. | 4.1.3 |
| AR5 | Selection and today MUST NOT rely on color alone: selected is a fill plus `aria-selected`, today a ring plus `aria-current`. | 1.4.1 |

## 6. Anatomy, parts and theming

`tcal`, `tcal-head`, `tcal-nav` (`-enabled`/`-disabled`), `tcal-title`, `tcal-month`, `tcal-year`,
`tcal-grid`, `tcal-row`, `tcal-weekdays`, `tcal-weekday`, `tcal-cell` (`-in`/`-out`), `tcal-day`
(`-selected`/`-plain`, `-today`/`-other`, `-enabled`/`-disabled`). Tokens: surface-hover, accent, accent-hover,
on-accent, on-surface(-muted), border-width, radius-md, control-height, focus-ring(-width),
opacity-disabled, space-1/2/3, font tokens.

## 7. Relationships

Composes `View`/`Text`; `CalendarRow` exists because the code generator allows one list level per
template. Hooks: `useState`. Used by `DatePicker`.

## 8. Verification map

| Rule | Test |
|---|---|
| FR6, key round trip | `calendar_math` (tests/unit/calendar_math_tests.cpp): the TSX integer formulas against `DateOnly`, 1900 to 2200, all seven first weekdays |
| Lowering, validation, codegen | `library_calendar_toast` |
| FR1-FR5, FR7, AR1-AR5 | Evidence gap: gallery headless test pending registration (_registration/Calendar.txt) |

## 9. Current state

Implemented, and run headless (see the runtime run at the end of this section). Gaps:

- **Keyboard grid navigation relies on `focusGroup="both"`**: arrows move in document order and wrap
  inside the month; they do not cross into the previous or next month (PageUp/PageDown do). Roving by
  week (Up/Down move 7 days) depends on how the engine's `both` axis orders a wrapped flex grid and has
  not been run.
- **No `%` and no `formatNumber` in generated code yet**, so the math is floor-and-multiply and the
  name is built from ints. No string split, so no typed date input (see DatePicker).
- No `aria-haspopup` prop exists (used by DatePicker).
- One date only; no range, no week numbers, no outside-month days.

**Runtime run (`wavec_runtime_tests`).** Verified: December 2026 title, Monday-first headers, one blank cell before Tue 1, 31 day buttons and none from the neighbouring months, the sixth row collapsed, today `aria-current=date`, the value's cell `aria-selected`, previous disabled at the minimum month and next at the maximum, a click reports the key, arrows move focus among days, PageDown shows January 2027 and PageUp returns. Bugs the run found and fixed in the component: the row and the day are component hosts, which size to their content, so every cell of a row stacked at one x (`calendar.css` now sets `display: contents` on `CalendarRow` and `CalendarDay`, the same rule `Stack` uses); a handler that sets the year and then the month re-renders in between and read a stale derived value, so the month never changed (one `monthIndex` state now); the uncontrolled `onChange` guard ran after `setOwn` and never fired (the call now comes first); `PageUp` and `PageDown` were handled on the grid, but a key binding fires on the focused day only, so they are handled on each day (`onPage`). After a month change the focused day button is replaced, so focus is not kept across PageUp or PageDown. Feb 2024 and Feb 2100 and the 29-day check are not on the page (the pure date math has `calendar_math_tests`).

## 10. Decisions and open questions

- **DEC1:** `yyyymmdd` int over a string or day count: orderable, readable, convertible with one
  `DateOnly::make`; a day count would need calendar math in every handler.
- **DEC2:** `today` is a prop; a component has no clock.
- **DEC3:** Names are props, so the component is locale-neutral; the app maps its locale to names and `firstDay`.
- **Open:** a `Date` type or date pure functions in the subset (then `yyyymmdd` becomes an internal detail).
