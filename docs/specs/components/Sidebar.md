---
component: Sidebar
family: Navigation
tier: 3
status: current
implementation: complete, implemented-pending-verification (packages/tessera-ui/Sidebar.tsx, SidebarItem.tsx, SidebarGroup.tsx, sidebar.css)
verified_by: []
---

# Sidebar

A vertical navigation landmark of destinations, with an icon-only collapsed rail variant (NavigationRail).

## 1. Contract at a glance

| Aspect | Contract | Rules |
|---|---|---|
| Props | `Sidebar{label, collapsed}`, `SidebarItem{label, icon, onSelect, selected, disabled}`, `SidebarGroup{label}` | FR1 |
| Behavior | Controlled, no internal state; callbacks never run when disabled | FR2 |
| Accessibility | `navigation` landmark, items with `aria-current` | AR1 |
| Themeability | Theme tokens only, `sidebar.css` | FR3 |
| Compatibility | Part names and prop names are API | FR3 |

## 2. Intent and ownership

- **Owns:** the column layout, expanded and collapsed widths, item selected and disabled looks.
- **Does not own:** which item is selected and the collapsed flag (the caller); routing.

## 3. Public concepts

| Concept | Closed values or type | Default | Meaning | Invalid value |
|---|---|---|---|---|
| `label` | string | required | Landmark name; item and group name | none |
| `collapsed` | bool | false | Icon rail: labels hidden by CSS | none |
| `icon` (item) | string `<set>:<name>` | required | Icon shown in both variants | unknown name draws nothing |
| `selected` (item) | bool | false | Marks the current destination (`aria-current="page"`) | none |
| `onSelect` (item) | () => void | required | Called on click, Space, Enter | none |
| `disabled` (item) | bool | false | Blocks `onSelect` | none |

## 4. Behavior rules

| Id | Rule | Reason |
|---|---|---|
| FR1 | SidebarItem MUST call `onSelect` on click and keyboard activation unless disabled | Controlled |
| FR2 | A disabled SidebarItem MUST NOT call `onSelect` | Disabled contract |
| FR3 | collapsed MUST hide visible labels but keep the accessible name | Rail variant |

| State | Carried by | Painted by |
|---|---|---|
| selected | `aria-current="page"`, `tsbi-on` | sidebar.css |
| disabled | `aria-disabled`, `tsbi-disabled` | `--opacity-disabled` |
| collapsed | `tsb-collapsed` | width 56px, labels hidden |
| focus-visible | `:focus-visible` | focus ring |

## 5. Accessibility rules

| Id | Rule | Criterion |
|---|---|---|
| AR1 | Sidebar MUST expose role `navigation` named by `label` | 1.3.1, 2.4.1 |
| AR2 | SidebarItem MUST be a focusable `button` named by `label` with `aria-current` and `aria-disabled` | 4.1.2 |
| AR3 | SidebarGroup MUST expose role `group` named by `label` | 1.3.1 |
| AR4 | In the rail, the icon-only item MUST still be named | 1.1.1 |

Keyboard: Tab through items in order; Enter and Space select; no roving group (a nav list is not a composite).

## 6. Anatomy, parts and theming

| Part | Mapping | Notes |
|---|---|---|
| `tsb` | target | Root column (`tsb-expanded` / `tsb-collapsed`) |
| `tsbg`, `tsbg-caption` | target | Group and caption |
| `tsbi`, `tsbi-label` | target | Item and its text |
| Icon | delegatesTo | Icon component |

- **Attributes:** `role="navigation"`, `role="group"`, `role="button"`, `aria-label`, `aria-current`, `aria-disabled`.
- **Tokens read:** surface-raised, surface-sunken, surface-pressed, border, on-surface, on-surface-muted, accent, focus-ring, space-*, control-height, font tokens.

## 7. Relationships

Uses Icon. Collapsing relies on the descendant selector `.tsb-collapsed .tsbi-label`.

## 8. Verification map

Evidence gap: no test yet; the integrator registers the headless expectations in
`packages/tessera-ui/_registration/Sidebar.txt`.

## 9. Current state

Implemented, pending verification (not yet built or run). No tooltips on the rail, no item badge, no nested items (see issues, none filed).

## 10. Decisions and open questions

- DEC1: items are `button` with `aria-current` (not `link`) so Space also activates; navigation target is the caller's.
- DEC2: `icon` required so the rail never renders an empty item.
