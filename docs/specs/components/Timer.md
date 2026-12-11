# Timer

An elapsed-time readout, against the [template](_template.md); anatomy from the [component catalogue](../../design/component-catalogue/content.md) (Elapsed time).

```text
component: Timer
family: Content
tier: 2
status: draft
implementation: complete (packages/tessera-ui/Timer.tsx, timer.css)
verified_by: [library_content]
```

## 1. Contract at a glance

| Aspect | Contract | Rules |
|---|---|---|
| Props | `label`, `elapsed`, `startedAt`, `running`, `showHours` | section 3 |
| Behavior | Formats whole seconds as MM:SS or HH:MM:SS; ticks itself while running | FR1 to FR6 |
| Accessibility | `group`; not a live region | AR1, AR2 |
| Theming | Targets `text`, `hours`, `minutes`, `seconds`, `sep` | section 6 |

## 2. Intent and ownership

Recording, workout, call and session screens show elapsed time. The component ticks itself with `useNow` (issue #1611, [jsx-subset-v1-jsx.md section 12.1](../jsx-subset-v1-jsx.md#121-timers-in-effects-adr-104)): the owner gives the start instant and the component refreshes once a second on a timer deadline.

- **Owns:** the formatting, the digit layout and the one-second tick while running.
- **Does not own:** the start instant and the banked time (`startedAt`, `elapsed`), start/stop/reset controls, and sub-second display.

## 3. Public concepts

| Concept | Closed values or type | Default | Meaning | Invalid value |
|---|---|---|---|---|
| `label` | text | required | Group name ("Elapsed") | Compile error when missing |
| `elapsed` | int seconds | 0 | Seconds banked before `startedAt` (all of the time when owner-driven); a negative total counts as 0 | Clamped to 0 |
| `startedAt` | float ms | 0 (none) | Start of the current run on the app clock (the scale `useNow` returns: Unix milliseconds in an app) | 0 or less: no run, `elapsed` alone |
| `running` | bool | false | Running ticks (with `startedAt`) and is drawn normally; paused is muted and arms nothing | none |
| `showHours` | bool | false | HH:MM:SS; otherwise minutes run past 59 | none |

## 4. Behavior rules

| Id | Rule | Reason |
|---|---|---|
| FR1 | The text MUST be computed from the props and the `useNow` value only; the component MUST NOT read a wall clock. | Deterministic under `ManualClock`. |
| FR2 | Minutes and seconds MUST be two digits; hours two digits with `showHours`. | Stable width. |
| FR3 | Without `showHours`, minutes MUST count total minutes (3 600 s reads 60:00). | No lost time. |
| FR4 | Negative `elapsed` MUST read 00:00. | No negative display. |
| FR5 | While `running` with `startedAt` set, the shown time MUST be `elapsed` plus the whole seconds from `startedAt` to the clock, refreshed on a 1 s timer deadline. | Self-ticking. |
| FR6 | Paused, or without `startedAt`, it MUST arm no timer, so a static screen schedules no wake and presents nothing; unmount MUST cancel the tick. | Idle at zero presents. |
| AV1 | A theme may change the face; the mono digits SHOULD stay. | Width stability. |
| PR1 | One pass of integer math per tick or prop change; one timer slot, no allocation per tick. | Per-second ticks. |

| State | Carried by | Painted by |
|---|---|---|
| running / paused | `ttmr-running` / `ttmr-paused` | muted when paused |

No precedence rules.

## 5. Accessibility rules

| Id | Rule | Criterion |
|---|---|---|
| AR1 | The root MUST be a `group` named `label`. | 1.3.1 |
| AR2 | The timer MUST NOT be a live region (a per-second announcement is hostile); an owner who wants milestones announces them with `useAnnounce`. | 2.2.2, 4.1.3 |

## 6. Anatomy, parts and theming

| Part | Mapping | Notes |
|---|---|---|
| Elapsed time | target | `ttmr-text` with `ttmr-hours`, `ttmr-minutes`, `ttmr-seconds`, `ttmr-sep`. |

- **Attributes:** `role="group"`.
- **Variables:** none yet (tokens only).
- **Theme keys:** `base`.
- **Tokens read:** `--font-mono`, `--on-surface`, `--on-surface-muted`, font tokens.

## 7. Relationships

Composes `View` and `Text`; uses `useNow` (so it requires the `TimerHost` service, `tessera.timers`). Sibling of `Countdown`. Family: Content.

## 8. Verification map

| Rule | Test | States | Failure signal |
|---|---|---|---|
| FR1 to FR4, AR1 | `library_content` (lowers; `elapsed` int, `startedAt` float, TimerHost requirement) | running, paused | Lowering error |
| FR1 to FR6 | `codegen_clock_tsx_runtime` (generated Timer on a `ManualClock`: mount read, tick, missed periods, pause arms nothing, resume, unmount) | running, paused | Wrong digits or a queued deadline |
| AR2, AV1, PR1 | Evidence gap: no headless semantics test | all | Live region added |

## 9. Current state

Implemented, self-ticking (#1611). Limits: whole seconds only, hours above 99 widen the field, and the design-time preview runs no effect, so it shows the run as of the fixed preview instant (2026-01-01T00:00:00Z). The `TimerHost` comes from the window's device group (`WindowDevice::services()`, anchored to the Unix epoch at startup) or `TestApp`, so an app does no timer wiring; `codegen_clock_tsx_app` mounts it in a `TestApp` and checks it ticks and that a paused Timer presents nothing.

## 10. Decisions and open questions

- **DEC1:** The run is anchored to an instant (`startedAt`), not counted tick by tick: a tick reads the clock, so a missed or held period (a suspended app) never loses time.
- **DEC2:** `elapsed` stays the banked total, so pause and reset remain the owner's (they own the controls).
