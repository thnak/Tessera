---
component: MobileNav
family: Navigation
tier: 6
status: current
implementation: complete, implemented-pending-verification (packages/tessera-ui/MobileNav.tsx, mobile-nav.css)
verified_by: [library_behaviour_overlay_nav]
---

# MobileNav

A hamburger toggle that opens a navigation drawer from the start edge of the window, in the modal layer, holding a header (title, close button) and the destinations.

## 1. Contract at a glance

| Aspect | Contract | Rules |
|---|---|---|
| Props | `label`, `toggleLabel`, `closeLabel`, `title`, `open`, `controlled`, `onToggle`, Children content | section 3 |
| Behavior | Owns its toggle; one `<Overlay layer="modal">` with a window anchor on the start side | FR1 to FR5 |
| Dismissal | Escape, a press on the scrim, the close button and an activation inside the content close it | FR3, FR4 |
| Accessibility | Toggle `button` with `aria-expanded`; `dialog` drawer; `navigation` content | AR1 to AR3 |
| Theming | `mobile-nav.css`, theme tokens only | section 6 |
| Compatibility | Part and prop names are API | AV1 |

## 2. Intent and ownership

The phone-width form of a Sidebar or TopNav: the destinations sit behind one button and open as a drawer over the page. It is the Dialog pattern placed on the start edge.

- **Owns:** the toggle, the open state when uncontrolled, the drawer box, its header and the close-on-activation rule.
- **Does not own:** the scrim, inert background, focus trap and focus restore (the OverlayHost), the selected destination and the destination items (the caller; `SidebarItem` and `NavIcon` fit), the choice between a drawer and a persistent bar (the page, `useMediaQuery`).

## 3. Public concepts

| Concept | Closed values or type | Default | Meaning | Invalid value |
|---|---|---|---|---|
| `label` | string | required | Accessible name of the drawer | n/a |
| `toggleLabel` | string | `Open menu` | Accessible name of the toggle button | n/a |
| `closeLabel` | string | `Close menu` | Accessible name of the close button | n/a |
| `title` | string | empty | Heading of the drawer; empty hides it | n/a |
| `open`, `controlled` | bool | false, false | Caller-owned state; `open` ignored unless `controlled` | n/a |
| `onToggle` | `() => void` | none | Request to flip; also on host dismissal and activation | n/a |
| Children | the destinations |  | Content of the drawer | n/a |

## 4. Behavior rules

| Id | Rule | Reason |
|---|---|---|
| FR1 | A MobileNav MUST be one `<Overlay layer="modal" side="start">` with no anchor (a window anchor) over its own subtree. | ADR-081; the library owns the toggle |
| FR2 | Uncontrolled it MUST start closed and flip on toggle click, Enter and Space. | Disclosure pattern |
| FR3 | Escape, a press on the scrim and the close button MUST close it and call `onToggle` once. | Overlay dismissal |
| FR4 | An activation inside the content MUST close it (the content's own `onClick`, reached by bubbling); a disabled destination MUST NOT, because it stops its click. | A slot child cannot read its parent |
| FR5 | Controlled it MUST show `open` and only call `onToggle`. | Caller owns state |
| FR6 | A closed MobileNav MUST cost no layer node. | Detached owned subtree |

| State | Carried by | Painted by |
|---|---|---|
| open | `aria-expanded`, `tmnav-open` | accent toggle |
| closed | `tmnav-closed` | rest |
| focus-visible | `:focus-visible` on toggle and close | focus ring |


## 5. Accessibility rules

| Id | Rule | Criterion |
|---|---|---|
| AR1 | The toggle MUST be a focusable `button` named by `toggleLabel` with `aria-expanded` and `aria-haspopup="dialog"`. | 4.1.2 |
| AR2 | The drawer MUST be a `dialog` named by `label`, trap focus while open and restore it to the toggle on close. | 2.4.3, 2.1.2 |
| AR3 | The content MUST be a `navigation` landmark; the close button MUST be a named `button`. | 1.3.1, 2.4.1 |

Keyboard: Enter and Space toggle; Tab cycles inside the drawer; Escape closes.

## 6. Anatomy, parts and theming

Parts are the catalogue anatomy ([navigation.md](../../design/component-catalogue/navigation.md)) mapped as in
[ADR-064](../../../decisions/ADR-064-astryx-style-component-system.md) item 4, written as the node classes the
stylesheet reaches (the library's convention today, see [Breadcrumb](Breadcrumb.md)).

| Part | Mapping | Notes |
|---|---|---|
| Navigation overlay | target | `tmnav` (host), `tmnav-open`/`tmnav-closed` |
| Toggle button | target | `tmnav-toggle` |
| Drawer | target | `tmnav-drawer` |
| Header | target | `tmnav-header`, `tmnav-title` |
| Content | target | `tmnav-content` |
| Close button | target | `tmnav-close` |
| Icons | delegatesTo | Icon component |
| Scrim | none | intentional: owned by the OverlayHost |

- **Attributes:** `role="button"`, `role="dialog"`, `role="navigation"`, `role="heading"`, `aria-label`, `aria-expanded`, `aria-haspopup`, `aria-level`.
- **Tokens read:** surface-raised, surface-sunken, surface-hover, surface-pressed, border, on-surface, on-surface-muted, accent, focus-ring, space-*, control-height(-compact), control-padding-x-compact, radius-*, font tokens. shadow-floating-*, font-size-title.

## 7. Relationships

Uses Icon and `<Overlay>` (ADR-081, [overlay-lowering.md](../../design/overlay-lowering.md)); sibling of Dialog and Popover. Hook: `useState`.

## 8. Verification map

`library_behaviour_overlay_nav` (`tests/unit/library_behaviour/overlay_nav_tests.cpp`) drives the shipped TSX through the real input router: role, name, state, pointer, keyboard, focus order and disabled state.

## 9. Current state

Implemented and shown on the gallery Navigation page (goldens `navigation_light` and `navigation_dark`), with a runtime check in `gallery_catalogue_runtime` (`navigation_drawer` shows it open). The drawer is a window-anchored modal overlay, so `OverlayHost::place()` keeps it inside the safe viewport (issue #301). Gaps: no swipe-to-close gesture (needs a drag gesture seam). A click on anything in the content closes the drawer, a group caption or padding included, because the handler cannot tell what was clicked; a disabled `Button` inside the drawer closes it too (`Button` is in the compiled-component registry, and its click still bubbles).

## 10. Decisions and open questions

- DEC1: the content is a `navigation` landmark nested in the `dialog`, so a screen reader announces both.
- DEC2: no auto-switch to a persistent bar; the page decides with `useMediaQuery`.
