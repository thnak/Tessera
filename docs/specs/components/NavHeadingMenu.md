---
component: NavHeadingMenu
family: Navigation
tier: 6
status: current
implementation: complete, implemented-pending-verification (packages/tessera-ui/NavHeadingMenu.tsx, NavHeadingMenuItem.tsx, nav-heading-menu.css)
verified_by: []
---

# NavHeadingMenu

A heading-styled trigger that opens a panel of destinations, each with an optional icon, a label and a one-line description. The Menu pattern for places instead of actions.

## 1. Contract at a glance

| Aspect | Contract | Rules |
|---|---|---|
| Props | `NavHeadingMenu{heading, disabled, align}`, `NavHeadingMenuItem{label, description, icon, current, disabled, customLabel, onSelect}` | section 3 |
| Behavior | Owns its trigger and open state; non-modal overlay anchored below the trigger | FR1 to FR4 |
| Accessibility | Trigger `button`; `menu` of `menuitem`s with `aria-current` | AR1 to AR3 |
| Theming | `nav-heading-menu.css`, theme tokens only | section 6 |
| Compatibility | Part and prop names are API | AV1 |

## 2. Intent and ownership

A top navigation entry with several destinations under one heading ("Products": list of products with a line each). Its mechanics are those of Menu; it differs by drawing a description and an icon per row and by marking the current page.

- **Owns:** the trigger, the open state, the panel and the item row layout.
- **Does not own:** routing (the caller handles `onSelect`), overlay placement and dismissal (the host), the destinations list.

## 3. Public concepts

| Concept | Closed values or type | Default | Meaning | Invalid value |
|---|---|---|---|---|
| `heading` | string | required | Visible text and accessible name of the trigger and panel | n/a |
| `disabled` | bool | false | Blocks opening | n/a |
| `align` | `start`, `center`, `end` | `start` | Panel alignment on the trigger | Unknown token keeps `start` |
| item `label` | string | required | Accessible name; visible text unless `customLabel` | n/a |
| item `description` | string | empty | One line under the label | n/a |
| item `icon` | `<set>:<name>` | empty | Leading icon; empty draws none | Unknown name draws nothing |
| item `current` | bool | false | Marks the open page (`aria-current="page"`) | n/a |
| item `customLabel` | bool | false | Draw the Children slot instead of the label text | n/a |
| item `onSelect` | `() => void` | none | Called on click, Enter, Space | n/a |

## 4. Behavior rules

| Id | Rule | Reason |
|---|---|---|
| FR1 | The menu MUST be one `<Overlay layer="overlay" anchor={trigger}>` and start closed. | ADR-081 |
| FR2 | A click or ArrowDown on the trigger MUST open it; a second click MUST close it. | Menu pattern |
| FR3 | An activation MUST call `onSelect` once and close the menu; a disabled item MUST NOT call it and MUST leave the menu open. | Disabled contract |
| FR4 | With `customLabel` the item MUST draw its Children in place of the label text and keep `label` as the accessible name. | Caller-rendered label |
| FR5 | Up, Down, Home, End and typeahead MUST move among enabled items. | focusGroup vertical |

| State | Carried by | Painted by |
|---|---|---|
| open | `aria-expanded`, `tnhm-open` | accent heading |
| current | `aria-current="page"`, `tnhm-item-on` | accent label, weight |
| disabled | `aria-disabled`, `tnhm-item-disabled` | `--opacity-disabled` |
| focus-visible | `:focus-visible` | focus ring |


## 5. Accessibility rules

| Id | Rule | Criterion |
|---|---|---|
| AR1 | The trigger MUST be a `button` named by `heading` with `aria-expanded` and `aria-haspopup="menu"`. | 4.1.2 |
| AR2 | Each row MUST be a `menuitem` named by `label` with `aria-current` and `aria-disabled`. | 4.1.2 |
| AR3 | The description MUST be exposed through `aria-describedby`, never as the only name. | 1.3.1 |

Keyboard: Enter and Space or ArrowDown open; arrows rove; Enter and Space activate; Escape closes and returns focus to the trigger.

## 6. Anatomy, parts and theming

Parts are the catalogue anatomy ([navigation.md](../../design/component-catalogue/navigation.md)) mapped as in
[ADR-064](../../../decisions/ADR-064-astryx-style-component-system.md) item 4, written as the node classes the
stylesheet reaches (the library's convention today, see [Breadcrumb](Breadcrumb.md)).

| Part | Mapping | Notes |
|---|---|---|
| Menu | target | `tnhm`, `tnhm-trigger`, `tnhm-heading`, `tnhm-chevron`, `tnhm-panel` |
| Item | target | `tnhm-item`, `tnhm-item-on`/`-off` |
| Icon | delegatesTo | Icon component, wrapped by `tnhm-item-icon` |
| Text-rendered item label | target | `tnhm-item-label` |
| Caller-rendered item label | target | `tnhm-item-custom` (the Children slot) |
| Item description | target | `tnhm-item-description` |

- **Attributes:** `role="button"`, `role="menu"`, `role="menuitem"`, `aria-label`, `aria-expanded`, `aria-haspopup`, `aria-current`, `aria-disabled`, `aria-describedby`.
- **Tokens read:** surface-raised, surface-sunken, surface-hover, surface-pressed, border, on-surface, on-surface-muted, accent, focus-ring, space-*, control-height(-compact), control-padding-x-compact, radius-*, font tokens. border-strong, opacity-disabled, shadow-floating-*.

## 7. Relationships

Follows Menu ([Menu.md](Menu.md)); uses Icon and `<Overlay>`; hooks `useRef`, `useState`, `useId`. Meant to sit inside a [TopNav](TopNav.md).

## 8. Verification map

Evidence gap: no test yet; the integrator registers the headless expectations in `packages/tessera-ui/_registration/NavHeadingMenu.txt`, which cover: FR1 to FR5 and AR1 to AR3.

## 9. Current state

Implemented, pending verification. Gap: the Children slot inside an item is conditional (one copy); if the compiler rejects a slot in a conditional branch, `customLabel` must become a second item component. No submenu, so issue #1890's menu-aim scope does not apply to this single click/focus-owned panel level; a future mega-menu variant with submenu levels calls `useMenuAim` once per list/panel pair (`docs/specs/use-menu-aim-v1.md` section 6).

## 10. Decisions and open questions

- DEC1: `menu`/`menuitem` roles (not `link`) so the engine turns Enter and Space into a click and typeahead works; the current page is `aria-current`.
