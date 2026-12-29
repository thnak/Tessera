---
component: BottomNavigation
family: Navigation
tier: 3
status: current
implementation: complete, implemented-pending-verification (packages/tessera-ui/BottomNavigation.tsx, BottomNavigationItem.tsx, bottom-navigation.css)
verified_by: [library_behaviour_navigation]
---

# BottomNavigation

A bottom primary navigation bar of 3 to 5 destinations (icon over label), kept out of system bars through the SafeArea class tokens.

## 1. Contract at a glance

| Aspect | Contract | Rules |
|---|---|---|
| Props | `BottomNavigation{label}`, `BottomNavigationItem{label, icon, onSelect, selected, disabled}` | FR1 |
| Behavior | Controlled, no internal state; callbacks never run when disabled | FR2 |
| Accessibility | `navigation` landmark, items with `aria-current` | AR1 |
| Themeability | Theme tokens only, `bottom-navigation.css` | FR3 |
| Compatibility | Part names and prop names are API | FR3 |

## 2. Intent and ownership

- **Owns:** the equal-width row, item looks, the safe-area class tokens on the bar.
- **Does not own:** the selected item (the caller), insets values (the host, safe-area-v1), item count (3 to 5 is guidance, not enforced).

## 3. Public concepts

| Concept | Closed values or type | Default | Meaning | Invalid value |
|---|---|---|---|---|
| `label` | string | required | Landmark name | none |
| `label` (item) | string | required | Visible text and accessible name | none |
| `icon` (item) | string `<set>:<name>` | required | Icon above the label | unknown name draws nothing |
| `selected` (item) | bool | false | Current destination | none |
| `onSelect` (item) | () => void | required | Called on click, Space, Enter | none |
| `disabled` (item) | bool | false | Blocks `onSelect` | none |

## 4. Behavior rules

| Id | Rule | Reason |
|---|---|---|
| FR1 | Items MUST share the bar width equally | Layout |
| FR2 | The bar MUST carry `tsafe safe-edges-bottom+left+right` so the host adds insets as padding | Safe area |
| FR3 | A disabled item MUST NOT call `onSelect`, and its click MUST NOT reach an ancestor | Disabled contract; a drawer closes on a bubbled click |

| State | Carried by | Painted by |
|---|---|---|
| selected | `aria-current="page"`, `tbni-on` | accent color |
| disabled | `aria-disabled`, `tbni-disabled` | `--opacity-disabled` |
| focus-visible | `:focus-visible` | focus ring |

## 5. Accessibility rules

| Id | Rule | Criterion |
|---|---|---|
| AR1 | The bar MUST expose role `navigation` named by `label` | 1.3.1, 2.4.1 |
| AR2 | Each item MUST be a focusable `button` named by `label` with `aria-current` and `aria-disabled` | 4.1.2 |
| AR3 | Items MUST be at least the control height tall | 2.5.8 |

Keyboard: Tab through items in order; Enter and Space select.

## 6. Anatomy, parts and theming

| Part | Mapping | Notes |
|---|---|---|
| `tbnav` | target | Bar |
| `tbni`, `tbni-label` | target | Item and its text |
| Icon | delegatesTo | Icon component |

- **Attributes:** `role="navigation"`, `role="button"`, `aria-label`, `aria-current`, `aria-disabled`, class tokens `safe-*`.
- **Tokens read:** surface-raised, surface-sunken, surface-pressed, border, on-surface, on-surface-muted, accent, focus-ring, space-*, control-height, font tokens.

## 7. Relationships

Uses Icon; follows the SafeArea pattern (SafeArea.tsx) by class tokens, not by composition.

## 8. Verification map

`library_behaviour_navigation` (`tests/unit/library_behaviour/navigation_tests.cpp`) drives the shipped TSX through the real input router: role, name, state, pointer, keyboard, focus order and disabled state.

## 9. Current state

Implemented. No badge, no label-hiding variant, no item-count check.

## 10. Decisions and open questions

- DEC1: restates SafeArea tokens because a component cannot forward children into another component slot.
