# Menu

```text
---
component: Menu (and MenuItem, MenuGroup, MenuSeparator)
family: Navigation
tier: 5
status: implemented-pending-verification
implementation: complete, packages/tessera-ui/Menu.tsx, MenuItem.tsx, MenuGroup.tsx, MenuSeparator.tsx, menu.css
verified_by: [library_menu_select (lowering, validation, codegen, class coverage); menu_headless (pending registration)]
---
```

Implements the draft [DropdownMenu](DropdownMenu.md) contract on the declarative `<Overlay>` element
([ADR-081](../../../decisions/ADR-081-declarative-overlay-element.md)); the library name is `Menu`.

## 1. Contract at a glance

| Aspect | Contract | Rules |
|---|---|---|
| Props | Menu: `label`, `triggerLabel`, `disabled`, Children; MenuItem: `label`, `shortcut`, `disabled`, `onSelect`; MenuGroup: `label`, Children; MenuSeparator: none | FR1-FR9 |
| Behavior | The trigger opens a `menu` popup; activating an item runs it and closes; roving focus and typeahead | FR1-FR8 |
| Accessibility | `button` trigger with `aria-expanded`, `menu` popup, `menuitem` rows, `group` | AR1-AR5 |
| Overlay | One non-modal `overlay`-layer entry anchored to the trigger the component owns | section 7 |
| Themeability | `menu.css`, theme tokens only | FR9 |
| Compatibility | Part names and prop names are API | section 6 |

## 2. Intent and ownership

A list of actions behind one trigger: profile menus, row actions, "more" buttons. It is not a Select
(no value is chosen, see [Select](Select.md)) and not a menu bar.

- **Owns:** the open state, the trigger, the popup's roving group and typeahead, closing after an activation.
- **Does not own:** placement, dismissal and focus return (the overlay host), what an action does
  (the caller's `onSelect`), submenus (section 9).

## 3. Public concepts

| Concept | Closed values or type | Default | Meaning | Invalid value |
|---|---|---|---|---|
| Menu `label` | string | required | Name of the trigger and the popup | n/a |
| `triggerLabel` | string | `""` (uses `label`) | Visible trigger text | n/a |
| `disabled` | bool | false | The trigger does not open; stays focusable | n/a |
| Children | MenuItem, MenuGroup, MenuSeparator | required | The popup content | n/a |
| MenuItem `label` | string | required | Row text, accessible name, typeahead key | n/a |
| `shortcut` | string | `""` | Trailing hint text; registers no accelerator | n/a |
| MenuItem `disabled` | bool | false | No activation, skipped by the arrows | n/a |
| `onSelect` | `() => void` | none | Runs once per activation | n/a |
| MenuGroup `label` | string | required | Group name and visible heading | n/a |

## 4. Behavior rules

| Id | Rule | Reason |
|---|---|---|
| FR1 | A click or ArrowDown on the trigger MUST open the menu; a second click MUST close it. | Menu button pattern |
| FR2 | The popup MUST be one `<Overlay layer="overlay" side="bottom" align="start" focus="content">` anchored to the trigger ref; `onDismiss` MUST write the open state back. | ADR-081 controlled model |
| FR3 | Activating an item MUST call `onSelect` once and then close the menu. | One action per open |
| FR4 | Escape, an outside press and a window blur MUST close the menu and the host returns focus to the trigger. | Host dismissal contract |
| FR5 | The popup MUST be a `focusGroup="vertical"` with `typeahead`: one tab stop, arrows, Home and End move, a printable key jumps to the next label with that prefix. | Engine behavior |
| FR6 | A disabled item MUST NOT call `onSelect` and MUST be skipped by the arrows. | Disabled contract |
| FR7 | A disabled Menu MUST NOT open (`open && !disabled`) and MUST report `aria-disabled`. | Disabled contract |
| FR8 | A MenuSeparator MUST be `presentation`, hidden from the a11y tree and unfocusable. | Not a stop |
| FR9 | Every popup rule MUST sit on the node's own class, never under `.tmenu`. | The popup is mounted outside the Menu's subtree |

| State | Carried by | Painted by |
|---|---|---|
| open | `aria-expanded="true"`, `tmenu-open` | accent trigger border |
| closed | `tmenu-closed` | base |
| disabled (menu, item) | `aria-disabled`, `tmenu-disabled`, `tmenu-item-disabled` | dimmed |
| focus-visible | engine | focus ring |

ORD1: disabled wins over open. ORD2: the close on activation runs after `onSelect`.

## 5. Accessibility rules

| Id | Rule | Criterion |
|---|---|---|
| AR1 | The trigger is a focusable `button` named by `label` with `aria-expanded`. | 4.1.2 |
| AR2 | The popup is a `menu` named by `label`; each action is a `menuitem` named by its label. | 4.1.2 |
| AR3 | Focus enters the popup on open and returns to the trigger on close, including Escape. | 2.4.3 |
| AR4 | A disabled item stays in the tree with `aria-disabled`. | 1.3.1 |
| AR5 | A 2 px focus ring on the trigger and the rows. | 2.4.7 |

## 6. Anatomy, parts and theming

| Part | Mapping | Notes |
|---|---|---|
| `tmenu`, `tmenu-open`, `tmenu-closed`, `tmenu-disabled`, `tmenu-enabled` | target | root and states |
| `tmenu-trigger`, `tmenu-trigger-label`, `tmenu-chevron` | target | trigger |
| `tmenu-popup` | target | the `menu`, in the overlay layer |
| `tmenu-item`, `-label`, `-shortcut`, `-disabled`, `-enabled` | target | a row |
| `tmenu-group`, `tmenu-group-label` | target | a group |
| `tmenu-sep` | target | the rule |

- **Tokens read:** surface, surface-raised, surface-hover, surface-pressed, border, border-strong,
  border-width, radius-md, radius-sm, accent, on-surface, on-surface-muted, focus-ring tokens, space-1/2/3/4,
  control-height(-compact), control-padding-x(-compact), font tokens. One literal: popup min width 180px.

## 7. Relationships

Composes `View`/`Text` and the `Overlay` element; hooks: `useState`, `useRef`. Requires the built-in
`OverlayService` (the window's `OverlayHost`; the composition root must provide it). Sibling of
[Select](Select.md).

## 8. Verification map

| Rule | Test | States | Failure signal |
|---|---|---|---|
| FR2, FR5, FR7, FR8, AR1, AR2 | `library_menu_select` (Overlay node, anchor, roles, service) | static | wrong IR |
| FR9, section 6 | `library_menu_select` class coverage of `menu.css` | static | unstyled class |
| FR1, FR3, FR4, FR6, AR3 | Evidence gap: headless test pending registration (`_registration/Menu.txt`) | open, closed, disabled | wrong state |

## 9. Current state

Implemented, pending verification. Gaps, each a V1 language or engine limit, not a hack:

- **No submenu.** A submenu is an `Overlay` inside a row; the host handles nested entries correctly
  (a press in the child is not outside the parent), but the parent closes on any click that bubbles to
  its popup, and a click on the submenu row would close the whole menu. Fixing it needs either context
  (the child closes its parent) or `stopPropagation` in TSX (native-only today, react-compat Q3), plus
  a rule for a parent that closes while the child is open.
- **A click on a disabled item also closes the menu**, for the same reason (the bubble reaches the popup).
  Keyboard is exact: a disabled item cannot hold focus.
- **`align` is fixed** at `start`: `Overlay`'s `align` is a literal and cannot follow a prop.
- **Arrows wrap** (`FocusManager` always wraps; `wrap: false` of the draft spec is not honored).
- **No separator or checkable roles** (`separator`, `menuitemcheckbox`, `menuitemradio` are not tokens).
- **No `aria-haspopup`** (not in the V1 aria set).
- **Typeahead matches `aria-label`**, so a row's label is its key.

## 10. Decisions and open questions

- DEC1: close on activation by bubbling to the popup, because a slot child cannot reach its Menu.
- DEC2: the trigger is owned by the Menu (overlay-lowering.md open point c): no ref crosses a prop.
- Open: context or `stopPropagation` to unlock submenus and exact disabled clicks.
