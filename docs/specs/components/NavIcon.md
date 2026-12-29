---
component: NavIcon
family: Navigation
tier: 3
status: current
implementation: complete, implemented-pending-verification (packages/tessera-ui/NavIcon.tsx, nav-icon.css)
verified_by: [library_behaviour_navigation]
---

# NavIcon

An icon-only navigation destination in a square container, the compact form of a SidebarItem.

## 1. Contract at a glance

| Aspect | Contract | Rules |
|---|---|---|
| Props | `label`, `icon`, `onSelect`, `selected`, `disabled` | section 3 |
| Behavior | Controlled, no internal state; callbacks never run when disabled | FR1, FR2 |
| Accessibility | `button` named by `label`, `aria-current` | AR1, AR2 |
| Theming | `nav-icon.css`, theme tokens only | section 6 |
| Compatibility | Part and prop names are API | AV1 |

## 2. Intent and ownership

A destination in a rail or top bar where text does not fit. The label is required so an icon-only control is never nameless.

- **Owns:** the square box, the selected look and the activation.
- **Does not own:** the selected destination (the caller), a tooltip showing the label (compose with Tooltip).

## 3. Public concepts

| Concept | Closed values or type | Default | Meaning | Invalid value |
|---|---|---|---|---|
| `label` | string | required | Accessible name | n/a |
| `icon` | `<set>:<name>` | required | The glyph | Unknown name draws nothing |
| `selected` | bool | false | Current destination | n/a |
| `disabled` | bool | false | Blocks `onSelect` | n/a |
| `onSelect` | `() => void` | required | Called on click, Space, Enter | n/a |

## 4. Behavior rules

| Id | Rule | Reason |
|---|---|---|
| FR1 | A click, Enter or Space MUST call `onSelect` once. | Activation |
| FR2 | A disabled NavIcon MUST NOT call `onSelect`, and its click MUST NOT reach an ancestor. | Disabled contract; a drawer closes on a bubbled click |
| FR3 | The box MUST be at least the control height square. | Target size |

| State | Carried by | Painted by |
|---|---|---|
| selected | `aria-current="page"`, `tnic-on` | sunken fill, accent glyph |
| disabled | `aria-disabled`, `tnic-disabled` | `--opacity-disabled` |
| focus-visible | `:focus-visible` | focus ring |


## 5. Accessibility rules

| Id | Rule | Criterion |
|---|---|---|
| AR1 | The control MUST be a focusable `button` named by `label` with `aria-current` and `aria-disabled`. | 4.1.2 |
| AR2 | The glyph MUST be decorative (`aria-hidden`). | 1.1.1 |
| AR3 | The box MUST be at least 24 by 24 logical px. | 2.5.8 |

Keyboard: Tab stop in order; Enter and Space select.

## 6. Anatomy, parts and theming

Parts are the catalogue anatomy ([navigation.md](../../design/component-catalogue/navigation.md)) mapped as in
[ADR-064](../../../decisions/ADR-064-astryx-style-component-system.md) item 4, written as the node classes the
stylesheet reaches (the library's convention today, see [Breadcrumb](Breadcrumb.md)).

| Part | Mapping | Notes |
|---|---|---|
| Container | target | `tnic`, `tnic-on`/`-off` |
| Icon | delegatesTo | Icon component, wrapped by `tnic-icon` |

- **Attributes:** `role="button"`, `aria-label`, `aria-current`, `aria-disabled`.
- **Tokens read:** surface-raised, surface-sunken, surface-hover, surface-pressed, border, on-surface, on-surface-muted, accent, focus-ring, space-*, control-height(-compact), control-padding-x-compact, radius-*, font tokens.

## 7. Relationships

Uses Icon; a sibling of SidebarItem and TopNavItem. No hooks.

## 8. Verification map

`library_behaviour_navigation` (`tests/unit/library_behaviour/navigation_tests.cpp`) drives the shipped TSX through the real input router: role, name, state, pointer, keyboard, focus order and disabled state.

## 9. Current state

Implemented. No badge slot.

## 10. Decisions and open questions

- DEC1: one icon size (`md`); a smaller one is a later variant.
