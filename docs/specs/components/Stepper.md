# Stepper

Horizontal or vertical sequence of steps, each `done`, `current`, `upcoming` or `error`, with `aria-current="step"` on the current one. Written against the [template](_template.md).

```text
component: Stepper
family: Navigation
tier: 3
status: implemented-pending-verification
implementation: complete (packages/tessera-ui/Stepper.tsx, Step.tsx, stepper.css)
verified_by: []
```

## 1. Contract at a glance

| Aspect | Contract | Rules |
|---|---|---|
| Props | see section 3 | FR1 to FR4 |
| Behavior | Presentational; the caller owns all state | FR1 |
| Accessibility | Named `list` of `listitem`s, not focusable | AR1 to AR3 |
| Theming | Theme tokens only, no colour literals | section 6 |
| Compatibility | A closed value is never removed in a minor release | AV1 |

## 2. Intent and ownership

A Stepper shows where the user is in a fixed sequence (checkout, setup). It is not a Tabs (it switches nothing) and not a ProgressBar (it names each stage).

- **Owns:** the layout of its parts, the marker and line look per state or tone, the accessible name.
- **Does not own:** the data, the current position, time formatting (the caller passes text), or any navigation.

## 3. Public concepts

| Concept | Closed values or type | Default | Meaning | Invalid value |
|---|---|---|---|---|
| Stepper `label` | string, required | n/a | Accessible name of the list | n/a |
| Stepper `orientation` | `horizontal`, `vertical` | `horizontal` | Layout direction | No layout class applies |
| Stepper `children` | `Step`s | n/a | The steps | n/a |
| Step `label` | string, required | n/a | Title and name | n/a |
| Step `description` | string | `""` | Optional second line, omitted when empty | n/a |
| Step `state` | `upcoming`, `current`, `done`, `error` | `upcoming` | Progress state | Painted like no state |
| Step `marker` | string | `""` | Circle text for upcoming/current (its number) | n/a |
| Step `last` | boolean | false | Hides the line after the final step | n/a |

## 4. Behavior rules

| Id | Rule | Reason |
|---|---|---|
| FR1 | A Stepper MUST render one list with its Steps in order; it MUST NOT hold state. | Caller owns progress. |
| FR2 | A done Step MUST show a check and an error Step "!" instead of `marker`. | State without colour alone. |
| FR3 | The line MUST be hidden on a `last` Step and accent-coloured after a done Step. | Shows progress. |
| FR4 | Only the Step with `state="current"` MUST report `aria-current="step"`. | Announces position. |

| State | Carried by | Painted by |
|---|---|---|
| done, current, upcoming, error | `tstep-<state>` class | `tstep-marker`, `tstep-line`, `tstep-title` |

| Id | Rule |
|---|---|
| AV1 | A theme may change colours, marker size and spacing; it may not remove the state or tone distinction. |

## 5. Accessibility rules

| Id | Rule | Criterion |
|---|---|---|
| AR1 | The list is `role="list"` named by `label`. | 4.1.2 |
| AR2 | Each Step is a `listitem` named "<label>, <state>". | 1.4.1 |
| AR3 | Marker and line are `aria-hidden`; Steps are not focusable and have no keyboard behavior. | 4.1.2 |

## 6. Anatomy, parts and theming

| Part | Mapping | Notes |
|---|---|---|
| `tstp` | target | The list; `tstp-horizontal`/`tstp-vertical` |
| `tstep` | target | One step; `tstep-<state>` |
| `tstep-rail` | target | Holds marker and line; decorative |
| `tstep-marker` | target | The circle (number, check or "!") |
| `tstep-line` | target | The connector |
| `tstep-text`, `tstep-title`, `tstep-desc` | target | Title and description |

- **Attributes:** `role=list`, `role=listitem`, `aria-label`, `aria-current="step"|"false"`, `aria-hidden` on rail parts.
- **Variables:** none.
- **Theme keys:** `base`, `orientation:horizontal`, `orientation:vertical`, `state:done|current|upcoming|error`.
- **Tokens read:** `--accent`, `--on-accent`, `--danger`, `--on-danger`, `--success`, `--warning`, `--border`, `--border-strong`, `--surface`, `--on-surface`, `--on-surface-muted`, `--space-*`, `--radius-lg`, font and control-height tokens.

## 7. Relationships

Composes `Step` (Step.tsx) in the Children slot; uses `Text` and `View` only. No hooks. A component cannot forward its children into another component's slot (ir-v1.md section 3.4), so the container and the item are separate files like `Tabs`/`Tab`.

## 8. Verification map

| Rule | Test | States | Failure signal |
|---|---|---|---|
| FR1 to FR4, AR1 to AR3 | Evidence gap: the headless test and gallery page are registered by the integrator (see `_registration/Stepper.txt`) | all | Wrong role, name or state |

## 9. Current state

Implemented in packages/tessera-ui/Stepper.tsx, Step.tsx, stepper.css; not yet built or verified.

Gaps: no clickable/interactive steps (an `onSelect` per Step is a later slice); no gallery page, golden or accessibility snapshot yet.

## 10. Decisions and open questions

- **DEC1:** string props with literal defaults (`state`, `tone`, `orientation`) feed class names through a template, like `Badge`; an unknown value paints with no state colour.
- **DEC2:** `last` is an explicit prop because the engine's selector support for `:last-child` is not relied on.
- **Open:** a rich-content slot (`children`) for the item body, once a component may take an optional slot.
