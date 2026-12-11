# Timestamp

A formatted date and time with a hover detail and optional copy, against the [template](_template.md); anatomy from the [component catalogue](../../design/component-catalogue/content.md) (Formatted text; Hover card; Hover card row; Copy button).

```text
component: Timestamp
family: Content
tier: 4
status: draft
implementation: partial (packages/tessera-ui/Timestamp.tsx, timestamp.css; hover card is a one-row Tooltip)
verified_by: [library_content, codegen_clock_tsx_runtime]
```

## 1. Contract at a glance

| Aspect | Contract | Rules |
|---|---|---|
| Props | `label`, `date`, `time`, `format`, `showTime`, `months`, `emptyLabel`, `copyable`, `copyLabel`, `copied`, `failed`, `onCopy`, `relative`, `utcOffset`, `nowLabel`, `agoLabel`, `inLabel`, `minuteLabel`, `hourLabel`, `dayLabel` | section 3 |
| Behavior | Day, month name, year (and time) from `yyyymmdd`/`hhmm`, or the relative time to the app clock | FR1 to FR7 |
| Accessibility | `group`; tooltip describes only | AR1, AR2 |
| Theming | Targets `text`, `day`, `month`, `year`, `time`, `copy` | section 6 |

## 2. Intent and ownership

Lists and logs show when something happened. The component formats a calendar key consistently and offers the full value on hover.

- **Owns:** formatting a date key and optional time, the relative time to the app clock ("5 min ago", ticking with `useNow`, #1611), the empty state and the copy affordance.
- **Does not own:** time-zone rules and locale data (the owner passes the UTC offset and the words), and the clipboard write (the owner, as `CopyButton`).

## 3. Public concepts

| Concept | Closed values or type | Default | Meaning | Invalid value |
|---|---|---|---|---|
| `label` | text | required | Group name ("Created") | Compile error when missing |
| `date` | int `yyyymmdd` | required | 0 = none | 0 shows `emptyLabel`; an invalid key such as 20260230 counts as March 2 |
| `time`, `showTime` | int `hhmm`, bool | 0, false | 24-hour time shown after the date | none |
| `format` | `date`, `short`, `iso` | `date` | "8 Dec 2026", "8 Dec", "2026-12-08" | Unknown value acts as `date` |
| `months` | string list of 12 | English short names | Localised month names | A short list leaves the month blank |
| `emptyLabel` | text | "—" | Shown when there is no date | none |
| `copyable`, `copyLabel`, `copied`, `failed`, `onCopy` | bool, text, bool, bool, () => void | false, "Copy timestamp", false, false, none | `CopyButton` contract | none |
| `relative` | bool | false | Show the distance to the app clock instead of the date | none |
| `utcOffset` | int minutes | 0 | `date`/`time` are local at this offset east of UTC | none |
| `nowLabel`, `agoLabel`, `inLabel` | text | "just now", "ago", "in" | Words of the relative text ("5 min ago", "in 2 h") | none |
| `minuteLabel`, `hourLabel`, `dayLabel` | text | "min", "h", "d" | Unit words | none |

## 4. Behavior rules

| Id | Rule | Reason |
|---|---|---|
| FR1 | The pieces MUST be derived from the props and the `useNow` value only; the component MUST NOT read a wall clock. | Deterministic under `ManualClock`. |
| FR2 | `format="iso"` MUST draw `yyyy-mm-dd`; `date` draws day, month name and year; `short` omits the year. | Closed formats. |
| FR3 | `showTime` MUST add `hh:mm` with two-digit fields. | Clock part. |
| FR4 | With `date` equal to 0 only `emptyLabel` MUST show. | No fake date. |
| FR5 | Hover MUST show the full `yyyy-mm-dd hh:mm` in a Tooltip; `copyable` MUST add a Copy button that calls `onCopy`. | Detail and copy. |
| FR6 | `relative` MUST replace the date pieces with one text: under a minute `nowLabel`; else whole minutes (under an hour), hours (under a day) or days, as `<n> <unit> <agoLabel>` in the past and `<inLabel> <n> <unit>` ahead, refreshed on a 30 s timer deadline. | Relative time. |
| FR7 | Without `relative` it MUST arm no timer; unmount MUST cancel the tick. | Idle at zero presents. |
| AV1 | A theme may restyle the text and the copy button. | Look only. |
| PR1 | Integer math per `date` change; no allocation per frame. | Long lists. |

| State | Carried by | Painted by |
|---|---|---|
| empty / filled | style display on the pieces | muted empty text |

ORD1: `date` 0 wins over `showTime` and `format`.

## 5. Accessibility rules

| Id | Rule | Criterion |
|---|---|---|
| AR1 | The root MUST be a `group` named `label` whose text reads in order. | 1.3.1 |
| AR2 | The tooltip MUST NOT be the only place the full date appears (Tooltip is a description). | 1.3.1 |

## 6. Anatomy, parts and theming

| Part | Mapping | Notes |
|---|---|---|
| Formatted text | target | `tts-text` with `tts-day`, `tts-month`, `tts-year`, `tts-iso`, `tts-time`, `tts-empty`, `tts-relative`. |
| Hover card | delegatesTo | `Tooltip` (text only). |
| Hover card row | none | `unsettled`: a rich multi-row card (local time, UTC, relative) needs a rich Tooltip or a Popover with a Children slot; see section 9. |
| Copy button | delegatesTo | `CopyButton` |

- **Attributes:** `role="group"`.
- **Variables:** none yet (tokens only).
- **Theme keys:** `base`.
- **Tokens read:** `--on-surface(-muted)`, font and space tokens.

## 7. Relationships

Composes `Tooltip` (an `Overlay`), `CopyButton`, `View`, `Text`; uses `useNow` (so it requires the `TimerHost` service, `tessera.timers`). Family: Content.

## 8. Verification map

| Rule | Test | States | Failure signal |
|---|---|---|---|
| FR1 to FR5, AR1 | `library_content` (lowers with Tooltip and CopyButton) | empty, filled | Lowering error |
| FR6, FR7 | `codegen_clock_tsx_runtime` (generated Timestamp on a `ManualClock`: minutes, hours, days ago, ahead, just now, `utcOffset`, absolute arms nothing, unmount) | relative, absolute | Wrong text or a queued deadline |
| AR2, AV1, PR1 | Evidence gap: no headless test | all | Missing date text |

## 9. Current state

Implemented as formatted text or ticking relative time (#1611), a one-row tooltip and an optional copy button. Not done: the multi-row hover card (blocked on a rich hover-card surface, a Popover with hover trigger), zone rules (the owner passes `utcOffset`) and plural-aware locale text. In the design-time preview (no effects, no clock) `relative` measures against the fixed preview instant 2026-01-01T00:00:00Z, so the preview is deterministic but not live. In an app the `TimerHost` comes from the window's device group (`WindowDevice::services()`) or `TestApp`; no wiring is needed.

## 10. Decisions and open questions

- **DEC1:** Month names are a prop so the owner localises without locale tables in the subset.
- **DEC2:** Relative time reads the app clock through `useNow` (30 s tick: minute resolution with at most 30 s lag) and compares Unix milliseconds of the local `date`/`time` at `utcOffset`; the words are props, like the month names.
