# TimePicker

A component spec in the [template](_template.md) format (ADR-064 item 4). A time input made of scrolling
hour, minute and optional second columns (and AM/PM), as a field with a popup or inline.

```text
component: TimePicker
family: Form Controls
tier: 4
status: implemented-pending-verification
implementation: complete, packages/tessera-ui/TimePicker.tsx, TimePanel.tsx, TimeColumn.tsx, TimeCell.tsx, timepicker.css
verified_by: [library_daterange_time, range_time_math, timepicker_headless (pending registration)]
```

## 1. Contract at a glance

| Aspect | Contract | Rules |
|---|---|---|
| Props | `label`, `placeholder`, `doneLabel`, `value`, `defaultValue`, `controlled`, `embedded`, `seconds`, `twelveHour`, `step`, `secondStep`, `min`, `max`, `amLabel`, `pmLabel`, `hourLabel`, `minuteLabel`, `secondLabel`, `disabled`, `onChange` | section 3 |
| Behavior | Columns pick hour, minute, second, half; digits type a value; bounds clamp | FR1 to FR8 |
| Overlay | Popup variant on `<Overlay>` (ADR-081); `embedded` renders the columns in place | FR2, FR3 |
| Accessibility | Named button/dialog, each column a `listbox` of `option`s | AR1 to AR4 |

## 2. Intent and ownership

- **Owns:** the field, the open state, the value (uncontrolled), the columns, typeahead.
- **Does not own:** placement and dismissal (overlay host), the date ([DatePicker](DatePicker.md)), zones.

## 3. Public concepts

A time is an `int` `hhmm` (1430 is 14:30), or `hhmmss` when `seconds` is true (143005). Midnight is a
valid time, so "no time" is the sentinel `999999` (any value above 235959 is none; it is the default of
`value`/`defaultValue`, because the subset allows only literal prop defaults and `-1` is not a literal).
`min`/`max` use the same encoding; `0` means unbounded (a `max` of exactly midnight cannot be
expressed). `step` is the minute step and `secondStep` the second step, 1 to 30 (the column shows
`ceil(60 / step)` rows; a value off the step, such as one set by the app, is shown unselected).
`twelveHour` shows 12, 1 to 11 in the hour column plus an AM/PM column (`amLabel`, `pmLabel`). Column
names are props. `embedded` renders the columns without a field or popup. `onChange(key)` fires on every
change of the time, only when it changed.

## 4. Behavior rules

| Id | Rule | Reason |
|---|---|---|
| FR1 | The field MUST show `hh:mm`, `hh:mm:ss` or `h:mm AM` (12-hour), or `placeholder` when there is no time. | Locale-neutral text |
| FR2 | A click, Enter or Space on the field MUST toggle the popup; disabled MUST NOT. `embedded` MUST render no field and no overlay. | Button contract |
| FR3 | The popup MUST be an overlay entry (side bottom, align start, gap 4) that takes focus on open; Escape, a press outside or Done MUST close it, and the host returns focus to the field. | Host dismiss rules |
| FR4 | Picking an option MUST build the new time from it and the other parts (a missing time starts from 00 for the other parts), clamp it into `[min, max]`, and report it. | One value, always valid |
| FR5 | An hour, minute or second whose every time lies outside `[min, max]` MUST be disabled and skipped by the arrows. | Bounds |
| FR6 | In 12-hour mode the hour rows MUST read 12, 1 to 11 and the AM/PM column MUST add or remove 12 hours without changing minutes. | Convention |
| FR7 | Digit keys in a column MUST type a value: two digits within the column's range, otherwise the digit starts again; a minute or second is snapped down to the step; the result is clamped like a pick. | Typeahead |
| FR8 | `controlled` MUST show `value` and only report; uncontrolled keeps its own. | As Rating |

## 5. Accessibility rules

| Id | Rule | Criterion |
|---|---|---|
| AR1 | The field MUST be a focusable `button` named `label` with `aria-expanded`, and the popup a `dialog` named `label`. | 4.1.2 |
| AR2 | Each column MUST be a `listbox` named by its column name; each option a focusable `option` with `aria-selected` and `aria-disabled`. | 4.1.2 |
| AR3 | A column MUST be a `focusGroup="vertical"` (one Tab stop per column, Up/Down rove, Home/End jump); Enter and Space pick the focused option. | 2.1.1 |
| AR4 | Focus MUST move into the popup on open and return to the field on close (host). | 2.4.3 |

## 6. Anatomy, parts and theming

`ttp`, `ttp-field`, `ttp-value`, `ttp-glyph`, `ttp-pop`, `ttp-done`; the columns `ttm`, `ttm-col`, `ttm-col-label`,
`ttm-list`, `ttm-opt` (`-on`/`-off`, `-enabled`/`-disabled`), `ttm-opt-label`. The chosen option is accent-filled and
named `aria-selected`. Tokens as DatePicker plus `control-height-compact`, `control-padding-x-compact`.
Inline spacing is logical, so the column order mirrors in RTL. There is no motion. Density follows the
control-height tokens.

## 7. Relationships

Composes `TimePanel` (columns, shared with [DateTimePicker](DateTimePicker.md)), `TimeColumn`, `TimeCell`,
`<Overlay>`; hooks `useState`, `useRef`. The encode/decode, 12-hour and clamp arithmetic is proved by
`range_time_math`.

**Time zones.** The component moves wall-clock values only. An app maps `hhmm` with
`LocalDateTime::make(y, m, d, hhmm / 100, hhmm % 100)` and a `TimeZone` from `ZoneDatabase::find`.

## 8. Verification map

| Rule | Test |
|---|---|
| Lowering, validation, codegen | `library_daterange_time` |
| Encoding, 12-hour mapping, clamp, step count | `range_time_math` |
| FR1 to FR8, AR1 to AR4 | Evidence gap: headless test pending registration (_registration/DateRange.txt) |

## 9. Current state

Implemented, pending verification. Limits:

- "No time" is `999999` and `max` 0 is unbounded (no negative or non-literal prop defaults).
- The hour column has no step prop (24 rows); a second column appears only with `seconds`.
- Columns show from the top: no scroll-to-selected on open (no scroll API in TSX) and a 60-row column
  scrolls (`max-height` 224 px); whether keyboard focus scrolls a row into view is the runtime's focus behavior, unverified.
- The digit buffer is not cleared by time (no timer in TSX): a third digit, or a non-fitting second one,
  starts again.
- Not typeable as a text field (the subset cannot split a string); no "Now" button (no clock).
- The popup's panel is built once, so it reflects the value live but not a move of focus to the chosen row.
- No `aria-haspopup` prop.

## 10. Decisions and open questions

- **DEC1:** One cell component derives its own value, selection and bounds from the parts, so a column
  is a single list level (#1191) and no value list crosses a prop boundary.
- **DEC2:** Done closes the popup; a pick does not, because a time needs two or three picks.
- **Open:** scroll the chosen row into view on open; a spin-button text variant.
