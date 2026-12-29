---
component: Sidebar
family: Navigation
tier: 3
status: current
implementation: complete (packages/tessera-ui/Sidebar.tsx, SidebarItem.tsx, SidebarGroup.tsx, sidebar.css)
verified_by: [gallery_wavea_runtime, library_sidebar_layout, library_controls_style, library_behaviour_navigation]
---

# Sidebar

A vertical navigation landmark of destinations, with an icon-only collapsed rail variant (NavigationRail).

## 1. Contract at a glance

| Aspect | Contract | Rules |
|---|---|---|
| Props | `Sidebar{label, collapsed}`, `SidebarItem{label, icon, count, level, onSelect, selected, disabled}`, `SidebarGroup{label}` | FR1 |
| Behavior | Controlled, no internal state; callbacks never run when disabled | FR2 |
| Accessibility | `navigation` landmark, items with `aria-current` | AR1 |
| Themeability | Theme tokens only, `sidebar.css` | FR3 |
| Compatibility | Part names and prop names are API | FR3 |

## 2. Intent and ownership

- **Owns:** the column layout, expanded and collapsed widths, item selected and disabled looks, the
  place of the count and the indent of a level.
- **Does not own:** which item is selected and the collapsed flag (the caller); routing; the text of the
  count; opening and closing a nested branch (use [Tree](Tree.md)).

## 3. Public concepts

| Concept | Closed values or type | Default | Meaning | Invalid value |
|---|---|---|---|---|
| `label` | string | required | Landmark name; item and group name | none |
| `collapsed` | bool | false | Icon rail: labels hidden by CSS | none |
| `icon` (item) | string `<set>:<name>` | none | Icon shown in both variants; without one the rail shows the cut label | unknown name draws nothing |
| `count` (item) | string | none | Short text at the trailing edge ("0", "12", "99+") and the item's description | none |
| `level` (item) | int 0 to 3 | 0 | Indent of a nested item: its content starts at 8, 20, 32 or 48px | clamped to 0..3 |
| `selected` (item) | bool | false | Marks the current destination (`aria-current="page"`) | none |
| `onSelect` (item) | () => void | required | Called on click, Space, Enter | none |
| `disabled` (item) | bool | false | Blocks `onSelect` | none |

## 4. Behavior rules

| Id | Rule | Reason |
|---|---|---|
| FR1 | SidebarItem MUST call `onSelect` on click and keyboard activation unless disabled | Controlled |
| FR2 | A disabled SidebarItem MUST NOT call `onSelect`, and its click MUST NOT reach an ancestor | Disabled contract; a drawer closes on a bubbled click |
| FR3 | collapsed MUST hide the labels and counts of items with an icon, drop the indent and keep the accessible name | Rail variant |
| FR4 | An item without an `icon` MUST draw no icon box, and MUST keep its label in the rail, cut to the item's width | No blank rail item |
| FR5 | A non-empty `count` MUST be drawn at the trailing edge, "0" included; an empty one MUST draw nothing | A zero is information |
| FR6 | `level` MUST indent the icon and the label by one step per level and keep the full row width as the target | Hierarchy, target size |
| FR7 | An item that uses none of `count` and `level` MUST look as it did before they existed | Compatibility |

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
| AR5 | A `count` MUST be the item's description (`aria-describedby`), not part of its name | 4.1.2 |

A `level` is visual only: a `button` has no level in ARIA. A label that needs its parent to make sense
should say so; use [Tree](Tree.md) for a real hierarchy.

Keyboard: Tab through items in order; Enter and Space select; no roving group (a nav list is not a composite).

## 6. Anatomy, parts and theming

| Part | Mapping | Notes |
|---|---|---|
| `tsb` | target | Root column (`tsb-expanded` / `tsb-collapsed`) |
| `tsbg`, `tsbg-caption` | target | Group and caption |
| `tsbi`, `tsbi-label` | target | Item (`tsbi-on`/`-off`, `tsbi-with-icon`/`-bare`) and its text |
| `tsbi-count` | target | The count |
| `tsbi-level-1` to `-3` | target | Indented item (`tsbi-level-0` has no rule) |
| Icon | delegatesTo | Icon component |

- **Attributes:** `role="navigation"`, `role="group"`, `role="button"`, `aria-label`, `aria-describedby`, `aria-current`, `aria-disabled`.
- **Tokens read:** surface-raised, surface-sunken, surface-pressed, border, on-surface, on-surface-muted, accent, focus-ring, space-*, control-height, font tokens.

## 7. Relationships

Uses Icon and `useId` (the count's id). Collapsing relies on the descendant selectors `.tsb-collapsed .tsbi-label` and
`.tsb-collapsed .tsbi-count`. `samples/notes` (`ui/NotesNav.tsx`) builds its notebook and tag lists on it.

## 8. Verification map

`library_behaviour_navigation` (`tests/unit/library_behaviour/navigation_tests.cpp`) drives the shipped TSX through the real input router: role, name, state, pointer, keyboard, focus order and disabled state.

| Rule | Evidence |
|---|---|
| FR4 to FR6, AR2, AR5 | `gallery_wavea_runtime`: icon, count, level class, name and description of the page's items |
| FR3, FR4, FR6, FR7 | `library_sidebar_layout`: indents, trailing count and the collapsed rail with the real sheet and theme |
| FR3 | `library_controls_style`: the sheet's parts and tokens |
| Look | Golden `gallery/wavea_light` (expanded) |
| FR1, AR1, AR3 | The `samples/notes` tests (`notes_app_tests`, `notes_screens_tests`) through the real input router |

Evidence gap: no pixel golden of the rail.

## 9. Current state

Implemented. No tooltips on the rail and no collapsible nested branch (see issues, none filed).

## 10. Decisions and open questions

- DEC1: items are `button` with `aria-current` (not `link`) so Space also activates; navigation target is the caller's.
- DEC2: `icon` is optional. It was required so the rail never renders an empty item; the rail now shows
  the cut label of an item that has none, so a text-only list (notebooks, tags) needs no filler icon.
- DEC3: `count` is text, not a number: the caller formats it ("99+", a localized number), and "no count"
  is the empty string instead of a reserved number.
