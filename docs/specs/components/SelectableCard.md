# SelectableCard

The togglable Card of the Container family, against the [template](_template.md). Catalogue row: [container.md](../../design/component-catalogue/container.md) (Container; Content).

```text
---
component: SelectableCard
family: Container
tier: 3
status: draft
implementation: complete, packages/tessera-ui/SelectableCard.tsx, card-action.css
verified_by: [library_action_container]
---
```

## 1. Contract at a glance

| Aspect | Contract | Rules |
|---|---|---|
| Props | `label`, `selected`, `defaultSelected`, `controlled`, `onChange`, `disabled`, `children` | section 3 |
| Behavior | Toggles on a click, Enter or Space; uncontrolled by default | FR1 to FR3 |
| Accessibility | `checkbox` named by `label` with `aria-checked` | AR1 |
| Theming | Targets `tsc`, `tsc-on`, `tsc-content` | section 6 |
| Compatibility | The ToggleButton controlled/uncontrolled shape | AV1 |

## 2. Intent and ownership

A card the user picks on or off (an add-on, a feature). For exactly one of several, use [SelectableCardGroup](SelectableCardGroup.md).

- **Owns:** the selected state (uncontrolled) and the toggle.
- **Does not own:** the content; the set semantics (the group).

## 3. Public concepts

| Concept | Closed values or type | Default | Meaning | Invalid value |
|---|---|---|---|---|
| `label` | text | required | Accessible name | Compile error when missing |
| `selected` | boolean | false | Controlled state | n/a |
| `defaultSelected` | boolean | false | Uncontrolled seed | n/a |
| `controlled` | boolean | false | Use `selected` instead of own state | n/a |
| `onChange` | `(bool) => void` | none | Reports the new state | n/a |
| `disabled` | boolean | false | No change, no report | n/a |

## 4. Behavior rules

| Id | Rule | Reason |
|---|---|---|
| FR1 | An activation MUST report `!selected` through `onChange` and flip the own state when uncontrolled. | ToggleButton contract. |
| FR2 | A controlled card MUST show `selected` regardless of its own state. | The caller decides. |
| FR3 | A disabled card MUST NOT change or report. | Disabled contract. |
| AV1 | A theme may restyle the selected look, not the role. | Look only. |
| PR1 | One state slot per card. | No per-frame work. |

| State | Carried by | Painted by |
|---|---|---|
| off | `aria-checked="false"`, `tsc-off` | `base` |
| on | `aria-checked="true"`, `tsc-on` | `state:selected` |
| disabled | `aria-disabled`, `tsc-disabled` | `state:disabled` |

ORD1: disabled beats selected for activation.

## 5. Accessibility rules

| Id | Rule | Criterion |
|---|---|---|
| AR1 | A focusable `checkbox` named by `label` with `aria-checked` and `aria-disabled`. | 4.1.2 |
| AR2 | The selected state is the role value plus a thicker border, not color alone. | 1.4.1 |

## 6. Anatomy, parts and theming

| Part | Mapping | Notes |
|---|---|---|
| `tsc` | target | The surface. |
| `tsc-content` | target | The content column. |

- **Attributes:** `role="checkbox"`, `aria-checked`, `aria-label`, `aria-disabled`.
- **Variables:** none (the look reads role tokens only).
- **Theme keys:** `base`, `state:selected`, `state:disabled`, `state:focus-visible`.
- **Tokens read:** `--surface-raised`, `--surface-hover`, `--surface-pressed`, `--border`, `--accent`, `--on-surface`, `--radius-lg`, `--space-*`, focus ring tokens.

## 7. Relationships

Hooks: `useState`. Sibling of ToggleButton, Checkbox. Family: Container.

## 8. Verification map

| Rule | Test | States | Failure signal |
|---|---|---|---|
| FR1 to FR3, AR1 | `library_action_container` | static | wrong role |
| AR2, AV1 | Evidence gap: no golden | all | n/a |

## 9. Current state

Implemented. Gap: `usePressFeedback` is not used (no pressed look); `:hover` and `:focus-visible` carry the feedback.

## 10. Decisions and open questions

- **DEC1:** `checkbox` role, because a standalone card is a boolean; the group uses `radio`.
