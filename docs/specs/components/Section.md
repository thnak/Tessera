# Section

```text
---
component: Section
family: Layout
tier: 6
status: implemented-pending-verification
implementation: complete, packages/tessera-ui/Section.tsx, section.css
verified_by: [section_headless (pending registration)]
---
```

## 1. Contract at a glance

| Aspect | Contract | Rules |
|---|---|---|
| Props | `title`, `description`, `level`, `variant`, `actionLabel`, `onAction`, children | FR1-FR4 |
| Behavior | Stateless titled wrapper | FR1 |
| Accessibility | region named by title, heading inside | AR1-AR2 |
| Themeability | `section.css`, tokens only | FR5 |

## 2. Intent and ownership

Groups related content under a heading with optional description and one header action.

- **Owns:** header layout and heading semantics.
- **Does not own:** content layout (the caller), the action's effect (`onAction`).

## 3. Public concepts

| Concept | Closed values or type | Default | Meaning | Invalid value |
|---|---|---|---|---|
| `title` | string | required | Heading text and region name | n/a |
| `description` | string | "" | Muted line under the title; hidden when empty | n/a |
| `level` | int | 2 | Heading level | n/a |
| `variant` | `plain`, `divided` | `plain` | Rule under the header | Unknown class, plain look |
| `actionLabel` | string | "" | Ghost button label; button hidden when empty | n/a |
| `onAction` | `() => void` | none | Button press | n/a |
| Children | any | | Content | n/a |

## 4. Behavior rules

| Id | Rule | Reason |
|---|---|---|
| FR1 | Section MUST hold no state. | Layout |
| FR2 | The description MUST render only when non-empty. | No empty line |
| FR3 | The action button MUST render only when `actionLabel` is non-empty. | Optional |
| FR4 | A press on the action MUST call `onAction` once. | Button contract |
| FR5 | The look MUST use theme tokens only. | Theming |

## 5. Accessibility rules

| Id | Rule | Criterion |
|---|---|---|
| AR1 | Root MUST be a `region` named by `title`. | 1.3.1 |
| AR2 | Title MUST be a `heading` with `aria-level` = `level`. | 1.3.1 |

## 6. Anatomy, parts and theming

| Part | Mapping | Notes |
|---|---|---|
| `tsec`, `tsec-plain`, `tsec-divided` | target | root |
| `tsec-header`, `tsec-text` | target | header row, text column |
| `tsec-title`, `tsec-description` | target | texts |
| `tsec-action` | delegatesTo Button | action wrapper |
| `tsec-content` | target | content column |

- **Tokens read:** space-2/3/4, border, border-width, on-surface, on-surface-muted, font tokens.

## 7. Relationships

Composes `Button` (ghost, sm), `View`, `Text`.

## 8. Verification map

| Rule | Test | States | Failure signal |
|---|---|---|---|
| FR1-FR5, AR1-AR2 | Evidence gap: headless test pending registration | with/without description and action | missing role or name |

## 9. Current state

Implemented, pending verification. Gap: actions are a button, not a free slot (one Children slot per component in V1).

## 10. Decisions and open questions

- DEC1: `actionLabel`/`onAction` instead of an actions slot, because a second slot is not expressible.
