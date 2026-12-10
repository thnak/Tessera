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
| Props | `label`, `elapsed`, `running`, `showHours` | section 3 |
| Behavior | Formats whole seconds as MM:SS or HH:MM:SS | FR1 to FR4 |
| Accessibility | `group`; not a live region | AR1, AR2 |
| Theming | Targets `text`, `hours`, `minutes`, `seconds`, `sep` | section 6 |

## 2. Intent and ownership

Recording, workout and session screens show elapsed time. Like `Countdown`, the component has no clock: the owner supplies the value.

- **Owns:** the formatting and the digit layout.
- **Does not own:** the clock and its tick (the owner updates `elapsed` from `tessera::time`; no timer hook exists in the subset, ADR-090), start/stop/reset controls, and sub-second display.

## 3. Public concepts

| Concept | Closed values or type | Default | Meaning | Invalid value |
|---|---|---|---|---|
| `label` | text | required | Group name ("Elapsed") | Compile error when missing |
| `elapsed` | int seconds | required | Time to show; negative counts as 0 | Clamped to 0 |
| `running` | bool | false | Marks running vs paused (muted) | none |
| `showHours` | bool | false | HH:MM:SS; otherwise minutes run past 59 | none |

## 4. Behavior rules

| Id | Rule | Reason |
|---|---|---|
| FR1 | The text MUST be computed from the props only; the component MUST NOT read a clock. | Deterministic, testable. |
| FR2 | Minutes and seconds MUST be two digits; hours two digits with `showHours`. | Stable width. |
| FR3 | Without `showHours`, minutes MUST count total minutes (3 600 s reads 60:00). | No lost time. |
| FR4 | Negative `elapsed` MUST read 00:00. | No negative display. |
| AV1 | A theme may change the face; the mono digits SHOULD stay. | Width stability. |
| PR1 | One pass of integer math per `elapsed` change. | Per-second ticks. |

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

Composes `View` and `Text`; no hooks. Sibling of `Countdown`. Family: Content.

## 8. Verification map

| Rule | Test | States | Failure signal |
|---|---|---|---|
| FR1 to FR4, AR1 | `library_content` (lowers; `elapsed` int prop) | running, paused | Lowering error |
| AR2, AV1, PR1 | Evidence gap: no headless test | all | Live region added |

## 9. Current state

Implemented. Limits: no self-ticking (no timer hook), whole seconds only, hours above 99 widen the field.

## 10. Decisions and open questions

- **DEC1:** Same owner-driven clock design as `Countdown` (DEC1 there).
- **Open:** a clock or timer hook in the subset would let it tick itself.
