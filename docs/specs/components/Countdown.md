# Countdown

The time left until a date and time, in days, hours, minutes and seconds. The owner supplies the present, so
tests drive it with a manual clock.

```text
component: Countdown
family: Content
tier: 4
status: implemented-pending-verification
implementation: complete, packages/tessera-ui/Countdown.tsx, countdown.css
verified_by: [countdown_math, library_date_creative (pending registration), countdown_headless (pending registration)]
```

## 1. Contract at a glance

| Aspect | Contract | Rules |
|---|---|---|
| Props | `label`, `target`, `targetTime`, `now`, `nowTime`, `nowSecond`, `units`, `doneLabel`, `showSeconds`, `announce` | section 3 |
| Time source | The owner's `now` (no clock in a component, no timer hook in the subset) | FR1 |
| Behavior | Whole seconds left, never negative, done state | FR2 to FR5 |
| Accessibility | One polite sentence that changes once a minute by default | AR1 to AR3 |

## 2. Intent and ownership

- **Owns:** the arithmetic and the cells.
- **Does not own:** the clock or its tick (the owner updates `now` from `tessera::time`), time zones (target and now
  are in the same zone, converted by the owner), locale (`units` and `doneLabel` are props).

## 3. Public concepts

| Prop | Type | Default | Meaning |
|---|---|---|---|
| `label` | string | required | Group name |
| `target`, `targetTime` | int, int | required, 0 | `yyyymmdd` (0 = none) and `hhmm` 24-hour |
| `now`, `nowTime`, `nowSecond` | int, int, int | required, 0, 0 | The present: `yyyymmdd`, `hhmm`, second 0 to 59 (clamped) |
| `units` | string list | days, hours, minutes, seconds | Four unit names; each unique |
| `doneLabel` | string | "Time is up" | Shown and announced at or past the target |
| `showSeconds` | bool | true | Draw the seconds cell |
| `announce` | `"minute"`, `"second"`, `"off"` | `"minute"` | What the live region speaks (seconds only for `"second"`; `"off"` is `aria-live="off"`) |

## 4. Behavior rules

| Id | Rule | Reason |
|---|---|---|
| FR1 | The remaining time MUST be computed from the props only; the component MUST NOT read a clock. | Deterministic, testable |
| FR2 | Remaining seconds MUST be `(days(target) - days(now)) * 86400 + target hh/mm - now hh/mm/ss`, the day count exact for 1900 to 2200 (leap years incl. 1900, 2000, 2100). | Proved by `countdown_math` |
| FR3 | The cells MUST read days, then hours, minutes and seconds with two digits, never negative; at or past the target they MUST read zero and the done bar MUST show. | Clear end state |
| FR4 | With `target` or `now` equal to 0 the cells MUST read `--` and nothing is announced. | No fake zero |
| FR5 | `showSeconds=false` MUST hide the seconds cell without changing the others. | Minute-level use |

| State | Carried by | Painted by |
|---|---|---|
| running, done | `tcd-running` / `tcd-done` | muted numbers and the success bar when done |

Allowed variation: a theme may change the cell look. Performance: one pass of integer math per `now` change; a
once-per-second `now` redraws four numbers (damage-limited).

## 5. Accessibility rules

| Id | Rule | Criterion |
|---|---|---|
| AR1 | The widget MUST be a `group` named `label`; the cells MUST be `aria-hidden`, the sentence being the accessible content. | 1.3.1 |
| AR2 | A polite `status` MUST hold the spoken sentence (value and unit per field); with `announce="minute"` it MUST NOT contain seconds, so its text, and thus the announcement, changes at most once a minute even if `now` ticks every second. | 4.1.3, 2.2.2 |
| AR3 | The done state MUST be text (`doneLabel`) in the status, not only a color. | 1.4.1 |
| AR4 | The done fade MUST be removed under reduced motion. | 2.3.3 |

## 6. Anatomy, parts and theming

`tcd` (`-running`/`-done`), `tcd-cells`, `tcd-cell`, `tcd-num`, `tcd-unit`, `tcd-sr` (clipped, in the accessibility tree), `tcd-spoken`,
`tcd-donebar`. Tokens: surface-raised, border, radius-md, space-2/3/8, success, on-success, on-surface(-muted), font tokens, motion-normal.

Tokens only; no literal colors, sizes or durations. Light, dark and density come from the tokens. Layout
uses logical properties and direction-neutral motion, so a right-to-left document mirrors it.

## 7. Relationships

Composes `View`/`Text` only; no hooks. The owner drives `now`: for example a `useObservable` record or a prop pushed from
a C++ timer on the framework clock (`tessera::time::Instant`, [AF2](../../design/app-framework-open-questions.md) timers).

## 8. Verification map

| Rule | Test |
|---|---|
| FR2 | `countdown_math` (tests/unit/countdown_math_tests.cpp): the TSX formulas against `DateOnly` for every day of 1900 to 2200 |
| Lowering, validation, codegen | `library_date_creative` |
| FR3 to FR5, AR1 to AR4 | Evidence gap: gallery headless test pending registration (_registration/DateCreative.txt) |

## 9. Current state and limits

Implemented, pending verification. Limits:

- **No self-ticking.** There is no timer hook in the TSX subset (`setTimeout`/`setInterval` have no lowering and a
  component has no clock), so `now` is a prop. A tick every second re-lowers four numbers; every minute is enough for
  `showSeconds=false`.
- Same-zone only; no zone, DST or leap-second handling (a DST night makes the wall-clock difference one hour off real elapsed time; convert to one zone or to a fixed offset in the owner).
- Years outside 1900 to 2200 are untested; `target` and `now` are `yyyymmdd` ints and an invalid key such as 20260230 counts as March 2.
- The spoken text is built from the `units` words per field, with no plural rules (the owner supplies neutral words).
- Whole seconds only; no sub-second display.

## 10. Decisions and open questions

- **DEC1:** `now` as three ints (date, time, second) because the subset has no date-time value.
- **DEC2:** The live region excludes seconds by default so a screen reader is not flooded.
- **Open:** a clock or timer hook in the subset would let the component tick itself.
