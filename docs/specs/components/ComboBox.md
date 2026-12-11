# ComboBox

```text
---
component: ComboBox
family: Form Controls
tier: 5
status: implemented (open-while-typing)
implementation: partial, packages/tessera-ui/ComboBox.tsx, combobox.css (rows and popup from select.css)
verified_by: [library_menu_select (lowering, validation, codegen, class coverage); combobox_headless (pending registration)]
---
```

## 1. Contract at a glance

| Aspect | Contract | Rules |
|---|---|---|
| Props | `label`, `options`, `disabledOptions`, `defaultText`, `placeholder`, `disabled`, `onChange` | FR1-FR7 |
| Behavior | A text input with a listbox of suggestions on the overlay host; choosing writes the label into the input | FR1-FR5 |
| Accessibility | `textbox` input, `button` toggle with `aria-haspopup="listbox"`, `listbox` popup | AR1-AR3 |
| Filtering | The typed text hides rows whose label does not contain it (`includes`, case-insensitive) | FR8 |

## 2. Intent and ownership

An editable [Select](Select.md): free text plus a list of suggestions. Owns the text, the chosen
position and the open state. Does not own placement or dismissal (the overlay host).

## 3. Public concepts

| Concept | Closed values or type | Default | Meaning | Invalid value |
|---|---|---|---|---|
| `label` | string | required | Visible label, input name, listbox name | n/a |
| `options` | `string[]` | `[]` | The suggestions | n/a |
| `disabledOptions` | `int[]` | `[]` | 1-based positions that cannot be chosen | out of range ignored |
| `defaultText` | string | `""` | Initial input text | n/a |
| `placeholder` | string | `""` | Input placeholder | n/a |
| `disabled` | bool | false | No input, no popup | n/a |
| `onChange` | `(index: int) => void` | none | 1-based position of the chosen option | not called for hand edits |

## 4. Behavior rules

| Id | Rule | Reason |
|---|---|---|
| FR1 | Typing MUST edit the text and clear the chosen position. | Free text |
| FR2 | Typing a non-empty query MUST open the listbox while focus stays in the input; clearing the text MUST close it. ArrowDown in the input, or a click on the toggle, MUST open the listbox (the toggle also closes it); ArrowDown (and opening via the toggle) also moves focus into it. | Open-while-typing (`focus="first"`); combobox pattern |
| FR3 | Choosing an enabled option MUST write its label into the input, mark it chosen, call `onChange(position)` and close. | One action per choice |
| FR4 | A disabled option MUST NOT report and MUST be skipped by the arrows. | Disabled contract |
| FR5 | Escape, an outside press and a blur MUST close the popup; focus returns to where it was. | Host contract |
| FR6 | The listbox MUST be a `focusGroup="vertical"` with `typeahead`; focus enters on ArrowDown or toggle-open, not on open-while-typing. | Engine behavior |
| FR7 | A disabled ComboBox MUST NOT open and MUST report `aria-disabled`. | Disabled contract |
| FR8 | While the text was typed by hand (no option chosen), a row whose label does not contain the text, compared case-insensitively, MUST be hidden (`tsel-opt-hidden`: out of layout, focus and the a11y tree). After a choice every row shows. | Narrowing without changing positions: `onChange` and `disabledOptions` keep the positions of `options` |

States: open `tcbx-open` (accent field border), chosen `aria-selected`/`tsel-opt-on`, disabled
`aria-disabled`/`tcbx-disabled`. ORD1: disabled beats open.

## 5. Accessibility rules

| Id | Rule | Criterion |
|---|---|---|
| AR1 | The input is a `textbox` named by `label`; the toggle is a `button` named "label options" with `aria-expanded`. | 4.1.2 |
| AR2 | The popup is a `listbox` named by `label`; rows are `option`s with `aria-selected`. | 4.1.2 |
| AR3 | Focus ring on the input, toggle and rows; a 24 px minimum toggle target. | 2.4.7, 2.5.8 |

## 6. Anatomy, parts and theming

`tcbx`, `-open`, `-closed`, `-disabled`, `-enabled`; `tcbx-label` (also the shared `field-label` part);
`tcbx-field` (frame), `tcbx-input`, `tcbx-toggle`. The popup and rows are `tsel-popup`, `tsel-opt*`
from `select.css`, which must be registered with `combobox.css`. Tokens as [Select](Select.md).

## 7. Relationships

Composes `TextInput`, `SelectOption`, `Overlay`; hooks `useState`, `useRef`; requires the built-in
`OverlayService`. The overlay is anchored to the field box, so a press on the input is not outside.

## 8. Verification map

| Rule | Test | Failure signal |
|---|---|---|
| FR2, FR6, FR7, AR1, AR2 | `library_menu_select` (Overlay, TextInput, roles) | wrong IR |
| Section 6 | `library_menu_select` class coverage of `combobox.css` | unstyled class |
| FR1, FR3-FR5 | Evidence gap: headless test pending registration (`_registration/ComboBox.txt`) | wrong state |
| FR8 | `library_menu_select` (each row's `hidden` is `includes` over two `toLowerCase`), `ir_eval` (`includes`), `codegen_derived_source` | every row shows |

## 9. Current state

Partial, and run headless (see the runtime run at the end of this section).  Filtering is implemented (ADR-100): `includes` is a string method of the expression language
([ir-v1-expr.md](../ir-v1-expr.md) section 4.2), and each `SelectOption` gets `hidden` when no option is chosen
and its lowercased label does not contain the lowercased text. Rows are hidden, not removed from the list, because
`.map` bodies cannot index arrays and the position `onChange` reports (and `disabledOptions` uses) must stay the
position in `options`. The match is ASCII case-insensitive (`toLowerCase` folds ASCII only) and a substring, not a
prefix. Typing a non-empty query opens the popup without taking focus (`focus="first"`, DEC2), so narrowing shows as the user types; ArrowDown moves focus into the listbox and closing returns it. The toggle carries `aria-haspopup="listbox"`. Other gaps: no `combobox` role token (the field is a `textbox`), no `aria-activedescendant`
(while the popup is open on typing the input keeps focus and the listbox is pointer-only until ArrowDown moves in), `onChange` reports
positions only (string payloads need #1091), the popup width is a minimum, arrows wrap.

**Runtime run (`wavec_runtime_tests`).** Verified: a text input named by the label and an options toggle (`<label> options`); typing edits the text and opens nothing; ArrowDown in the input opens the listbox and focus enters it; Down roves and wraps past the disabled Hoi An to Hanoi; typeahead; choosing Hue writes it into the input and closes; Escape closes and focus returns to the toggle; typing after a choice clears `aria-selected`; an outside press closes. Open-while-typing landed with `focus="first"` (DEC2); the run above predates it.

## 10. Decisions and open questions

- DEC1 (superseded by DEC2): ArrowDown or the toggle opens, typing does not, because a popup that opens while typing would
  take focus from the input (`focus="content"` is a literal, ADR-100 did not change `focus`).
- DEC2: Open-while-typing uses `focus="first"` (`OverlayFocus::First` plus the `focusFirst()`
  handler action): opening never takes focus, ArrowDown descends explicitly.
- Open: a `combobox` role; `aria-activedescendant`.
