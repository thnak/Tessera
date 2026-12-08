# AgendaCalendar

A month calendar with event dots on the days and, below the grid, the agenda of the selected day. It is
[Calendar](Calendar.md)'s grid (same props, date key and keyboard) with dots and a list.

```text
component: AgendaCalendar (AgendaRow, AgendaDay, AgendaDot, AgendaItem)
family: Input
tier: 4
status: implemented-pending-verification
implementation: complete, packages/tessera-ui/{AgendaCalendar,AgendaRow,AgendaDay,AgendaDot,AgendaItem}.tsx, agenda-calendar.css (plus calendar.css parts)
verified_by: [library_date_creative (pending registration), agenda_calendar_headless (pending registration)]
```

## 1. Contract at a glance

| Aspect | Contract | Rules |
|---|---|---|
| Props | Calendar's value/range props, `eventDays`, `eventKinds`, `maxDots`, `agendaLabels`, `agendaDays`, `agendaKinds`, labels | section 3 |
| Dots | Up to `maxDots` per day, colour by kind, count also in the day's name | FR2, FR3 |
| Agenda | The selected day's entries in written order, empty and pick states | FR4, FR5 |
| Accessibility | `group` > `grid`, a `region` with a `list` and a polite status | AR1 to AR4 |

## 2. Intent and ownership

- **Owns:** the shown month, the uncontrolled selection, the dots and the agenda filtering.
- **Does not own:** the events (the owner's lists), recurrence, time of day, the clock, locale.

## 3. Public concepts

| Prop | Type | Default | Meaning |
|---|---|---|---|
| Calendar props | as [Calendar](Calendar.md) section 3 (without `onMonthChange`) | same | Same contract |
| `eventDays` | int list | empty | `yyyymmdd` of each event (dots) |
| `eventKinds` | int list | empty | Kind of each event, parallel to `eventDays`, 1 to 4 colour, 0 neutral; MUST be the same length |
| `maxDots` | int | 3 | Dots drawn per day (the rest only in the count) |
| `agendaLabels`, `agendaDays`, `agendaKinds` | string list, int list, int list | empty | Entry text, its `yyyymmdd`, optional kind; parallel |
| `agendaTitle`, `eventsLabel`, `emptyLabel`, `pickLabel` | string | English | Region name, count word, empty text, no-selection text |

## 4. Behavior rules

| Id | Rule | Reason |
|---|---|---|
| FR1 | The grid, header, selection and range MUST behave as Calendar's FR1 to FR7. | One contract |
| FR2 | A day MUST draw a dot for each of its first `maxDots` events, coloured by `eventKinds`; a day with none MUST draw none. | Density at a glance |
| FR3 | A day button's name MUST be the ISO date, plus `, N eventsLabel` when N is above 0. | Dots are not the only carrier |
| FR4 | The agenda MUST list exactly the `agendaLabels` whose `agendaDays` entry equals the selected day, in written order. | Predictable list |
| FR5 | With no selection the status MUST say `pickLabel`; with a selection and no entry, `emptyLabel`. | Empty states |
| FR6 | The cell MUST create dot nodes only when it has an event. | Quiet months cost nothing |

| State | Carried by | Painted by |
|---|---|---|
| selected, today, disabled, outside | as Calendar (`tag-day-*`) | accent fill, ring, dim, empty |
| has events | dots in `tag-dots`, name suffix | colored dots (selected: on-accent) |



## 5. Accessibility rules

| Id | Rule | Criterion |
|---|---|---|
| AR1 | The widget MUST be a `group` named `label` with a grid of rows and gridcells, a day `button` each (Calendar AR1, AR2). | 1.3.1, 4.1.2 |
| AR2 | Dots MUST be `aria-hidden`; the count MUST be in the button name. | 1.4.1 |
| AR3 | The agenda MUST be a `region` named `agendaTitle` holding a `list` of `listitem`s, and the empty or pick text a polite `status`. | 4.1.3 |
| AR4 | Keyboard MUST be Calendar's (one Tab stop, arrows, PageUp/PageDown, Enter or Space). | 2.1.1 |

## 6. Anatomy, parts and theming

`tag`, `tag-row`, `tag-cell`, `tag-day` (state suffixes), `tag-num`, `tag-dots`, `tag-dot` (`-1` to `-4`), `tag-agenda`,
`tag-agenda-title`, `tag-list`, `tag-item`, `tag-item-text`, `tag-empty`; header and weekday parts are Calendar's
`tcal-*` (calendar.css in the same sheet list). Tokens: accent, success, warning, danger, on-accent, surface-hover,
surface-sunken, border, radius-md, radius-sm, space-1 to 3, control-height, focus-ring(-width), opacity-disabled, font tokens.

Tokens only; no literal colors, sizes or durations. Light, dark and density come from the tokens. Layout
uses logical properties and direction-neutral motion, so a right-to-left document mirrors it.

## 7. Relationships

Composes `AgendaRow` > `AgendaDay` > `AgendaDot` (one list level per template) and `AgendaItem`; hooks `useState`.
Does not use `CalendarDay`, which has no dot slot.

## 8. Verification map

| Rule | Test |
|---|---|
| Lowering, validation, codegen | `library_date_creative` |
| Date math | `calendar_math` |
| FR2 to FR6, AR1 to AR4 | Evidence gap: gallery headless test pending registration (_registration/DateCreative.txt) |

## 9. Current state and limits

Implemented, pending verification. Limits:

- **Cost is event-count dependent.** Each day cell scans `eventDays` (a `filter`) and each dot scans the earlier events
  (`O(n^2)` per day with events), and the agenda scans per entry. Sized for a few dozen events per month (about 100 at most);
  pass only the shown month's events for more. Dot nodes exist only on days with events (FR6), but then one hidden node per event.
- Parallel lists must be the same length; a kind missing for an event draws no dot (the count still counts it).
- The subset cannot index a list, so kinds and day matches use `slice` plus `filter` or `map`.
- The `tag-*` grid duplicates Calendar's header and keyboard markup (no shared hook); a Calendar change must be mirrored.
- No multi-day events, recurrence, time of day or overflow "+N" chip (the count is in the name). One date selected.
- Agenda items are filtered by display (`display: none`) not removal; a very long agenda keeps its hidden rows.

## 10. Decisions and open questions

- **DEC1:** Separate dot and agenda lists, so a grid can mark days without agenda text.
- **DEC2:** The count is in the button name, the dots are decoration.
- **Open:** a record-valued event prop (the subset forbids it today) would replace the parallel lists.
