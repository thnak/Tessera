---
component: AppBar
family: Navigation
tier: 2
status: current
implementation: complete, implemented-pending-verification (packages/tessera-ui/AppBar.tsx, app-bar.css)
verified_by: [library_behaviour_navigation]
---

# AppBar

The app shell's action row: an optional back affordance, the page title and the page's actions
([ADR-044](../../../decisions/ADR-044-system-window-chrome-in-v1.md),
[window-chrome-v1.md](../window-chrome-v1.md) section 8.2). It is imported from `"tessera"` and
mounted by the app at P4; the framework never mounts it, so an app that wants no action bar has none.
Window controls are not here: with `window.titleBar: "custom"` they live in the framework
`WindowChrome` above it.

## 1. Contract at a glance

| Aspect | Contract | Rules |
|---|---|---|
| Props | `AppBar{label, title, showBack, backLabel, onBack, children}` | FR1 |
| Behavior | Controlled, no internal state; the back control exists only with `showBack` | FR2 |
| Accessibility | `toolbar` role, level 1 heading title, roving horizontal focus | AR1, AR2 |
| Themeability | Theme tokens only (`--window-background`/`--window-foreground` and the library tokens) | FR3 |
| Safe area | Top, left and right insets as padding through the `SafeArea` class tokens | FR4 |

## 2. Intent and ownership

- **Owns:** the row layout, the title heading, the back affordance and the safe-area padding.
- **Does not own:** the window controls and the title bar (`WindowChrome`), navigation (the app's
  `onBack`), or overflow of actions into a menu (not in V1).

## 3. Public concepts

| Concept | Closed values or type | Default | Meaning | Invalid value |
|---|---|---|---|---|
| `label` | string | required | Accessible name of the toolbar | empty name is an authoring error |
| `title` | string | required | The page title, a level 1 heading | none |
| `showBack` | boolean | `false` | Shows the back control | none |
| `backLabel` | string | `Back` | Accessible name of the back control | none |
| `onBack` | callback | required | Called when the back control is pressed | none |
| `children` | Children | required | The actions (`IconButton`, `Button`, ...) | none |

## 4. Behavior rules

| Id | Rule | Reason |
|---|---|---|
| FR1 | AppBar MUST render back, title and actions in one row in source order and mirror in RTL | Row layout |
| FR2 | The back control MUST NOT be rendered unless `showBack` is true; a desktop shell has no back and Android uses the platform gesture | No dead controls |
| FR3 | AppBar MUST NOT use colour literals | Theming |
| FR4 | AppBar MUST keep its content out of the status bar and cutouts by SafeArea padding and MUST NOT consume an inset in `custom` title-bar mode, where it sits directly below the title bar | Section 8.2 of the chrome spec |

## 5. Accessibility rules

| Id | Rule | Criterion |
|---|---|---|
| AR1 | AppBar MUST expose role `toolbar` named by `label`, as one Tab stop with Left, Right, Home, End roving (`focusGroup="horizontal"`) | WCAG 2.1.1, 4.1.2 |
| AR2 | The title MUST be a `heading` with `aria-level` 1 | 1.3.1 |

## 6. Anatomy, parts and theming

| Part | Mapping | Notes |
|---|---|---|
| `tappbar` | target | Row container on the window surface |
| `tappbar-title` | target | The title heading |
| `tappbar-actions` | target | The trailing actions cluster |

- **Attributes:** `role="toolbar"`, `role="heading"`, `aria-label`, `aria-level`, `focusGroup`.
- **Tokens read:** window-background, window-foreground, border, space-*, control-height, font tokens.

## 7. Relationships

Contains IconButton and Button. Sits under the framework `WindowChrome` ([window-chrome-v1.md](../window-chrome-v1.md)
section 8.1) and reads the safe area like [BottomNavigation](BottomNavigation.md).

## 8. Verification map

`library_behaviour_navigation` (`tests/unit/library_behaviour/navigation_tests.cpp`) drives the shipped TSX through the real input router: role, name, state, pointer, keyboard, focus order and disabled state.

Evidence: the TSX compiles through the genui coverage set (`tools/poc/genui_spike/genui_coverage_expected.txt`),
`app-bar.css` is covered by `library_controls_style`; the headless expectations are registered in
`packages/tessera-ui/_registration/AppBar.txt`. Shown on the gallery Layout page (goldens `layout_light` and `layout_dark`), with a runtime check in `gallery_catalogue_runtime`.

## 9. Current state

Implemented. No overflow menu and no vertical
orientation (the component keeps its horizontal focus group; `focusGroup` accepts an expression
since #1077).

## 10. Decisions and open questions

- DEC1: the app mounts it (C5 of the chrome spec); the framework never synthesizes an action bar.
- DEC2: the safe-area class tokens are restated rather than wrapping `SafeArea`, because a component
  cannot forward its `{children}` slot into another component's slot (ir-v1.md section 3.4).
