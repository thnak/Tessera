---
component: Toolbar
family: Navigation
tier: 2
status: current
implementation: complete, implemented-pending-verification (packages/tessera-ui/Toolbar.tsx, ToolbarGroup.tsx, ToolbarSeparator.tsx, toolbar.css)
verified_by: [library_behaviour_navigation]
---

# Toolbar

A labelled horizontal row of action controls with optional named groups and separators (WAI-ARIA toolbar).

## 1. Contract at a glance

| Aspect | Contract | Rules |
|---|---|---|
| Props | `Toolbar{label}`, `ToolbarGroup{label}`, `ToolbarSeparator{}` | FR1 |
| Behavior | Controlled, no internal state; callbacks never run when disabled | FR2 |
| Accessibility | `toolbar` role, roving horizontal focus | AR1 |
| Themeability | Theme tokens only, `toolbar.css` | FR3 |
| Compatibility | Part names and prop names are API | FR3 |

## 2. Intent and ownership

- **Owns:** the row layout, the roving focus group, the group and separator chrome.
- **Does not own:** the controls inside (Button, IconButton, ToggleButton own their press behavior and state); overflow into a menu (not in V1).

## 3. Public concepts

| Concept | Closed values or type | Default | Meaning | Invalid value |
|---|---|---|---|---|
| `label` (Toolbar, ToolbarGroup) | string | required | Accessible name | empty name is an authoring error |
| `children` | Children | required | Controls, groups, separators | none |

## 4. Behavior rules

| Id | Rule | Reason |
|---|---|---|
| FR1 | Toolbar MUST render its children in one row in source order and mirror in RTL | Row layout |
| FR2 | A ToolbarGroup MUST not change the focus order of its controls | Groups are visual and semantic only |
| FR3 | Toolbar MUST NOT use color literals | Theming |

| State | Carried by | Painted by |
|---|---|---|
| rest | classes `ttb`, `ttb-group` | toolbar.css |

## 5. Accessibility rules

| Id | Rule | Criterion |
|---|---|---|
| AR1 | Toolbar MUST expose role `toolbar` named by `label`, as one Tab stop with Left, Right, Home, End roving (`focusGroup="horizontal"`) | WCAG 2.1.1, 4.1.2 |
| AR2 | ToolbarGroup MUST expose role `group` named by `label` | 1.3.1 |
| AR3 | ToolbarSeparator MUST be hidden from the accessibility tree and never focusable | 1.3.1 |

Keyboard: Tab enters and leaves the toolbar once; Left and Right move among enabled controls, Home and End jump to the ends.

## 6. Anatomy, parts and theming

| Part | Mapping | Notes |
|---|---|---|
| `ttb` | target | Row container |
| `ttb-group` | target | Group cluster |
| `ttb-sep` | target | Hairline between groups |

- **Attributes:** `role="toolbar"`, `role="group"`, `aria-label`, `focusGroup`.
- **Tokens read:** surface-raised, surface-sunken, surface-pressed, border, on-surface, on-surface-muted, accent, focus-ring, space-*, control-height, font tokens.

## 7. Relationships

Contains Button, IconButton, ToggleButton, Chip or any focusable control. Pattern of Tabs (`focusGroup`).

## 8. Verification map

`library_behaviour_navigation` (`tests/unit/library_behaviour/navigation_tests.cpp`) drives the shipped TSX through the real input router: role, name, state, pointer, keyboard, focus order and disabled state.

## 9. Current state

Implemented. Vertical orientation and overflow menu are not provided (the component keeps its horizontal focus group; `focusGroup` accepts an expression since #1077).

## 10. Decisions and open questions

- DEC1: horizontal only; the component keeps a literal horizontal `focusGroup`.
- DEC2: own `ToolbarSeparator` instead of the Divider component, to control margins in a dense row.
