# ClickableCard

The pressable Card of the Container family, against the [template](_template.md). Catalogue row: [container.md](../../design/component-catalogue/container.md) (Container; Content).

```text
---
component: ClickableCard
family: Container
tier: 2
status: draft
implementation: complete, packages/tessera-ui/ClickableCard.tsx, card-action.css
verified_by: [library_action_container]
---
```

## 1. Contract at a glance

| Aspect | Contract | Rules |
|---|---|---|
| Props | `label`, `onPress`, `disabled`, `children` | section 3 |
| Behavior | The whole card is one action | FR1 to FR3 |
| Accessibility | `button` named by `label` | AR1, AR2 |
| Theming | Targets `tcc`, `tcc-content` | section 6 |
| Compatibility | Part and prop names are API | AV1 |

## 2. Intent and ownership

A tile that opens something (a project, a document). `Card` (`packages/tessera-ui/Card.tsx`) is layout without a role; making it pressable changes what a click means, so it is its own component.

- **Owns:** the press, focus and disabled behavior of the surface.
- **Does not own:** the content, and any control inside it (none should be interactive).

## 3. Public concepts

| Concept | Closed values or type | Default | Meaning | Invalid value |
|---|---|---|---|---|
| `label` | text | required | Accessible name | Compile error when missing |
| `onPress` | `() => void` | required | Runs once per activation | n/a |
| `disabled` | boolean | false | No activation | n/a |
| `children` | `Children` | required | The card content | n/a |

## 4. Behavior rules

| Id | Rule | Reason |
|---|---|---|
| FR1 | A click, Enter or Space MUST call `onPress` once. | Button activation. |
| FR2 | A disabled card MUST NOT call `onPress` and MUST NOT show pressed. | Disabled contract. |
| FR3 | The pressed look MUST come from `usePressFeedback`, not card state. | Same as Button. |
| AV1 | A theme may change surface, border, radius and elevation, not the role. | Look only. |
| PR1 | The card adds two nodes and holds no state. | Cheap list tiles. |

| State | Carried by | Painted by |
|---|---|---|
| idle | `tcc-idle` | `base` |
| pressed | `tcc-pressed`, `:active` | `state:pressed` |
| disabled | `aria-disabled`, `tcc-disabled` | `state:disabled` |
| focus-visible | `:focus-visible` | focus ring tokens |

ORD1: disabled beats pressed.

## 5. Accessibility rules

| Id | Rule | Criterion |
|---|---|---|
| AR1 | A focusable `button` named by `label` with `aria-disabled`. | 4.1.2 |
| AR2 | A 2 px focus ring, 3:1 against the surface; the target is at least 24 px. | 2.4.7, 2.5.8 |

## 6. Anatomy, parts and theming

| Part | Mapping | Notes |
|---|---|---|
| `tcc` | target | The surface. |
| `tcc-content` | target | The content column. |

- **Attributes:** `role="button"`, `aria-label`, `aria-disabled`.
- **Variables:** none (the look reads role tokens only).
- **Theme keys:** `base`, `state:pressed`, `state:disabled`, `state:focus-visible`.
- **Tokens read:** `--surface-raised`, `--surface-hover`, `--surface-pressed`, `--border`, `--accent`, `--on-surface`, `--radius-lg`, `--space-*`, focus ring tokens.

## 7. Relationships

Hooks: `usePressFeedback`. Sibling of Card, Button. No overlay.

## 8. Verification map

| Rule | Test | States | Failure signal |
|---|---|---|---|
| FR1 to FR3, AR1 | `library_action_container` | static | wrong role or handler |
| PR1, AV1, AR2 | Evidence gap: no golden | all | n/a |

## 9. Current state

Implemented. Gap: nested interactive children are not rejected; the spec forbids them (no diagnostic).

## 10. Decisions and open questions

- **DEC1:** a `button` role, not a link; a navigating card is a Link wrapping its content.
