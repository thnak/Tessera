# Select

```text
---
component: Select (and SelectOption)
family: Form Controls
tier: 5
status: implemented-pending-verification
implementation: complete, packages/tessera-ui/Select.tsx, SelectOption.tsx, select.css
verified_by: [library_menu_select, library_behaviour_heavy]
---
```

Implements the draft [Selector](Selector.md) contract with the owner's decision of 2026-12-08 (a listbox
on the overlay host, not a native menu) over the declarative `<Overlay>` element
([ADR-081](../../../decisions/ADR-081-declarative-overlay-element.md)).

## 1. Contract at a glance

| Aspect | Contract | Rules |
|---|---|---|
| Props | `label`, `options`, `disabledOptions`, `placeholder`, `defaultValue`, `value`, `controlled`, `disabled`, `hideLabel`, `onChange` | FR1-FR9 |
| Behavior | The trigger shows the chosen option; activating it opens a listbox; choosing sets, reports and closes | FR1-FR6 |
| Accessibility | `button` trigger, `listbox` popup, `option` rows with `aria-selected` | AR1-AR4 |
| Overlay | One non-modal `overlay`-layer entry anchored to the trigger | section 7 |
| Themeability | `select.css`, theme tokens only | section 6 |

## 2. Intent and ownership

Picks one value from a closed list. It is the data-driven form like `RadioOptions`; it is not a free-text
field ([ComboBox](ComboBox.md)) and not an action menu ([Menu](Menu.md)).

- **Owns:** the open state, the chosen value when uncontrolled, the trigger text, the listbox group.
- **Does not own:** placement, dismissal and focus return (the overlay host), form validation (Field).

## 3. Public concepts

| Concept | Closed values or type | Default | Meaning | Invalid value |
|---|---|---|---|---|
| `label` | string | required | Visible label above the trigger, and the name of the trigger and the listbox | n/a |
| `hideLabel` | bool | false | Draws no visible label; `label` stays the accessible name | n/a |
| `options` | `string[]` | `[]` | The closed list | n/a |
| `disabledOptions` | `int[]` | `[]` | 1-based positions that cannot be chosen | A position out of range is ignored |
| `placeholder` | string | `"Select"` | Shown while the value is 0 | n/a |
| `defaultValue` | int, 1-based, 0 none | 0 | Initial value when uncontrolled | n/a |
| `value`, `controlled` | int, bool | 0, false | Caller-owned value; `value` is ignored unless `controlled` | n/a |
| `disabled` | bool | false | The trigger does not open | n/a |
| `onChange` | `(value: int) => void` | none | The new 1-based position; also fires uncontrolled | n/a |

The value is a position, not a string: a string is not a callback payload in V1 (#1091), and the
language has no array indexing, so the trigger renders every option's text and hides all but the chosen.

## 4. Behavior rules

| Id | Rule | Reason |
|---|---|---|
| FR1 | The trigger MUST show `placeholder` while the value is 0, else the chosen option's text. | Visible state |
| FR2 | A click, ArrowDown or ArrowUp on the trigger MUST open the listbox (a click toggles). | Select pattern |
| FR3 | Choosing an enabled option MUST call `onChange(position)`, set the uncontrolled value and close; the chosen option reports too. | One action per choice |
| FR4 | A disabled option MUST NOT report, MUST NOT close, and MUST be skipped by the arrows. | Disabled contract |
| FR5 | Escape, an outside press and a window blur MUST close the popup; the host returns focus to the trigger. | Host contract |
| FR6 | The listbox MUST be a `focusGroup="vertical"` with `typeahead`; focus enters on open. | Engine behavior |
| FR7 | A disabled Select MUST NOT open and MUST report `aria-disabled`. | Disabled contract |
| FR8 | Controlled: the Select shows `value` and only reports. | Caller owns state |
| FR9 | `label` MUST show above the trigger unless `hideLabel`; the trigger keeps its width either way. | As TextField |

| State | Carried by | Painted by |
|---|---|---|
| open | `aria-expanded="true"`, `tsel-open` | accent trigger border |
| chosen option | `aria-selected`, `tsel-opt-on` | accent leading edge, sunken surface |
| disabled (select, option) | `aria-disabled`, `tsel-disabled`, `tsel-opt-disabled` | dimmed |

ORD1: disabled beats open. ORD2: Escape beats an option press in one frame (the host dismisses first).

## 5. Accessibility rules

| Id | Rule | Criterion |
|---|---|---|
| AR1 | The trigger is a focusable `button` named by `label` with `aria-expanded`. | 4.1.2 |
| AR2 | The popup is a `listbox` named by `label`; each row is an `option` with `aria-selected`. | 4.1.2 |
| AR3 | The value text is a polite live region so a change is announced without moving focus. | 4.1.3 |
| AR4 | Focus enters on open and returns on close; a 2 px focus ring. | 2.4.3, 2.4.7 |

## 6. Anatomy, parts and theming

| Part | Mapping | Notes |
|---|---|---|
| `tsel`, `tsel-open`, `tsel-closed`, `tsel-disabled`, `tsel-enabled` | target | root and states |
| `tsel-label` (also `::part(field-label)`), `tsel-labelled` | target | the visible label and its presence |
| `tsel-trigger`, `tsel-value`, `tsel-text`, `tsel-placeholder`, `tsel-chevron` | target | trigger |
| `tsel-popup` | target | the `listbox`, in the overlay layer (shared with ComboBox) |
| `tsel-opt`, `-on`, `-off`, `-disabled`, `-enabled`, `tsel-opt-label` | target | a SelectOption |

Tokens read: as [Menu](Menu.md) plus surface-sunken. One literal: min width 180px.

## 7. Relationships

Composes `SelectOption` (public: the row component), `View`/`Text` and `Overlay`; hooks `useState`,
`useRef`; requires the built-in `OverlayService`. [ComboBox](ComboBox.md) reuses the rows and the popup class.

## 8. Verification map

`library_behaviour_heavy` (`tests/unit/library_behaviour/heavy_tests.cpp`) drives the shipped TSX through the real input router: role, name, state, pointer, keyboard, focus order and disabled state.

| Rule | Test | States | Failure signal |
|---|---|---|---|
| FR2, FR6, FR7, AR1, AR2 | `library_menu_select` (Overlay, listbox, option roles, `disabledOptions` lowering) | static | wrong IR |
| Section 6 | `library_menu_select` class coverage of `select.css` | static | unstyled class |

## 9. Current state

Implemented, and run headless (see the runtime run at the end of this section). Gaps:

- **Focus enters on the first enabled option**, not the chosen one: `OverlayFocus` has no "selected"
  mode and `autoFocus` is a literal.
- **No `aria-haspopup`** (not in the V1 aria set); the trigger is a plain `button` with `aria-expanded`.
- **Position, not string, values** (see section 3); a string-valued API waits on #1091 and array indexing.
- **Popup width** is a minimum (180px), not the trigger's width: the overlay host has no match-anchor-width mode.
- **Arrows wrap** (engine behavior).

**Runtime run (`wavec_runtime_tests`).** Verified: trigger `aria-expanded`, a `listbox` named by the label with four `option`s, `aria-selected` only on the chosen one, Cherry `aria-disabled`; Home, Down (skipping Cherry), Up, End and typeahead; a click on Cherry reports nothing and keeps the popup open; Escape closes without `onChange`; Enter on Date reports 4, closes and returns focus to the trigger; a press outside closes. Keyboard activation of an option is the engine's synthesized click (see Menu).

## 10. Decisions and open questions

- DEC1: listbox on the overlay host (owner, 2026-12-08), not a native menu.
- DEC2: data-driven like `RadioOptions`; `SelectOption` is public so a slot form can follow when a
  slot child can reach its parent.
- Open: a host focus target ("the selected option") and a match-anchor-width placement.
