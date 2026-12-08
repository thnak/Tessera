# DateTimePicker

A component spec in the [template](_template.md) format (ADR-064 item 4). One field and one popover for a
date and a time: a presets row, a [Calendar](Calendar.md) beside the [TimePicker](TimePicker.md) columns.

```text
component: DateTimePicker
family: Form Controls
tier: 4
status: implemented-pending-verification
implementation: complete, packages/tessera-ui/DateTimePicker.tsx, datetimepicker.css
verified_by: [library_daterange_time, range_time_math, datetimepicker_headless (pending registration)]
```

## 1. Contract at a glance

| Aspect | Contract | Rules |
|---|---|---|
| Props | `label`, `placeholder`, `zone`, `nowLabel`, `clearLabel`, `doneLabel`, `date`, `time`, `defaultDate`, `defaultTime`, `controlled`, `today`, `now`, `minDate`, `maxDate`, `firstDay`, `weekdays`, `monthNames`, `twelveHour`, `step`, `amLabel`, `pmLabel`, `hourLabel`, `minuteLabel`, `disabled`, `onDateChange`, `onTimeChange`, `children` | section 3 |
| Behavior | One popover edits both halves; presets set both | FR1 to FR6 |
| Overlay | `<Overlay layer="overlay" anchor={field}>` (ADR-081) | FR2, FR3 |
| Accessibility | Named button, named `dialog`, presets are buttons | AR1 to AR3 |

## 2. Intent and ownership

- **Owns:** the field, the open state, the two values (uncontrolled), the presets row, the popover chrome.
- **Does not own:** the grid ([Calendar](Calendar.md)), the columns ([TimePicker](TimePicker.md)'s `TimePanel`), zone conversion (the app, C++).

## 3. Public concepts

The date is `yyyymmdd` (`0` = none, as Calendar), the time `hhmm` (`999999` = none, as TimePicker, the
default). `today` and `now` come from the app (a component has no clock): `today` marks the Calendar
cell, and with `now` it feeds the built-in **Now** preset (shown only when `today` is set and `now` is a
time). **Clear** sets date 0 and time 999999. The `children` slot (the component's one slot) holds the
app's own preset controls in the same row, for example buttons that set controlled state ("Tomorrow
09:00"); they are ordinary controls, so the app computes the date. `minDate`/`maxDate` bound the
Calendar. `zone` is a display string only (`Europe/Paris`), shown in the field and the footer.
`onDateChange(key)` and `onTimeChange(key)` fire when that half changes; a preset that changes both fires both.

## 4. Behavior rules

| Id | Rule | Reason |
|---|---|---|
| FR1 | The field MUST show `yyyy-mm-dd hh:mm` with `----------` or `--:--` for a missing half, or `placeholder` when both are missing, then `zone`. | Locale-neutral text |
| FR2 | A click, Enter or Space on the field MUST toggle the popover; disabled MUST NOT. | Button contract |
| FR3 | The popover MUST be an overlay entry (side bottom, align start, gap 4) taking focus on open; Escape or a press outside MUST close it and the host returns focus; Done closes it. | Host dismiss rules |
| FR4 | Picking a day sets the date, picking a time option sets the time; neither closes the popover. | Two inputs |
| FR5 | **Now** MUST set `today` and `now`; **Clear** MUST reset both; each MUST report only the halves that changed. | Presets |
| FR6 | The component MUST NOT convert or shift values by `zone`. | Zone logic stays in C++ |

## 5. Accessibility rules

| Id | Rule | Criterion |
|---|---|---|
| AR1 | The field MUST be a focusable `button` named `label` with `aria-expanded`; the popover a `dialog` named `label`. | 4.1.2 |
| AR2 | The presets MUST be a `group` of focusable named `button`s, reachable in Tab order before the Calendar. | 2.1.1 |
| AR3 | The Calendar and the time columns keep their own roles, names and keys (Calendar.md AR*, TimePicker.md AR*). | 4.1.2 |

## 6. Anatomy, parts and theming

`tdt`, `tdt-field` (`-enabled`/`-disabled`, `-open`/`-closed`, `-filled`/`-empty`), `tdt-value`, `tdt-zone`, `tdt-glyph`,
`tdt-pop`, `tdt-presets`, `tdt-preset`, `tdt-body`, `tdt-foot`, `tdt-zone-note`, `tdt-done`. The sheet list needs
`calendar.css`, `timepicker.css` and `datetimepicker.css`. Tokens as DatePicker. Spacing is logical (RTL
mirrors); the body wraps the time columns under the Calendar when the popover is narrow. No motion.

## 7. Relationships

Composes `Calendar` (its current public props only), `TimePanel`, `<Overlay>`, `View`, `Text`.

**Mapping to a zone (C++).** The two ints are a wall-clock reading. The app converts them with
`tessera::time`:

```cpp
auto zone = database.find("Europe/Paris");                       // ZoneDatabase
auto local = LocalDateTime::make(date / 10000, date / 100 % 100, date % 100,
                                 time / 100, time % 100);       // wall clock
auto at = zone->to_instant(*local, CivilPolicy{});               // gap/overlap by policy
```

and back with `zone->to_local(instant)` (then `date = y * 10000 + m * 100 + d`, `time = hh * 100 + mm`).
`CivilPolicy` decides a nonexistent or repeated local time (`ResolvedInstant::kind` says which, so the
app can warn). `today`/`now` come from the same conversion of the current `Instant`.

## 8. Verification map

| Rule | Test |
|---|---|
| Lowering, validation, codegen | `library_daterange_time` |
| FR1 to FR6, AR1 to AR3 | Evidence gap: headless test pending registration (_registration/DateRange.txt) |

## 9. Current state

Implemented, pending verification. Limits: the time has no seconds and no range (a date-dependent time
range needs a record prop); built-in presets are only Now and Clear (a "tomorrow" preset needs date
arithmetic across months, left to the app through the slot); the popover content is built once so a
later open shows the Calendar month last visited; `zone` is a label; no typed input; no `aria-haspopup` prop.

## 10. Decisions and open questions

- **DEC1:** Presets are the `children` slot plus two built-ins, because a parallel array of dates and
  times cannot be zipped without indexing a list.
- **DEC2:** Two scalar callbacks, not one record, until record props exist.
- **Open:** seconds; a Calendar range-mode merge; `stopPropagation`-based nested dismissal.
