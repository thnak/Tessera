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
| Props | Menu: `label`, `triggerLabel`, `disabled`, `align`, Children; MenuItem: `label`, `shortcut`, `disabled`, `submenu`, `onSelect`, Children (the submenu); MenuGroup: `label`, Children; MenuSeparator: none | FR1-FR12 |
| Behavior | The trigger opens a `menu` popup; activating an item runs it and closes; roving focus and typeahead | FR1-FR8 |
| Accessibility | `button` trigger with `aria-expanded` and `aria-haspopup="menu"`, `menu` popup, `menuitem` rows, `group` | AR1-AR5 |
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
| `align` | `start`, `center`, `end` | `start` | Which edge of the trigger the popup lines up with (an expression of `<Overlay>`, ADR-100) | Unknown token keeps `center` |
| `disabled` | bool | false | The trigger does not open; stays focusable | n/a |
| Children | MenuItem, MenuGroup, MenuSeparator | required | The popup content | n/a |
| MenuItem `label` | string | required | Row text, accessible name, typeahead key | n/a |
| `shortcut` | string | `""` | Trailing hint text; registers no accelerator | n/a |
| MenuItem `disabled` | bool | false | No activation, skipped by the arrows; its click does not close the menu | n/a |
| MenuItem `submenu` | bool | false | The item opens a nested menu holding its children to its end side; it reports `aria-haspopup="menu"` and `aria-expanded` and never calls `onSelect` | n/a |
| MenuItem children | MenuItem, MenuGroup, MenuSeparator | none | The submenu content; ignored unless `submenu` | n/a |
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
| FR10 | A click on a disabled item, and a click, Enter or Space on a submenu item, MUST stop propagating (`e.stopPropagation()`, ADR-100) so the popup's close never runs and the menu stays open. | Exact disabled clicks and submenus |
| FR11 | A submenu MUST open to the end side of its item (a second `<Overlay>` anchored to the item) on a click, Enter, Space or ArrowRight; ArrowLeft, Escape or an outside press MUST close it and return focus to the item; choosing one of its entries MUST close the submenu. | Nested menu pattern |
| FR12 | Hover intent (issue #1890): a submenu MUST also open on pointer hover of its item through `useMenuAim`, stay open while the pointer is over the item, the submenu or the dynamic aim triangle, ignore sibling hovers inside that triangle, and close immediately on leaving it; resting inside the triangle for 150 ms (`idle`) closes the hover-opened submenu so the item under the pointer can take over. A keyboard-opened submenu MUST NOT be closed by pointer leave; ARIA and keyboard paths are unchanged. | Hover-open without a fixed switch delay; touch stays click-only |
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
| FR10, FR11, FR12 | `library_menu_select` (the item's handler holds `stopPropagation`, the submenu Overlay is `end`/`start` with a `menu` child, `align` is an expression), `lowering_stop_propagation`, `event_stop_propagation` (the request survives the binding copy and stops the bubble), `overlay_binding` (reactive options); `use_menu_aim` geometry, state machine and 150 ms idle on a manual clock; `lowering_behaviors` (`useMenuAim` hook in MenuItem) | the menu closes on a disabled click; submenu flickers across sibling items |
| FR1, FR3, FR4, FR6, AR3 | Evidence gap: headless test pending registration (`_registration/Menu.txt`) | open, closed, disabled | wrong state |

## 9. Current state

Implemented and run headless (see the runtime run at the end of this section). Remaining gaps, each a V1 language or engine limit, not a hack:

- **Choosing a submenu entry closes the submenu, not the parent.** The submenu is mounted by its own item in
  the host beside the parent popup, so a click inside it never bubbles to the parent's close handler, and no context
  reaches a slot child's Menu (component-model-v1.md section 1). The parent closes on Escape, an outside press or its
  next activation. Every item also carries an `<Overlay>` (closed unless `submenu`), the cost of one binding per item.
- **Arrows wrap** (`FocusManager` always wraps; `wrap: false` of the draft spec is not honored).
- **No separator or checkable roles** (`separator`, `menuitemcheckbox`, `menuitemradio` are not tokens).
- **Keyboard close is unverified headless.** Bindings of ancestors run for `Click`, not for key events
  (scene-graph.md section 6), so the popup's Enter/Space close and the item's `stopPropagation` on those keys are
  exact only if the key reaches the popup; the headless test pending registration decides.
- Done by ADR-100: a disabled item's click no longer closes the menu; `align` is a prop; the trigger carries
  `aria-haspopup="menu"`; a submenu exists.

**Runtime run (`wavec_runtime_tests`).** Verified: trigger `aria-expanded`, one overlay entry holding a `menu` named by the label, the separator hidden from the tree, the disabled item `aria-disabled`; focus enters on Open; Down, Up, Home, End and typeahead move among enabled items (Delete is skipped); Enter selects and closes; a click selects and closes; ArrowDown on the focused trigger opens; Escape closes and focus returns to the trigger; an outside press closes. Findings that changed code: a generated key binding fires on the focused node only (it does not bubble), so the popup's own `onKeyDown` never saw Enter or Space from an item and the menu stayed open after a keyboard selection. Engine fix: `ClickSynthesizer` now activates a focused `menuitem` or `option` from Enter and Space (the WAI-ARIA patterns), so an item has one `onClick` for pointer and keyboard and the click bubbles to the popup, which closes. `MenuItem` lost its `onKeyDown` and the popup its key handler (a key handler on both would select twice).

## 10. Decisions and open questions

- DEC1: close on activation by bubbling to the popup, because a slot child cannot reach its Menu.
- DEC2: the trigger is owned by the Menu (overlay-lowering.md open point c): no ref crosses a prop.
- DEC3: submenus are a `submenu` flag on `MenuItem`, not a new component, so the registry and the gallery keep one name per concept.
- DEC4 (issue #1890): hover-open is a separate `hoverOpen` state from the keyboard/click `subOpen`, so pointer leave or idle closes only the hover-opened level; `idle` is the output state (no `onActivate` callback) and `blocked` suppresses sibling hover-open.
- Open: a context so a nested choice closes its ancestors.
