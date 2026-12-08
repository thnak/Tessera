# DateRangePicker

A component spec in the [template](_template.md) format (ADR-064 item 4). A field that shows a date range
and opens a [RangeCalendar](RangeCalendar.md) in a popup anchored under it.

```text
component: DateRangePicker
family: Form Controls
tier: 4
status: implemented-pending-verification
implementation: complete, packages/tessera-ui/DateRangePicker.tsx, daterangepicker.css
verified_by: [library_daterange_time, range_time_math, daterange_headless (pending registration)]
```

## 1. Contract at a glance

| Aspect | Contract | Rules |
|---|---|---|
| Props | `label`, `placeholder`, `separator`, `start`, `end`, `defaultStart`, `defaultEnd`, `controlled`, `today`, `min`, `max`, `minDays`, `maxDays`, `months`, `firstDay`, `weekdays`, `monthNames`, `disabled`, `onStartChange`, `onEndChange`, `onComplete` | section 3 |
| Behavior | Field opens a popup, two clicks pick the range and close it | FR1 to FR5 |
| Overlay | `<Overlay layer="overlay" anchor={field}>` (ADR-081), focus into the popup | FR2, FR3 |
| Accessibility | Named button with `aria-expanded`, popup is a named `dialog` | AR1 to AR3 |

## 2. Intent and ownership

- **Owns:** the field, the open state, the range (uncontrolled) and the popup chrome.
- **Does not own:** the grid and the two-click rules ([RangeCalendar](RangeCalendar.md)), placement and dismissal (overlay host), time zones.

## 3. Public concepts

Date and range props are RangeCalendar's (`yyyymmdd` int keys, `0` = none, `minDays`/`maxDays`,
`months` default 2). Own props: `label` (field and dialog name), `placeholder` (default "Select dates"),
`separator` (default " – ", between the two ISO dates), `disabled`. `onStartChange(lo)` then
`onEndChange(hi)` fire on a completed pick, each only when it changed, then `onComplete()`.

## 4. Behavior rules

| Id | Rule | Reason |
|---|---|---|
| FR1 | The field MUST show `yyyy-mm-dd`, the separator and `yyyy-mm-dd` when both ends are set, else `placeholder`. | Locale-neutral text |
| FR2 | A click, Enter or Space on the field MUST toggle the popup; disabled MUST NOT. | Button contract |
| FR3 | The popup MUST be an overlay entry under the field (side bottom, align start, gap 4) that takes focus on open; Escape or a press outside MUST close it and the host MUST return focus to the field. | Host dismiss rules |
| FR4 | The second pick MUST commit the range (ordered), fire the callbacks and close the popup; the first pick MUST NOT close it. | Two-click contract |
| FR5 | `min`, `max`, `minDays`, `maxDays` MUST bound the RangeCalendar. | Range contract |

## 5. Accessibility rules

| Id | Rule | Criterion |
|---|---|---|
| AR1 | The field MUST be a focusable `button` named `label` with `aria-expanded` "true"/"false" and `aria-disabled`. | 4.1.2 |
| AR2 | The popup MUST be a `dialog` named `label` containing the RangeCalendar. | 4.1.2 |
| AR3 | Focus MUST move into the popup on open and return to the field on close (host). | 2.4.3 |

## 6. Anatomy, parts and theming

`tdr`, `tdr-field` (`-enabled`/`-disabled`, `-open`/`-closed`, `-filled`/`-empty`), `tdr-value`, `tdr-glyph`, `tdr-pop`;
the grid parts are `rangecalendar.css`'s. Tokens as DatePicker. The sheet list needs `rangecalendar.css`
and `daterangepicker.css`.

## 7. Relationships

Composes `RangeCalendar`, `<Overlay>`, `View`, `Text`; hooks `useState`, `useRef`.

**Time zones.** The component moves calendar dates only (`int` keys). A range in a zone is mapped by the
app: `DateOnly::make(key / 10000, key / 100 % 100, key % 100)` for each end, then
`LocalDateTime::from_date(day)` (start of day) and `zone.to_instant(local, CivilPolicy{})` from
`tessera::time::ZoneDatabase::find(id)`; the inclusive end day is the next day's start minus one tick.

## 8. Verification map

| Rule | Test |
|---|---|
| Lowering, validation, codegen | `library_daterange_time` |
| FR1 to FR5, AR1 to AR3 | Evidence gap: headless test pending registration (_registration/DateRange.txt) |

## 9. Current state

Implemented, pending verification. Limits: not typeable (the subset cannot split a string); the pair is
two scalar callbacks; no preset row (the DateTimePicker's presets are its `children` slot; a range
preset needs the same slot and a date-add the TSX math does not offer); the RangeCalendar is built once so a later
open shows the month last visited; no `aria-haspopup` prop; the anchor of an abandoned first click
survives until Escape or a completed pick (RangeCalendar limits).

## 10. Decisions and open questions

- **DEC1:** Default `months` 2 for the popup, 1 for the bare RangeCalendar (a field is wide anyway).
- **DEC2:** The picker owns its trigger (ADR-081 item 4).
- **Open:** presets; a typed `yyyymmdd` digits field.
