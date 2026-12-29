---
component: TabBarMoreList
family: Navigation
tier: 3
status: current
implementation: complete, implemented-pending-verification (packages/tessera-ui/TabBarMoreList.tsx, TabBarMoreItem.tsx, tab-bar-more-list.css)
verified_by: [library_behaviour_navigation]
---

# TabBarMoreList

The list behind a tab bar's "More" destination: a titled column of rows (icon, label, chevron) for the destinations that do not fit in the bar. Lab-package component; its anatomy is defined here.

## 1. Contract at a glance

| Aspect | Contract | Rules |
|---|---|---|
| Props | `TabBarMoreList{label, title}`, `TabBarMoreItem{label, icon, selected, disabled, onSelect}` | section 3 |
| Behavior | Controlled, no internal state | FR1, FR2 |
| Accessibility | `navigation` landmark; `button` rows | AR1, AR2 |
| Theming | `tab-bar-more-list.css`, theme tokens only | section 6 |
| Compatibility | Part and prop names are API | AV1 |

## 2. Intent and ownership

When a BottomNavigation or Tabs bar has more destinations than fit, the last bar item opens this list.

- **Owns:** the title, the row layout, the selected row look.
- **Does not own:** which destinations overflow (the caller), the "More" bar item itself (a normal BottomNavigationItem), the selected destination.

## 3. Public concepts

| Concept | Closed values or type | Default | Meaning | Invalid value |
|---|---|---|---|---|
| `label` | string | required | Landmark name | n/a |
| `title` | string | `More` | Visible heading; empty hides it | n/a |
| row `label`, `icon`, `selected`, `disabled`, `onSelect` | string, icon, bool, bool, `() => void` | required, required, false, false, required | Destination | n/a |

## 4. Behavior rules

| Id | Rule | Reason |
|---|---|---|
| FR1 | A row activation MUST call `onSelect` once; a disabled row MUST NOT, and its click MUST NOT reach an ancestor. | Disabled contract |
| FR2 | The selected row MUST report `aria-current="page"`. | State |

| State | Carried by | Painted by |
|---|---|---|
| selected | `aria-current="page"`, `ttbmi-on` | sunken fill, accent glyph |
| disabled | `aria-disabled`, `ttbmi-disabled` | `--opacity-disabled` |
| focus-visible | `:focus-visible` | focus ring |


## 5. Accessibility rules

| Id | Rule | Criterion |
|---|---|---|
| AR1 | The root MUST be a `navigation` landmark named by `label`; a non-empty title MUST be a level 2 heading. | 1.3.1, 2.4.1 |
| AR2 | Each row MUST be a focusable `button` named by `label` with `aria-current`; the chevron MUST be `aria-hidden`. | 4.1.2 |

Keyboard: Tab through rows; Enter and Space select.

## 6. Anatomy, parts and theming

Parts are the catalogue anatomy ([navigation.md](../../design/component-catalogue/navigation.md)) mapped as in
[ADR-064](../../../decisions/ADR-064-astryx-style-component-system.md) item 4, written as the node classes the
stylesheet reaches (the library's convention today, see [Breadcrumb](Breadcrumb.md)).

| Part | Mapping | Notes |
|---|---|---|
| Root | target | `ttbm` |
| Title | target | `ttbm-title` |
| List | target | `ttbm-list` |
| Row | target | `ttbmi`, `ttbmi-icon`, `ttbmi-label`, `ttbmi-chevron` |

- **Attributes:** `role="navigation"`, `role="heading"`, `role="button"`, `aria-label`, `aria-level`, `aria-current`, `aria-disabled`.
- **Tokens read:** surface-raised, surface-sunken, surface-hover, surface-pressed, border, on-surface, on-surface-muted, accent, focus-ring, space-*, control-height(-compact), control-padding-x-compact, radius-*, font tokens. font-weight-semibold, opacity-disabled.

## 7. Relationships

Uses Icon; companion of BottomNavigation and Tabs. No hooks.

## 8. Verification map

`library_behaviour_navigation` (`tests/unit/library_behaviour/navigation_tests.cpp`) drives the shipped TSX through the real input router: role, name, state, pointer, keyboard, focus order and disabled state.

## 9. Current state

Implemented. Gap: it does not compute the overflow; the caller splits the destinations (a Slot cannot be split, see TopNav section 9).

## 10. Decisions and open questions

- DEC1: a separate row component instead of reusing SidebarItem, because the full-width row with a chevron is a different look.
