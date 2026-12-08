# RangeCalendar

A component spec in the [template](_template.md) format (ADR-064 item 4). The two-click date range grid
that [DateRangePicker](DateRangePicker.md) opens in its popup; usable on its own for an inline range.
It is a separate grid (not a mode of [Calendar](Calendar.md)) so it does not depend on Calendar's files:
a Calendar range mode, if it lands, replaces the day cells, not the API of the pickers.

```text
component: RangeCalendar
family: Form Controls
tier: 4
status: implemented-pending-verification
implementation: complete, packages/tessera-ui/RangeCalendar.tsx, RangeMonth.tsx, RangeRow.tsx, RangeDay.tsx, rangecalendar.css
verified_by: [library_daterange_time, range_time_math, daterange_headless (pending registration)]
```

## 1. Contract at a glance

| Aspect | Contract | Rules |
|---|---|---|
| Props | `label`, `start`, `end`, `defaultStart`, `defaultEnd`, `controlled`, `today`, `viewDate`, `min`, `max`, `minDays`, `maxDays`, `months`, `firstDay`, `weekdays`, `monthNames`, `prevLabel`, `nextLabel`, `startLabel`, `endLabel`, `disabled`, `onStartChange`, `onEndChange`, `onComplete` | section 3 |
| Behavior | Pick start, pick end, swap if reversed, hover preview, bounds, span limits | FR1 to FR8 |
| Accessibility | A named group of month groups, each a `grid`; day buttons named by ISO date | AR1 to AR4 |
| Theming | `trc-*` parts, tokens only, logical spacing | section 6 |

## 2. Intent and ownership

- **Owns:** the shown month, the two-click state, the preview, the range look.
- **Does not own:** the popup and the field ([DateRangePicker](DateRangePicker.md)), locale names (props), time zones.

## 3. Public concepts

A date is an `int` key `yyyymmdd` (20261208), `0` = none, as in [Calendar](Calendar.md). `start`/`end`
(controlled) or `defaultStart`/`defaultEnd` give the committed range; `0` for both is no range.
`minDays` and `maxDays` are inclusive day counts (a one-day range has span 1; `maxDays` 0 = unbounded).
`months` is 1 or 2 (two consecutive months, the nav buttons on the outer edges). `viewDate` (else the
start, else `today`) chooses the first shown month. `startLabel`/`endLabel` (default "Range start",
"Range end") are appended to the accessible name of the end days. Callbacks carry one int each (the
subset has no two-argument callback and no record prop): a completed pick fires `onStartChange(lo)`,
then `onEndChange(hi)`, each only if it changed, then `onComplete()`.

## 4. Behavior rules

| Id | Rule | Reason |
|---|---|---|
| FR1 | The first click MUST set an internal anchor and MUST NOT change the committed range or call `onStartChange`/`onEndChange`. | The caller never sees a half range |
| FR2 | The second click MUST commit `(min(anchor, day), max(anchor, day))`: a day before the anchor swaps the ends. | `start <= end` always |
| FR3 | While the anchor waits, hovering or focusing an enabled day MUST preview the range from the anchor to it (same look as a committed range). | Pointer and keyboard parity |
| FR4 | A day outside `min`/`max` MUST be disabled and never picked. | Bounds |
| FR5 | While the anchor waits, a day whose span from the anchor is below `minDays` or above `maxDays` (when set) MUST be disabled. | Span limits |
| FR6 | The head buttons MUST stop at the month of `min` (previous) and, for the last shown month, of `max` (next); PageUp/PageDown from the grid move the month. | As Calendar |
| FR7 | Escape in a grid while an anchor waits MUST cancel the anchor. | Escape hatch |
| FR8 | Uncontrolled the range lives in the component; `controlled` shows `start`/`end` and only reports. | As Rating |

## 5. Accessibility rules

| Id | Rule | Criterion |
|---|---|---|
| AR1 | The root MUST be a `group` named `label`; each month a `group` named `label, yyyy-mm` with a `grid`. | 1.3.1 |
| AR2 | A day MUST be a focusable `button` named by its ISO date (plus the start/end label), `aria-disabled` when out, `aria-current="date"` for today; its gridcell `aria-selected` when in the range. | 4.1.2 |
| AR3 | The grid MUST be a `focusGroup="both"` (one Tab stop, arrows rove); Enter and Space pick the focused day. | 2.1.1 |
| AR4 | The month title MUST be a polite `status` so a month change is announced; nav buttons are named `prevLabel`/`nextLabel`. | 4.1.3 |

## 6. Anatomy, parts and theming

`trc`, `trc-months`, `trc-month`, `trc-head`, `trc-nav` (`-enabled`/`-disabled`/`-hidden`), `trc-title`, `trc-month-name`,
`trc-year`, `trc-grid`, `trc-row`, `trc-weekday`, `trc-cell` (`-in`/`-out`, `-between`, `-head`, `-tail`), `trc-day`
(`-edge`/`-in`/`-plain`, `-today`, `-enabled`/`-disabled`). Tokens: accent(-hover), on-accent, surface-hover,
surface-pressed, radius-md, control-height, space-*, focus-ring(-width), opacity-disabled, on-surface(-muted),
font-*. The range band uses a surface token, and the ends fill with the accent, so a range is not
color-only (the ends are also named). Only inline-start/end spacing is used, so RTL mirrors the grid
order with the document direction. There is no motion, so reduced motion needs no handling. Density
follows `--control-height`.

## 7. Relationships

Composes `RangeMonth` (head, weekday row, six `RangeRow`s), `RangeRow` (seven `RangeDay`s; the code
generator allows one list level per template, #1191), `RangeDay`. The month and civil-day-number
arithmetic is pure TSX (no `%`: `x - n * floor(x / n)`), proved against `tessera::time::DateOnly` by
`range_time_math`. Hooks: `useState`.

## 8. Verification map

| Rule | Test |
|---|---|
| Lowering, validation, codegen | `library_daterange_time` |
| Day-number and span arithmetic, ordering | `range_time_math` |
| FR1 to FR8, AR1 to AR4 | Evidence gap: headless expectations in _registration/DateRange.txt |

## 9. Current state

Implemented, pending verification. Limits:

- No `e.stopPropagation()` in this compiler base: Escape cancels the anchor and also reaches the popup
  host (which closes the popup). A press outside the popup leaves the anchor set until the next Escape
  or completed pick.
- Scalar callbacks only: the range is two events, not one `(start, end)` callback.
- Hover re-renders the visible days of the month (one state change per entered day); fine for two months.
- `months` is 1 or 2, and the two months are consecutive; no `monthsToShow` beyond 2.
- Always six week rows per block; a row with no day is hidden (`display: none`).
- No range presets, no typed input (the subset cannot split a string), no week numbers.
- Names are props (`weekdays`, `monthNames` each unique); the component holds no locale.

## 10. Decisions and open questions

- **DEC1:** Own day cells instead of extending Calendar's, to avoid cross-component edits in flight; the
  public props follow Calendar's (`today`, `min`, `max`, `firstDay`, names) so a later merge is mechanical.
- **DEC2:** The anchor is internal and the committed range only changes on completion.
- **Open:** adopt `stopPropagation` for Escape; a keyboard `Shift+Arrow` extension.
