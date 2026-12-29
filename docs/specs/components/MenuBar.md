# MenuBar

The in-window application menu bar: a row of titles, each opening a menu of commands (the WAI-ARIA menubar pattern). Written against the [template](_template.md).

```text
component: MenuBar
family: Navigation
tier: 2
status: current
implementation: complete (packages/tessera-ui/MenuBar.tsx, MenuBarMenu.tsx, menubar.css)
verified_by: [gallery_shell_runtime, tests/golden/gallery/shell_light.png]
```

## 1. Contract at a glance

| Aspect | Contract | Rules |
|---|---|---|
| Props | `label`, `menus`, `onSelect(menu, item)` | section 3 |
| Behavior | One Tab stop over the titles; one menu open at a time; moving between open menus | FR1 to FR6 |
| Accessibility | `menubar`, `menuitem` titles with `aria-haspopup`/`aria-expanded`, `menu` popups | AR1 to AR4 |
| Theming | `menubar.css` plus Menu's popup parts; theme tokens only | section 6 |
| Compatibility | Part names, prop names and record fields are API | n/a |

## 2. Intent and ownership

- **Owns:** which menu is open, the title row, roving focus between titles, moving from an open menu to its neighbour.
- **Does not own:** what a command does (`onSelect`), accelerators (`shortcut` is a text hint; register keys with `useHotkeys`), the system menu bar ([platform-shell-v1.md](../platform-shell-v1.md) section 6).

## 3. Public concepts

| Concept | Closed values or type | Default | Meaning | Invalid value |
|---|---|---|---|---|
| `label` | string | required | Name of the bar | Compile error when missing |
| `menus` | `MenuBarEntry[]`: `{ label, items: MenuBarCommand[] }` | required | Titles and their rows | n/a |
| `MenuBarCommand` | `{ label: string; shortcut: string; disabled: boolean }` | all required | One row; `shortcut` `""` draws none | n/a |
| `onSelect` | `(menu: int, item: int) => void` | none | 1-based positions of the activated command | n/a |

## 4. Behavior rules

| Id | Rule | Reason |
|---|---|---|
| FR1 | A click, Enter, Space or ArrowDown on a title MUST open its menu; a click on the open title MUST close it. | Menu button pattern |
| FR2 | At most one menu MUST be open. | One index |
| FR3 | Left and Right MUST rove the titles (wrapping), Home and End MUST jump, as one Tab stop. | Menubar pattern |
| FR4 | With a menu open, ArrowLeft or ArrowRight in the popup, or the pointer entering another title, MUST open that menu instead (wrapping). | Menubar pattern |
| FR5 | An activation MUST call `onSelect` once and close the menu; a disabled row MUST neither call it nor close. | Menu contract |
| FR6 | Escape and an outside press MUST close; focus returns to the open menu's title. | Host dismissal |

| State | Carried by | Painted by |
|---|---|---|
| closed title | `aria-expanded="false"`, `tmenubar-title-closed` | base |
| open title | `aria-expanded="true"`, `tmenubar-title-open` | pressed surface |
| hover, pressed, focus-visible | engine | surfaces, ring |
| disabled row | `aria-disabled` | dimmed (menu.css) |

## 5. Accessibility rules

| Id | Rule | Criterion |
|---|---|---|
| AR1 | The bar is a `menubar` named by `label`; each title a `menuitem` named by its text. | 4.1.2 |
| AR2 | A title reports `aria-haspopup="menu"` and `aria-expanded`; the popup is a `menu` named by the title. | 4.1.2 |
| AR3 | All commands are reachable by keyboard, with typeahead in the popup. | 2.1.1 |
| AR4 | Focus is visible and returns to the title on close. | 2.4.3, 2.4.7 |

## 6. Anatomy, parts and theming

| Part | Mapping | Notes |
|---|---|---|
| `tmenubar` | target | the row |
| `tmenubar-title`, `-open`, `-closed`, `tmenubar-title-label` | target | a title |
| `tmenu-popup`, `tmenu-item*` | delegatesTo | [Menu](Menu.md) |

- **Tokens read:** surface-raised, surface-hover, surface-pressed, border, radius-sm, on-surface, control-height-compact, control-padding-x-compact, space-1/2, focus-ring and font tokens.

## 7. Relationships

Composes `MenuBarMenu` (presentational, one per title), `MenuItem` and `<Overlay>`. Unlike [Menu](Menu.md) it is data driven, because a slot child cannot read its bar and moving between menus needs shared state; [TopNav](TopNav.md) is site navigation, not commands; [Toolbar](Toolbar.md) is a row of controls without menus.

## 8. Verification map

`gallery_shell_runtime` (`samples/gallery/shell_runtime_tests.cpp`) drives the shipped TSX through the real input router over the generated `ShellPage`: role, name, state, pointer, keyboard, focus and disabled state. The `shell_*` lavapipe goldens pin the look (light, dark, high contrast, RTL, one open menu).

## 9. Current state

Implemented. Limits: one menu level (no submenus, groups, separators or checkable rows: the data has no nested level and `menuitemcheckbox` is not a role token); no F10/Alt activation or mnemonics; ArrowLeft and ArrowRight in a popup are not mirrored in RTL (no component mirrors arrow keys in TSX); no native platform menu. The interpreted-tier coverage test pins `MenuBar` and `MenuBarMenu` as `GENUI_BUILD`: its generated minimal usage passes no list for the required record arrays. The role `menubar` was added to the accessibility vocabulary (AT-SPI 34, UIA MenuBar).

## 10. Decisions and open questions

1. DEC1: data-driven `menus` rather than slot children (no context reaches slot content, component-model-v1.md section 1).
2. DEC2: a menu focuses its title when it opens, so the overlay host records the right restore target after a move.
