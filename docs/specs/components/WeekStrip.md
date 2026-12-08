# WeekStrip

A component spec in the [template](_template.md) format (ADR-064 item 4). A compact horizontal strip of days
(a week by default) for picking one date, with previous and next week buttons; the one-row cousin of
[Calendar](Calendar.md), for schedules and date-first screens.

```text
component: WeekStrip (WeekStripDay)
family: Input
tier: 4
status: implemented-pending-verification
implementation: complete, packages/tessera-ui/{WeekStrip,WeekStripDay}.tsx, weekstrip.css
verified_by: [date_views_math, library_date_views, date_views_headless (pending registration)]
```

## 1. Contract at a glance

| Aspect | Contract | Rules |
|---|---|---|
| Props | `label`, `value`, `defaultValue`, `controlled`, `today`, `viewDate`, `min`, `max`, `firstDay`, `days`, `weekdays`, `prevLabel`, `nextLabel`, `disabled`, `onChange`, `onPick` | section 3 |
| Date type | An `int` key `yyyymmdd`, 0 for none (as Calendar) | FR1 |
| Behavior | Week stepping, pick a day, min/max, horizontal scroll | FR2 to FR7 |
| Accessibility | `group` of day `button`s named by the ISO date | AR1 to AR5 |
| Keyboard | Tab enters the strip once, Left/Right rove, PageUp/PageDown move a week | AR3 |

## 2. Intent and ownership

- **Owns:** the first visible day (a day number held in state), the uncontrolled selection, the day states.
- **Does not own:** the clock (`today` is a prop), locale (weekday names are a prop), month names, range
  selection, time of day, the month grid ([Calendar](Calendar.md)).

## 3. Public concepts

| Prop | Type | Default | Meaning |
|---|---|---|---|
| `label` | string | required | Group name |
| `value`, `defaultValue`, `controlled` | int, int, bool | 0, 0, false | Selection: uncontrolled from `defaultValue`, or caller-owned |
| `today` | int | 0 | Marks that day (`aria-current="date"`) |
| `viewDate` | int | 0 | A day in the first shown week at mount; else value, `defaultValue`, `today`, else 1970-01-01 |
| `min`, `max` | int | 0 | Inclusive bounds; 0 is unbounded |
| `firstDay` | int 0..6 | 1 | First weekday of the strip: 0 Sunday to 6 Saturday; clamped |
| `days` | int 7..14 | 7 | Days shown; clamped |
| `weekdays` | string list | Su..Sa | Seven unique names, Sunday first |
| `prevLabel`, `nextLabel` | string | English | Button names |
| `disabled` | bool | false | No picking; the buttons still work |
| `onChange` | `(value: int) => void` | none | The pick, only when it changes |
| `onPick` | `(value: int) => void` | none | Every pick |

**Day count.** Internally the strip holds a day number counted from 1970-01-01, equal to
`DateOnly::days_since_epoch()`, so a week step is `+ 7` and month and year borders need no special case. The
cells decode it with integer floor-and-multiply (no `%`), proved by `date_views_math`.

## 4. Behavior rules

| Id | Rule | Reason |
|---|---|---|
| FR1 | A date MUST be the `yyyymmdd` int; 0 MUST mean none. | One orderable value |
| FR2 | The strip MUST start on the `firstDay` weekday on or before the seed and show `days` consecutive days. | Predictable weeks |
| FR3 | A day outside `min`/`max` MUST be `aria-disabled` and MUST NOT call `onChange`/`onPick`. | Range contract |
| FR4 | The buttons MUST move seven days, crossing month and year borders, and MUST be disabled when the strip's first day is at or before `min` (previous) or its last day at or after `max` (next). | No dead week |
| FR5 | A pick MUST set the selection (uncontrolled), call `onChange` only when it changed, and call `onPick` always. `controlled` shows `value` and only reports. | Same as Calendar |
| FR6 | The strip does not follow a later change of `value`/`viewDate`. | No jumps while browsing |
| FR7 | The day row MUST scroll horizontally inside `<Scroll axis="x">` when the parent is narrower than it. | 14 days do not fit a phone |

| State | Carried by | Painted by |
|---|---|---|
| selected | `aria-pressed`, `twk-day-selected` | accent fill |
| today | `aria-current="date"`, `twk-day-today` | accent ring |
| disabled | `aria-disabled`, `twk-day-disabled` | dimmed |

## 5. Accessibility rules

| Id | Rule | Criterion |
|---|---|---|
| AR1 | The widget MUST be a `group` named `label` holding day `button`s. | 1.3.1 |
| AR2 | Each day MUST be named by its ISO date `yyyy-mm-dd` (locale-neutral). | 4.1.2 |
| AR3 | The days are a `focusGroup="horizontal"`: one Tab stop, Left/Right rove; PageUp/PageDown move a week. Enter and Space pick. | 2.1.1 |
| AR4 | The range title (`2026-12-07 – 2026-12-13`) is a polite `status` so a week change is announced. | 4.1.3 |
| AR5 | Selection and today MUST NOT rely on color alone: a fill plus `aria-pressed`, a ring plus `aria-current`. | 1.4.1 |

## 6. Anatomy, parts and theming

`twk`, `twk-title`, `twk-bar`, `twk-nav` (`-enabled`/`-disabled`), `twk-scroll`, `twk-days`, `twk-day`
(`-selected`/`-plain`, `-today`/`-other`, `-enabled`/`-disabled`), `twk-weekday`, `twk-num`. Tokens: as Calendar. Logical
properties only (`margin-inline-end`), so a right-to-left parent mirrors the strip. No motion.

## 7. Relationships

Composes `View`/`Text`/`Scroll`; `WeekStripDay` is the per-day component (the strip is one list level). Hooks:
`useState`. Sibling of [Calendar](Calendar.md).

## 8. Verification map

| Rule | Test |
|---|---|
| FR2, FR4 (start, lead, week stepping, border crossing) | `date_views_math` against `DateOnly` and `civil_from_days` |
| Lowering, validation, codegen | `library_date_views` |
| FR1, FR3, FR5 to FR7, AR1 to AR5 | Evidence gap: gallery headless test pending registration (_registration/DateViews.txt) |

## 9. Current state

Implemented, pending verification. Limits:

- **No `%` and no `formatNumber` in generated code yet**: remainders are `x - n * floor(x / n)` and ISO names are built from ints with a zero-pad ternary.
- **Props are scalars or same-type arrays only** (no record props), so dates travel as `int` keys and names as `string[]`; the subset has no date type.
- **One list level per template**: grids are an outer list of row or column components, each holding the inner list.
- **No scroll-into-view of the selected day**: a 14-day strip in a narrow parent starts at its left edge; a
  focused day scrolls by the engine's focus rule, which has not been run here.
- The strip moves by whole weeks only; no drag or momentum, no month names, no select-by-swipe.
- Day cells are laid out by CSS min width, so very long weekday names widen every cell.

## 10. Decisions and open questions

- **DEC1:** State is a day number, not a key, so stepping needs no month arithmetic; the key is rebuilt per cell.
- **DEC2:** `days` is capped at 14 (two weeks): more is a calendar's job.
- **Open:** `scrollIntoView` for the selected day once the `Scroll` intrinsic exposes it to components.
