# Accordion

```text
---
component: Accordion (and AccordionItem)
family: Container
tier: 3
status: implemented-pending-verification
implementation: complete, packages/tessera-ui/Accordion.tsx, AccordionItem.tsx, accordion.css
verified_by: [accordion_headless (pending registration)]
---
```

## 1. Contract at a glance

| Aspect | Contract | Rules |
|---|---|---|
| Props | Accordion: `label`, `variant`; AccordionItem: `title`, `defaultOpen`, `open`, `controlled`, `disabled`, `level`, `onToggle` | FR1-FR5 |
| Behavior | Each item opens and closes; multiple open by default; single open by caller recipe | FR2-FR4 |
| Accessibility | group, heading, button with aria-expanded, region | AR1-AR4 |
| Themeability | `accordion.css`, theme tokens only | FR6 |
| Compatibility | Part names and prop names are API | FR6 |

## 2. Intent and ownership

A stack of collapsible items for FAQs, settings groups and filters. It is the styled, grouped sibling of
`Details`.

- **Owns:** each item's open state (uncontrolled) and the item look.
- **Does not own:** exclusivity across items. V1 has no context and a component cannot forward its
  children into another component's slot, so the caller keeps the open index (recipe in section 4).

## 3. Public concepts

| Concept | Closed values or type | Default | Meaning | Invalid value |
|---|---|---|---|---|
| Accordion `label` | string | required | Group name | n/a |
| Accordion `variant` | `bordered`, `flush` | `bordered` | Outer frame or none | Unknown class, no frame |
| Children | AccordionItems | | Items | n/a |
| `title` | string | required | Button and region name | n/a |
| `defaultOpen` | bool | false | Initial state when uncontrolled | n/a |
| `open`, `controlled` | bool | false, false | Caller-owned state | `open` ignored unless `controlled` |
| `disabled` | bool | false | No toggling, no callback | n/a |
| `level` | int | 3 | Heading level | n/a |
| `onToggle` | `() => void` | none | Request to flip | n/a |

## 4. Behavior rules

| Id | Rule | Reason |
|---|---|---|
| FR1 | Accordion MUST render a `group` named by `label` and add no tab stop. | Items are the stops |
| FR2 | An uncontrolled item MUST start at `defaultOpen` and flip on click, Enter and Space. | Disclosure pattern |
| FR3 | A controlled item MUST show `open` and only call `onToggle`. | Caller owns state |
| FR4 | Single open: the caller holds `useState<int>` and passes `controlled`, `open={index === n}`, `onToggle={() => setIndex(index === n ? 0 : n)}`. | No context in V1 |
| FR5 | A disabled item MUST NOT flip and MUST NOT call `onToggle`. | Disabled contract |
| FR6 | A closed panel MUST be `display: none`. | Leaves layout and a11y tree |

| State | Carried by | Painted by |
|---|---|---|
| open | `aria-expanded`, `tacc-item-open` | accent title, "-" glyph |
| closed | `tacc-item-closed` | "+" glyph |
| disabled | `aria-disabled`, `tacc-item-disabled` | muted title |
| focus-visible | engine | focus ring on trigger |

ORD1: disabled wins over a click in both modes.

## 5. Accessibility rules

| Id | Rule | Criterion |
|---|---|---|
| AR1 | The trigger MUST be a focusable `button` named by `title` with `aria-expanded` "true" or "false". | WCAG 4.1.2 |
| AR2 | The trigger MUST sit inside a `heading` of `level`. | 1.3.1 |
| AR3 | The panel MUST be a `region` named by `title`. | 1.3.1 |
| AR4 | Enter and Space MUST toggle; focus ring MUST show on focus-visible. | 2.1.1, 2.4.7 |

## 6. Anatomy, parts and theming

| Part | Mapping | Notes |
|---|---|---|
| `tacc`, `tacc-bordered`, `tacc-flush` | target | group |
| `tacc-item`, `-open`, `-closed`, `-disabled`, `-enabled` | target | item |
| `tacc-header` | target | heading wrapper |
| `tacc-trigger` | target | button row |
| `tacc-title`, `tacc-chevron` | target | texts |
| `tacc-panel` | target | body |

- **Attributes:** `aria-expanded`, `aria-disabled`, `aria-level`.
- **Variables:** none.
- **Tokens read:** surface, surface-raised, border, border-width, radius-lg, accent, on-surface, on-surface-muted, focus-ring, space-2/3, control-height, font tokens.

## 7. Relationships

Composes `View`/`Text` only; hooks: `useState`. Sibling of `Details`.

## 8. Verification map

| Rule | Test | States | Failure signal |
|---|---|---|---|
| FR1-FR6, AR1-AR4 | Evidence gap: headless test pending registration | open, closed, disabled | role or state mismatch |

## 9. Current state

Implemented, pending verification. Gap: no data-driven form (V1 has no array indexing for per-item bodies).

## 10. Decisions and open questions

- DEC1: multiple open is the zero-config mode; single open is a caller recipe because of no context.
- Open: should the engine add a sibling-group context or a record-array `items` form?
