# DropdownMenu

One of the tier-5 collection specs written in the [template](_template.md) format against the target
contract of [ADR-064](../../../decisions/ADR-064-astryx-style-component-system.md) items 3 and 4.
It is the menu overlay: a trigger, a popup of Items, roving focus, typeahead, and Escape and
outside-click dismissal. Section 9 records that the component does not exist and what the engine
still lacks.

```text
component: DropdownMenu
family: Navigation
tier: 5
status: draft
implementation: partial, packages/tessera-ui/DropdownMenu.tsx renders one Menu (Menu.md) and forwards its children into Menu's slot (ADR-131); the Item-based rows and `wrap: false` below remain target contract
verified_by: [library_action_container, library_slots]
```

## 1. Contract at a glance

| Aspect | Contract | Rules |
|---|---|---|
| Props | `label`, `children` (the Items), `defaultOpen`, `disabled`, `align` | section 3 |
| Behavior | The trigger opens a `menu` popup; an Item activation runs its action and closes; one tab stop, roving focus | FR1 to FR9 |
| Accessibility | `button` trigger named by `label`, `menu` popup, `menuitem` rows, focus returns to the trigger | AR1 to AR6 |
| Overlay | One non-modal overlay-layer entry anchored to the trigger; Escape, outside press and blur dismiss | section 7 |
| Theming | Two targets (`trigger`, `indicator`); the rows delegate to Item, and `popup` is a reachability gap | section 6 |
| Compatibility | The trigger is never a second tab stop; a closed value is never removed in a minor release | AV1 |

## 2. Intent and ownership

A DropdownMenu is a list of actions behind one trigger: the menu opens over the page, the arrows
move among its Items, and choosing one runs an action and closes it. It is not a Selector (no value
is chosen or shown), not a menu bar or nested submenus (later stages), and not the overlay host that
draws and dismisses it.

- **Owns:** the open state, the trigger's label and expanded state, focus placement across open and
  close, the menu's roving group and typeahead, and the Item activation's close.
- **Does not own:** the rows' look, role and activation (Item with `as="menuitem"`), the popup's
  placement and dismissal (the overlay host), a submenu's own menu (a later stage), or what an action
  does (the caller's handler).

## 3. Public concepts

| Concept | Closed values or type | Default | Meaning | Invalid value |
|---|---|---|---|---|
| `label` | text | required | Accessible name of the trigger and the menu | Compile error when missing |
| `children` | `Children` | required | The Items of the menu | Compile error when missing |
| `defaultOpen` | boolean | false | Uncontrolled initial open state | n/a |
| `disabled` | boolean | false | The trigger does not open; stays focusable | n/a |
| `align` | `start`, `end` | `start` | The trigger edge the menu aligns to | Falls back to `start` with a dev diagnostic |

An Item in the menu is `<Item as="menuitem" label onSelect>`; its content is the visible action text
and, optionally, a leading Icon. A separator between groups is out of v1: `separator` is not a role
token (section 9).

## 4. Behavior rules

| Id | Rule | Reason |
|---|---|---|
| FR1 | A pointer click, Enter, Space or ArrowDown on the trigger MUST open the menu and focus the first enabled Item; a second click MUST close it. | The WAI-ARIA menu button pattern: the same control toggles, and ArrowDown is the menu-opening key. |
| FR2 | Opening MUST place one entry on the overlay layer anchored to the trigger, aligned by `align`, with flip and shift. | The popup is the window's, and it must not leave the viewport. |
| FR3 | Activating an Item MUST call its `onSelect` once and close the menu; it MUST NOT keep the menu open. | A menu action is one action; a multi-step flow is a dialog. |
| FR4 | While open, the trigger MUST report `aria-expanded="true"`, and the trigger and menu MUST be related as the element it controls. | A menu button announces whether its menu is open. |
| FR5 | Escape, a press outside the popup and trigger, and a window blur MUST close the menu and return focus to the trigger. | The overlay host's dismissal contract; the trigger is the only place focus may go. |
| FR6 | The Items MUST be one roving group with `wrap: false`: the arrows move without leaving the menu, and Home/End jump to the ends. | A menu that wraps traps the keyboard; a bounded list is easier to leave. |
| FR7 | A disabled Item MUST be skipped by the arrows, MUST NOT activate, and MUST stay in the tree with `aria-disabled`. | Skipping a dead action is the menu convention; keeping it announces why. |
| FR8 | Typing a printable character MUST move focus to the next Item whose label starts with the typed prefix, and the prefix MUST reset after one second. | Typeahead over a long menu; the engine's group behavior is the one implementation. |
| FR9 | While `disabled`, the trigger MUST NOT open and MUST report `aria-disabled`; it stays focusable. | A disabled control explains itself. |
| AV1 | A theme may restyle the trigger and the popup's surface, elevation and padding; it may not change the menu pattern, the one-tab-stop rule or the 24 px minimum target. | The interaction is portable; the look is not. |
| PR1 | A closed DropdownMenu MUST own no popup node; a settled open menu MUST cause no layout after placement. | The overlay host places only when the content moved (overlays-and-layers-v1 section 10.2). |

| State | Carried by | Painted by |
|---|---|---|
| closed | no `aria-expanded` on the trigger | `base` |
| open | `aria-expanded="true"` on the trigger, menu visible | `state:open` |
| hover | `:hover` on the trigger (pointer devices only) | `base` |
| focus-visible | `:focus-visible` on the trigger or an Item | the shared focus ring tokens |
| disabled (trigger) | `aria-disabled="true"`, the `tdm-disabled` class | `base` |
| disabled (item) | the Item's own `aria-disabled` | the Item's `base` |

| Id | Rule |
|---|---|
| ORD1 | `disabled` on the trigger beats a pending open: a trigger disabled while the menu is open closes it. |
| ORD2 | Escape beats an Item press when both arrive in one frame: the menu closes and no action runs. |

## 5. Accessibility rules

| Id | Rule | Criterion |
|---|---|---|
| AR1 | The trigger is a `button` named by `label` and reports `aria-expanded` and the menu it controls. | 4.1.2, 4.1.3 |
| AR2 | The popup is a `menu` named by the same `label`; each action row is a `menuitem`. | 4.1.2 |
| AR3 | Focus moves into the menu on open and returns to the trigger on close, including dismissal by Escape or an outside press. | 2.4.3 |
| AR4 | A disabled Item is not skipped by the accessibility tree; it reports `aria-disabled` and its name, so assistive technology explains why the action is unavailable. | 2.1.1 |
| AR5 | The focus ring is at least 2 px, offset, 3:1 against both the row and the surface, visible in every theme. | 1.4.11, 2.4.7 |
| AR6 | The target is at least 24 by 24 px; the default trigger is 32 px high and each Item row is 32 px high. | 2.5.8 |

## 6. Anatomy, parts and theming

| Part | Mapping | Notes |
|---|---|---|
| `trigger` | target | The `button` box; carries `aria-expanded` and the state classes. |
| `label` | inherits | The trigger's text; takes the body font and text colour from the trigger. |
| `indicator` | target | The trailing chevron; a separate box so a theme can hide it. |
| `popup` | none (reason: reachability-gap) | The `menu` lives in the overlay layer, outside the trigger's subtree, so no `::part()` rule reaches it (component-parts-v1 section 2). |
| `item` | delegatesTo Item | Each row is an Item with `as="menuitem"`. |

- **Attributes:** `aria-expanded`, `aria-disabled`, `aria-haspopup` (proposed; not in the V1 aria set,
  section 9). State classes `tdm-open`, `tdm-disabled`.
- **Variables:** `--menu-popup-min-width` (default `var(--size-element-md)` × 6),
  `--menu-focus-offset` (default `var(--focus-outline-offset)`).
- **Theme keys:** `base`, `state:open`, `state:hover`, `state:focus-visible`, `state:disabled`.
- **Tokens read:** `--color-background-surface-raised`, `--color-text-primary`,
  `--color-border-control`, `--size-element-*`, `--radius-container`, `--spacing-*`, focus tokens,
  `--shadow-outer-med`.

## 7. Relationships

- **Composes:** Item (`as="menuitem"`), Icon (the indicator and an Item's leading glyph), Popover or
  the `<Overlay>` element (ADR-081), and the overlay host for placement and dismissal.
- **Hooks:** `useListFocus` (the menu's roving group and typeahead), `usePressFeedback` (the trigger).
  Escape is not a hook: the overlay host's `handle_escape` owns it. `useHotkeys` is not used; a menu
  has no shortcut of its own.
- **Families:** Navigation. A menu of copied values, a profile menu and a split-button's second half
  all compose it. A `menubar` of several menus and nested submenus are later stages.
- **Overlay and layer:** one `OverlayLayer::Overlay` entry, `dismiss_on_escape` and
  `dismiss_on_outside` on, anchored to the trigger's node id, placement `Bottom`/`Start` (or `End`)
  with flip and shift.

## 8. Verification map

| Rule | Test | States | Failure signal |
|---|---|---|---|
| FR1, FR4 | Evidence gap: no `DropdownMenu.tsx`; #618 tracks tier 5; the host edges are `overlay_binding` | closed, open | Trigger does not toggle |
| FR2 | Evidence gap: component unimplemented; placement is `overlay_placement` | open | Popup leaves the viewport |
| FR3 | Evidence gap: component unimplemented | open | Action runs twice or menu stays open |
| FR5 | Evidence gap: component unimplemented; dismissal is `overlay_dismiss` | open, dismissed | Focus lost to nowhere |
| FR6 | Evidence gap: component unimplemented; the group is `roving_focus` | open, arrows | Two Tab stops, wrapped focus |
| FR7 | Evidence gap: component unimplemented; `aria-disabled` skipping is covered by `focus_scope` | disabled item | Disabled item activates |
| FR8 | Evidence gap: component unimplemented; the typeahead is `focus_scope` and `roving_focus` | open, typed | Typeahead miss |
| FR9 | Evidence gap: component unimplemented | disabled | Opens while disabled |
| AV1 | Evidence gap: no golden per theme | all | Unreadable in one theme |
| PR1 | Evidence gap: component unimplemented | closed, open | Layer allocated, or layout every frame |
| ORD1, ORD2 | Evidence gap: no precedence test | disabled+open, escape+press | Both outcomes apply |
| AR1 to AR6 | Evidence gap: no accessibility snapshot test | open, closed, disabled | Wrong role, lost focus, silent item |

## 9. Current state

**Shipped as a forwarding alias.** `DropdownMenu.tsx` is `<Menu ...>{children}</Menu>`: the
children are forwarded into Menu's Children slot ([ADR-131](../../../decisions/ADR-131-named-and-indexed-slots.md)),
so the component has no markup or state of its own and every Menu fix applies to it
(`library_slots` pins the shape). The gaps below are the target contract this spec adds over Menu.

The original survey, kept for the gaps: `packages/tessera-ui/` had no `DropdownMenu.tsx`. The nearest shipped pieces are
presentational: `List`/`ListItem` (no interaction) and `DismissableLayer.tsx`, a `dialog` that closes
on Escape and draws nothing. `DismissableLayer` is not reused here: a menu is a non-modal overlay,
not a dialog, and focus restore is the host's.

Gaps against sections 3 to 6:

- **The popup cannot open from TSX.** `OverlayHost`, `OverlayBinding` and the dismissal path exist and
  are tested (`overlay_host`, `overlay_dismiss`), but ADR-081's declarative `<Overlay>` is Proposed
  and the compiler slice is owner-gated, so a DropdownMenu cannot be written in TSX yet.
- **`menuitem` exists as a role; the popup's role does not help the rows.** `menuitem` and `menu` are
  role tokens and have accessibility rows, but `menuitemcheckbox`, `menuitemradio` and `separator`
  are not tokens, so a checkable menu item and a group divider are out of v1.
- **Key activation.** `ClickSynthesizer::keyboard_activatable` lists `menuitem` and `option` since the wave
  C runtime run ([Menu](Menu.md) section 9), so Enter or Space on a focused `menuitem` is a synthesized
  click and an item needs no key handler of its own.
- **`wrap: false` is not honoured by the engine.** `useListFocus` accepts a `wrap` option
  (`roving_focus.cpp` names it among the option names), but `FocusManager::move_in_focus_group`
  always wraps: `index = (at + 1) % items.size()`. FR6 cannot be met until the manager reads the
  flag.
- **Typeahead is the group's flag, not a hook.** ADR-064 item 7 lists `useTypeahead` as core, but the
  registry has no `typeahead` entry: `behavior_registry_tests.cpp` asserts `!is_registered("typeahead")`.
  Typeahead lives on `useListFocus`'s `typeahead` option and in `FocusManager::typeahead`, which
  matches the `aria-label` prefix only. FR8 uses that path; the separate hook is not implementable.
- **`useHotkeys` is not needed.** Its `chords` are window accelerators; a menu has no global
  shortcut, so the component does not cite it.
- **A disabled Item is skipped by the group.** `FocusManager::collect_items` excludes
  `aria-disabled="true"` nodes, which matches FR7, but it also means the accessibility tree still
  exposes the row while keyboard focus cannot reach it (AR4 and FR7 agree with the engine here; the
  tension is recorded for Item).
- **Partial evidence.** Shown on the gallery Overlays page (goldens `overlays_light` and `overlays_dark`); `gallery_catalogue_runtime` opens it,
  picks an item and checks that the pick closes it. The other section 8 rows are evidence gaps.

## 10. Decisions and open questions

- **DEC1:** the menu popup is one non-modal overlay-layer entry, not a modal; a menu must not inert
  the page it acts on.
- **DEC2:** the rows are Items with `as="menuitem"`, so keyboard activation, disabled skipping and the
  checked marker have one implementation shared with Selector.
- **DEC3:** the component stores only its open state; the actions belong to the caller's `onSelect`
  handlers, so the menu has no dispatch of its own.
- **DEC4:** `wrap: false` is the menu default, because a menu that wraps is harder to leave with the
  keyboard (use-list-focus-v1 section 5); Selector keeps the engine default `true`.
- **DEC5:** a submenu and a menu bar are later stages of the same family and not part of this spec;
  ADR-064 item 7 puts `useGridFocus` and `useTreeFocus` after v1.
- **Open:** whether a checkable item (`menuitemcheckbox`/`menuitemradio`) ships in v1, which needs the
  role tokens first; whether a section header is a `presentation` row or a disabled `menuitem`; and
  the switch to a native menu on a platform where one exists, tracked together with Selector.
