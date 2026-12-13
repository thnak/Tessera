# Calendar

A component spec in the [template](_template.md) format (ADR-064 item 4). A date grid for picking one
date: one or two month panes, a month and a year picker view, week numbers, marked and disabled days,
min and max, a configurable first weekday and keyboard navigation. `DatePicker`
([DatePicker.md](DatePicker.md)) puts it in a popup; a range picker wraps it with the contract below.

```text
component: Calendar (CalendarMonth, CalendarRow, CalendarDay, MonthGrid, YearGrid, CalendarPresets, CalendarPresetItem)
family: Input
tier: 4
status: implemented-pending-verification
implementation: complete, packages/tessera-ui/{Calendar,CalendarMonth,CalendarRow,CalendarDay,MonthGrid,YearGrid,CalendarPresets,CalendarPresetItem}.tsx, calendar.css
verified_by: [calendar_math, date_core_math, library_date_core, library_calendar_toast, calendar_headless (pending registration)]
```

## Range contract

A range picker (another component, for example `DateRangePicker`) wraps `Calendar`; it owns the range
state and the popup, `Calendar` owns the grid, the views and the paint. These names are stable.

| Name | Kind | Meaning |
|---|---|---|
| `rangeStart` | prop int, default 0 | First day of the range (`yyyymmdd`); 0 = none |
| `rangeEnd` | prop int, default 0 | Last day of the range; 0 = not chosen yet |
| `hoverDay` | prop int, default 0 | The day under the pointer or focus while the end is open; 0 = none |
| `onDayHover` | callback `(day: int) => void` | An enabled day was entered by the pointer or focused: `day`; the pointer left a grid: `0` |
| `months` | prop int, default 1 | `1`, or `2` (any value above 1) panes side by side; the wrapper passes 2 |
| `onPick` | callback `(day: int) => void` | Every pick of an enabled day, even a repeat; the wrapper's range logic runs here |
| `min`, `max`, `disabledDays` | props | Apply as for one date; a day outside them never calls `onPick` or `onDayHover` |
| `tcal-in-range` | class on the `gridcell` | The day is in the band: `rangeStart` to `rangeEnd` inclusive, or while `rangeEnd` is 0 and `hoverDay` > 0, the days between `rangeStart` and `hoverDay` in either order |
| `tcal-range-start`, `tcal-range-end` | classes on the `gridcell` | The lower and the upper end of the band; a one-day band has both. The day button inside also gets `tcal-day-end` (accent fill) |

The wrapper passes `value={0}` (or its own), `controlled`, and the three range props; the recipe is: a
pick with no start, or with a start and an end, sets `rangeStart = day`, `rangeEnd = 0`; a pick with a
start and no end sets the end (swapped if earlier than the start) and reports the range. Committed
range cells carry `aria-selected="true"`; a hover preview does not (it is not a selection yet).
`Calendar` never reorders or validates the range; a rule such as "no disabled day inside" is the wrapper's.

## 1. Contract at a glance

| Aspect | Contract | Rules |
|---|---|---|
| Props | `label`, `value`, `defaultValue`, `controlled`, `today`, `viewDate`, `min`, `max`, `firstDay`, `months`, `showWeekNumbers`, `markedDays`, `disabledDays`, `rangeStart`, `rangeEnd`, `hoverDay`, `weekdays`, `monthNames`, the label props, `disabled`, `onChange`, `onPick`, `onDayHover` | section 3 |
| Date type | An `int` key `yyyymmdd`, 0 for none | FR1 |
| Views | Day grid, month grid, year grid; the title cycles them | FR8 to FR10 |
| Behavior | Month navigation, pick a day, min/max/disabled, marks, week numbers, six-row grid | FR2 to FR13 |
| Accessibility | `group` > `grid` > `row` > `gridcell` with a button per day | AR1 to AR7 |
| Keyboard | Tab enters each grid once, arrows rove, PageUp/PageDown change the month (year, twelve years) | AR3 |

## 2. Intent and ownership

- **Owns:** the shown month and view, the uncontrolled selection, the grid math and the day states.
- **Does not own:** the clock (`today` is a prop), locale (names and first weekday are props), the
  range state (the wrapper's, see the range contract), time of day, or time zones. Those belong to
  `tessera::time`.

## 3. Public concepts

| Prop | Type | Default | Meaning |
|---|---|---|---|
| `label` | string | required | Group name; the grid is named `label`, the second pane of `months` 2 `label yyyy-mm` |
| `value`, `defaultValue`, `controlled` | int, int, bool | 0, 0, false | Selection: uncontrolled from `defaultValue`, or caller-owned |
| `today` | int | 0 | Marks that day (`aria-current="date"`); 0 marks none |
| `viewDate` | int | 0 | Month shown at mount; else `value`, `defaultValue`, `today`, else 1970-01 |
| `min`, `max` | int | 0 | Inclusive bounds; 0 is unbounded |
| `firstDay` | int 0..6 | 1 | First column: 0 Sunday to 6 Saturday; 1 is Monday (ISO 8601); clamped |
| `months` | int | 1 | One pane, or two side by side (the second is the next month) |
| `showWeekNumbers` | bool | false | A first column of ISO 8601 week numbers (FR11) |
| `markedDays` | int list | empty | Days with a dot; the day's name gains `markedLabel` (FR12) |
| `disabledDays` | int list | empty | Individually blocked days, as outside `min`/`max` |
| `rangeStart`, `rangeEnd`, `hoverDay`, `onDayHover` | int, int, int, callback | 0, 0, 0, none | The range contract |
| `weekdays` | string list | Su..Sa | Seven unique names, Sunday first; rotated by `firstDay` |
| `monthNames` | string list | English | Twelve unique names, January first (headings and the month grid) |
| `weekLabel`, `markedLabel` | string | "Wk", "marked" | Week header and the marked-day suffix |
| `prevLabel`, `nextLabel` | string | "Previous month", "Next month" | Header button names in the day view |
| `prevYearLabel`, `nextYearLabel` | string | "Previous year", "Next year" | The same in the month view |
| `prevYearsLabel`, `nextYearsLabel` | string | "Previous years", "Next years" | The same in the year view |
| `chooseMonthLabel`, `chooseYearLabel`, `chooseDayLabel` | string | "Choose month", "Choose year", "Back to days" | The title's action, read after its text |
| `disabled` | bool | false | No picking; the navigation still works |
| `onChange` | `(value: int) => void` | none | The pick, only when it changes |
| `onPick` | `(value: int) => void` | none | Every pick, even of the current day (a popup closes on it) |

**Date key.** The subset has no date type, but an `int` orders and compares like the date. C++ converts
with `DateOnly::make(key / 10000, key / 100 % 100, key % 100)` (`include/tessera/time/date_only.hpp`); an
invalid key such as 20260230 is the caller's error and selects nothing in the grid.

**Presets.** `CalendarPresets` is a standalone group of one-press shortcuts for a picker: props `label`,
`presetLabels` (names), `presetDays` (keys at the same positions), `orientation` (`"list"` vertical, for
the inline-start side, or `"row"` wrapping, for below the calendar), `value`, `min`, `max`,
`onSelect(day)`. The two lists cannot be indexed in the subset, so `CalendarPresetItem` shows the one
element `presetDays.slice(i, i + 1)`. A preset outside `min`/`max` is disabled; the one equal to `value`
is `aria-pressed`. A range picker reuses it with its own `onSelect`; computing today-relative keys is
in [DatePicker.md](DatePicker.md) section 3.

## 4. Behavior rules

| Id | Rule | Reason |
|---|---|---|
| FR1 | A date MUST be the `yyyymmdd` int; 0 MUST mean none. | One orderable value |
| FR2 | The day grid MUST show the days of the shown month in the column of their weekday for the `firstDay` column order, six rows maximum, leading cells empty; a row with no day is `display: none`. | Layout is data |
| FR3 | A day outside `min`/`max`, in `disabledDays` or with `disabled` set MUST be `aria-disabled` and MUST NOT call `onChange`, `onPick` or `onDayHover`. | Range contract |
| FR4 | The header buttons MUST move one month (a year in the month view, twelve years in the year view), rolling the year, and MUST be disabled at the `min` (previous) or `max` (next) bound of that unit. With two panes the next button stops when the second pane shows the `max` month. | No dead month |
| FR5 | A pick MUST set the selection (uncontrolled), call `onChange` only when it changed, and call `onPick` always. `controlled` shows `value` and only reports. | Same as Rating |
| FR6 | Days in month, the weekday of the 1st and the ISO week MUST be correct for 1900 to 2200 (leap years incl. 1900, 2000, 2100). | Proved by `calendar_math` and `date_core_math` against `DateOnly` |
| FR7 | The shown month does not follow a later change of `value`/`viewDate`; it is the user's. | No jumps while browsing |
| FR8 | Pressing the title MUST cycle day, month, year, day. The month view lists the twelve `monthNames` of the shown year; the year view a page of twelve years aligned to a multiple of twelve. | Fast far navigation |
| FR9 | Picking a month MUST show that month's day grid; picking a year MUST show that year's month grid (the month is kept). | Drill down |
| FR10 | A month or year outside `min`/`max` MUST be `aria-disabled`; the one holding `value` is `aria-pressed`, the one holding `today` has `aria-current="date"`. | Same states as days |
| FR11 | With `showWeekNumbers` each row MUST lead with a `rowheader` holding the ISO 8601 week number of the row's Thursday cell. For `firstDay` 1 this is the row's ISO week; for another first day it is the ISO week of that row's Thursday. | The Thursday rule fixes the ISO year |
| FR12 | A day in `markedDays` MUST show a dot and carry `markedLabel` in its accessible name after the date. | Not by color alone |
| FR13 | `months` above 1 MUST show the shown month and the next one; month and year views always show one pane. | The range picker's layout |

| State | Carried by | Painted by |
|---|---|---|
| selected | `aria-selected` on the cell, `tcal-day-selected` | accent fill |
| today | `aria-current="date"`, `tcal-day-today` | accent ring |
| disabled | `aria-disabled`, `tcal-day-disabled` | dimmed |
| marked | `tcal-dot`, name suffix | accent dot |
| in range | `tcal-in-range`, `tcal-range-start`/`-end`, `aria-selected` | subtle band, accent ends |
| outside the month | `tcal-cell-out`, `aria-hidden` | empty |

## 5. Accessibility rules

| Id | Rule | Criterion |
|---|---|---|
| AR1 | The widget MUST be a `group` named `label` holding `grid`s of `row`s of `gridcell`s. | 1.3.1 |
| AR2 | Each day MUST be a `button` named by its ISO date `yyyy-mm-dd` (locale-neutral), plus `markedLabel` when marked. | 4.1.2 |
| AR3 | Each grid is a `focusGroup="both"`: one Tab stop, arrows move among enabled days and wrap inside the month, Home/End jump to the ends; PageUp/PageDown change month (year, twelve years). Enter and Space pick (the button's keyboard click). | 2.1.1 |
| AR4 | The title is a `button` and a polite live region: its name is the month and year followed by the action (`chooseMonthLabel` ...), so a month change is announced and the cycle is discoverable. | 4.1.3 |
| AR5 | Selection, today, marks and range MUST NOT rely on color alone: fill plus `aria-selected`, ring plus `aria-current`, dot plus name suffix, band plus `aria-selected`. | 1.4.1 |
| AR6 | Week numbers are `rowheader`s named `weekLabel N`, with a `columnheader` `weekLabel`. | 1.3.1 |
| AR7 | The month and year views are named groups of buttons; the picked state is `aria-pressed`. | 4.1.2 |

RTL: panes, rows, the header and the picker grids are rows or columns with inline margins, so they
mirror; the nav glyphs flip by `--tessera-dir-sign`. Reduced motion: the component has no motion.
Light, dark and density come from the tokens in section 6.

## 6. Anatomy, parts and theming

`tcal`, `tcal-head`, `tcal-nav` (`-enabled`/`-disabled`), `tcal-glyph`, `tcal-title` (`-next`),
`tcal-month`, `tcal-year` (`-after`/`-alone`), `tcal-hint`, `tcal-panes`, `tcal-pane`
(`-first`/`-next`), `tcal-grid`, `tcal-row`, `tcal-weekdays`, `tcal-weekday`, `tcal-weeknum`
(`-head`), `tcal-cell` (`-in`/`-out`, `tcal-in-range`, `tcal-range-start`, `tcal-range-end`),
`tcal-day` (`-selected`/`-plain`, `-today`/`-other`, `-enabled`/`-disabled`, `-end`), `tcal-dot`,
`tcal-picker`, `tcal-pick` (`-selected`/`-plain`, `-today`/`-other`, `-enabled`/`-disabled`),
`tcal-presets` (`-list`/`-row`), `tcal-preset-slot`, `tcal-preset` (`-on`/`-off`,
`-enabled`/`-disabled`). Component hosts `CalendarMonth`, `CalendarRow`, `CalendarDay`, `MonthGrid`,
`YearGrid`, `CalendarPresets`, `CalendarPresetItem` are `display: contents` (the component-host default, ADR-136; `calendar.css` restates it). Tokens: surface-hover,
accent, accent-hover, accent-subtle, on-accent, on-accent-subtle, on-surface(-muted), border,
border-width, radius-md, control-height, focus-ring(-width), opacity-disabled, space-1/2/3, font
tokens.

## 7. Relationships

Composes `View`/`Text`; `CalendarMonth` > `CalendarRow` > `CalendarDay` exist because the code generator
allows one list level per template (#1191). Hooks: `useState`. Used by `DatePicker` and the range
picker.

## 8. Verification map

| Rule | Test |
|---|---|
| FR6, key round trip, month index | `calendar_math`, `date_core_math` (tests/unit): the TSX integer formulas against `DateOnly`, 1900 to 2200, all seven first weekdays, ISO weeks |
| Lowering, validation, codegen of all parts | `library_date_core`, `library_calendar_toast` |
| FR1-FR5, FR7-FR13, AR1-AR7 | Evidence gap: gallery headless test pending registration (_registration/DateCore.txt) |

## 9. Current state and limits

Implemented, and run headless for the single-month day grid (runtime run below); the new views, week numbers, marks, range and presets are verified only at compile time. Limits:

- **Key bindings fire on the focused node only**, so PageUp/PageDown are handled on each day, month and year cell and reach the Calendar through `onPage(step)`; they do nothing when focus is on the header.
- **Shift+PageUp/PageDown (year) is not available.** A generated key handler reads `e.key` only; the
  payload carries the modifiers but the expression subset cannot read them (request to the compiler
  work). The year views and the month-view PageUp/PageDown cover far navigation.
- **Arrows do not cross months.** Each grid is a `focusGroup="both"`: arrows move in document order and
  wrap inside the month; with two panes Tab moves between them. PageUp/PageDown change the month.
  Roving by week (Up/Down move 7 days) depends on how the engine's `both` axis orders a wrapped flex
  grid and has not been run.
- **Focus after a view change.** The pressed month or year cell is replaced, so focus falls back to the
  document; the user presses Tab again. The title button keeps focus when only the view cycles.
- **Week numbers** are the ISO week of the row's Thursday; only `firstDay` 1 matches the national
  Monday-based numbering exactly. A row whose Thursday is outside the shown month still shows the
  correct neighbouring week.
- **Marks and disabled days are scanned per cell** (`list.filter` and `length`), so cost grows with
  42 cells times the list length per pane; thousands of entries belong in `min`/`max` or a C++ model.
- **Labels are plain strings.** The accessible name of a day is the ISO date (not a localized long
  date); localized names would need string formatting in the subset. `monthNames` and `weekdays` must
  hold unique entries (they are list keys).
- **A range wrapper does the range logic** (the contract above); a hover preview fires on pointer and on
  keyboard focus.
- **No `%` and no `formatNumber` in generated code yet**, so the math is floor-and-multiply and the
  name is built from ints.- Years are the Gregorian calendar only; dates before year 1000 are not offered by the typed input.

**Runtime run (`wavec_runtime_tests`).** Verified: December 2026 title, Monday-first headers, one blank cell before Tue 1, 31 day buttons and none from the neighbouring months, the sixth row collapsed, today `aria-current=date`, the value's cell `aria-selected`, previous disabled at the minimum month and next at the maximum, a click reports the key, arrows move focus among days, PageDown shows January 2027 and PageUp returns. Bugs the run found and fixed in the component: the row and the day are component hosts, which size to their content, so every cell of a row stacked at one x (`calendar.css` sets `display: contents` on every part host, the same rule `Stack` uses); a handler that sets the year and then the month re-renders in between and read a stale derived value, so the month never changed (one `monthIndex` state now); the uncontrolled `onChange` guard ran after `setOwn` and never fired (the call now comes first); `PageUp` and `PageDown` were handled on the grid, but a key binding fires on the focused day only, so they are handled on each day (`onPage`). After a month change the focused day button is replaced, so focus is not kept across PageUp or PageDown. Feb 2024 and Feb 2100 and the 29-day check are not on the page (the pure date math has `calendar_math_tests`).

## 10. Decisions and open questions

- **DEC1:** `yyyymmdd` int over a string or day count: orderable, readable, convertible with one
  `DateOnly::make`; a day count would need calendar math in every handler.
- **DEC2:** `today` is a prop; a component has no clock.
- **DEC3:** Names are props, so the component is locale-neutral; the app maps its locale to names and `firstDay`.
- **DEC4:** The shown month is one int `year * 12 + month - 1`: every move is a clamped addition and the
  bounds are two ints.
- **DEC5:** The range state lives in the wrapper; `Calendar` only paints it (one date picker and the range
  picker share the grid without a mode prop).
- **Open:** a `Date` type or date pure functions in the subset (then `yyyymmdd` becomes an internal
  detail); readable key modifiers in handlers; a focus request after a view change.
