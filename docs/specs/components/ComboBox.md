# ComboBox

```text
---
component: ComboBox
family: Form Controls
tier: 5
status: partial (filtering blocked)
implementation: partial, packages/tessera-ui/ComboBox.tsx, combobox.css (rows and popup from select.css)
verified_by: [library_menu_select (lowering, validation, codegen, class coverage); combobox_headless (pending registration)]
---
```

## 1. Contract at a glance

| Aspect | Contract | Rules |
|---|---|---|
| Props | `label`, `options`, `disabledOptions`, `defaultText`, `placeholder`, `disabled`, `onChange` | FR1-FR7 |
| Behavior | A text input with a listbox of suggestions on the overlay host; choosing writes the label into the input | FR1-FR5 |
| Accessibility | `textbox` input, `button` toggle, `listbox` popup | AR1-AR3 |
| Filtering | **Blocked**: the language has no string match | section 9 |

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
| FR2 | ArrowDown in the input, or a click on the toggle, MUST open the listbox (the toggle also closes it). | Combobox pattern |
| FR3 | Choosing an enabled option MUST write its label into the input, mark it chosen, call `onChange(position)` and close. | One action per choice |
| FR4 | A disabled option MUST NOT report and MUST be skipped by the arrows. | Disabled contract |
| FR5 | Escape, an outside press and a blur MUST close the popup; focus returns to where it was. | Host contract |
| FR6 | The listbox MUST be a `focusGroup="vertical"` with `typeahead`; focus enters on open. | Engine behavior |
| FR7 | A disabled ComboBox MUST NOT open and MUST report `aria-disabled`. | Disabled contract |
| FR8 (not met) | The list SHOULD narrow to the options matching the typed text. | Blocked, section 9 |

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
| FR8 | Not met: blocker | popup does not narrow |

## 9. Current state

Partial. **Blocker: no filtering.** Narrowing needs a string predicate in the expression language
(`startsWith` or `includes`; listed open in [ir-v1-expr.md](../ir-v1-expr.md) section 14), and
`.map` bodies cannot index arrays. Once a predicate exists, the change is one expression: wrap each
row in `style={{ display: matches ? "flex" : "none" }}` (a hidden row leaves layout, focus and the a11y
tree). Other gaps: no `combobox` role token (the field is a `textbox`), no `aria-activedescendant`
(focus moves into the listbox, so the input loses it while the list is open), `onChange` reports
positions only (string payloads need #1091), the popup width is a minimum, arrows wrap.

## 10. Decisions and open questions

- DEC1: ArrowDown or the toggle opens, typing does not, because a popup that opens while typing would
  take focus from the input (`focus="content"` is a literal) and there is no filtering to justify it yet.
- Open: a string predicate; a `combobox` role; `aria-activedescendant`.
