---
component: PinInput
family: Form Controls
tier: 3
status: partial
implementation: partial, packages/tessera-ui/PinInput.tsx and pin-input.css (pipeline-verified: library_forms_inputs forms_code_entries lowers/validates/generates; pin-input.css in library_controls_style; runtime-verified: library_pininput_runtime)
verified_by: [library_forms_inputs, library_pininput_lowering, library_pininput_runtime, library_controls_style]
---

# PinInput

## 1. Contract at a glance

| Aspect | Contract | Rules |
|---|---|---|
| Props | `label` (required), `length` 4 to 6, `mask`, `error`, `readOnly`, `disabled`, `numeric`, `defaultValue`, `onChange`, `onComplete` | FR1 to FR9 |
| Behavior | one-character cells, focus moves with typing and keys, paste distributes a whole code | FR1 to FR9 |
| Accessibility | a `group` of `textbox` cells | AR1 to AR3 |
| Themeability | parts `tpin`, `tpin-row`, `tpin-cell`, `tpin-input`, `tpin-error` | none |

## 2. Intent and ownership

`PinInput` enters a short code one character per cell. The subset cannot loop a count, so every cell is its own input; a string can be split byte by byte with `.slice()`, which is how the default value and paste distribution work.

- **Owns:** the cell values, focus movement between cells, paste distribution, the invalid look.
- **Does not own:** the caller reads the code through a `bind::` member (a string is not a callback payload); validation of the characters is the caller's.

## 3. Public concepts

| Concept | Closed values or type | Default | Meaning | Invalid value |
|---|---|---|---|---|
| `label` | string | required | group name; cells are "<label> digit n" | n/a |
| `length` | int 4 to 6 | 6 | cells drawn | below 4 draws 4, above 6 draws 6 |
| `mask` | bool | false | secure cells | n/a |
| `error` | string | "" | message below the row, invalid look | n/a |
| `readOnly`, `disabled` | bool | false | apply to every cell | n/a |
| `numeric` | bool | false | only digit bytes are accepted or distributed | n/a |
| `defaultValue` | string | "" | seeds the cells at construction, one byte per cell | bytes beyond the drawn cells are not shown |
| `onChange` | () => void | none | after each cell edit (once per paste distribution) | n/a |
| `onComplete` | () => void | none | an edit left every drawn cell filled | n/a |

## 4. Behavior rules

| Id | Rule | Reason |
|---|---|---|
| FR1 | Each cell MUST hold at most one byte (`maxLength` 1); seeding and paste split strings by byte, the same `string_slice` rule the IR evaluator uses. | Single-character cells; an ASCII code seeds and pastes exactly, a multi-byte character splits into raw bytes across cells. |
| FR2 | A non-empty edit MUST move focus to the next drawn cell. | Typing flow. |
| FR3 | Backspace in an empty cell MUST clear the previous cell and focus it; ArrowLeft and ArrowRight MUST move focus. | Correction flow. |
| FR4 | `onComplete` MUST fire only when every drawn cell is non-empty after the edit. | Completion signal. |
| FR5 | A `disabled` PinInput MUST take no focus or input. | Disabled contract. |
| FR6 | A non-empty `error` MUST render its text. | Color is not the only signal. |
| FR7 | `defaultValue` MUST seed the cells at construction and MUST NOT fire `onChange` or `onComplete`. | An initial value is not an edit. |
| FR8 | Ctrl/Cmd+V on a cell MUST distribute the clipboard text from that cell onward through `useClipboardRead`, moving focus past the last filled cell; a failed read MUST distribute nothing and fire no callbacks. With `numeric`, only digit bytes collected from the first six bytes of the paste are distributed. `readOnly` and `disabled` MUST NOT paste. | Paste of a whole code. |
| FR9 | A multi-character text commit (`EditText`, an IME commit) MUST distribute from the committing cell the same way. | The same code arriving as text. |

| State | Carried by | Painted by |
|---|---|---|
| invalid | `tpin-invalid` plus the error text | danger border |
| disabled | `aria-disabled`, `tpin-disabled` | `--opacity-disabled` |
| focus-visible | `:focus-visible` on the input | `--focus-ring` outline at `--focus-ring-width`/`--focus-ring-offset` |

- ORD1: disabled wins over readOnly.
- PR1: no allocation on the hot path beyond the handler's own state writes; the pointer and key handlers are pure setter and callback sequences.

## 5. Accessibility rules

| Id | Rule | Criterion |
|---|---|---|
| AR1 | The container MUST be a `group` named by `label`; each cell a `textbox` named "<label> digit n". | 4.1.2 |
| AR2 | Keyboard: typing, Backspace, arrows and paste as FR2, FR3 and FR8; Tab also moves cell to cell. | 2.1.1 |
| AR3 | The error is text, shown below the row. | 1.4.1, 3.3.1 |

## 6. Anatomy, parts and theming

| Part | Mapping | Notes |
|---|---|---|
| tpin | target | root column |
| tpin-row | target | cell row |
| tpin-cell | target | cell wrapper (key handler) |
| tpin-input | target | the input |
| tpin-error | target | error text, also `field-status` |

- **Attributes:** `role="group"`, `aria-label` on the cells, `aria-disabled`.
- **Variables:** none.
- **Theme keys:** `base`, `disabled`.
- **Tokens read:** `--border-strong`, `--surface`, `--on-surface`, `--danger`, `--focus-ring`, `--radius-md`, `--border-width`, `--control-height`, `--space-*`, `--font-*`.

## 7. Relationships

Pattern of `TextField`. Hooks: `useState`, `useRef`, `useClipboardRead`, `useEffect`.

## 8. Verification map

PinInput lowers with its page in `library_forms_inputs` (forms_code_entries: state cells, TextInputs, group role; the contract probe pins the six `string_slice` seeds, no `slice_list`, and the `clipboard_read` behavior) and `pin-input.css` is in `library_controls_style`. The runtime is exercised by `library_pininput_runtime` over the committed goldens from `library_pininput_lowering`: seeding without callbacks, Ctrl+V distribution with one `onChange` and one `onComplete`, the numeric digit filter, `EditText` distribution, and the disabled no-paste case. The gallery/headless expectations in `_registration/PinInput.txt` are not yet run end to end.

## 9. Current state

Verified through the pipeline (lowers, validates, generates C++) and exercised headless by `library_pininput_runtime`: typing focus flow, seeding, paste and completion are covered there. Gaps: the `inputMode="numeric"` keyboard hint needs a conditional enum literal (schema `ValueKind::Literal`); no `autoFocus` (the `TextInput` element has no `autoFocus` prop in the schema — it is a `View`/`Text` prop); the numeric paste scan collects digits from the first six bytes of the pasted text only, so a digit past a separator-heavy prefix can fall outside the window. The wrapper `onKeyDown` handlers (arrows, Backspace) stay on the cell wrapper Views as before; key bindings are Target-only in the scene graph, so those handlers do not currently receive keys pressed on the focused cell input — the paste chord handler sits on the `TextInput` itself for that reason.

## 10. Decisions and open questions

- DEC1: six fixed state cells instead of a list, because the subset has no count loop.
- DEC2: `defaultValue`, paste distribution and `EditText` distribution all split by byte (`string_slice`), the documented byte contract; there is no code-point split.
- DEC3: paste distribution runs in an effect (setters and focus only); a second effect fires `onChange`/`onComplete` from the resulting cells, gated by the distribution flag so callbacks fire once.
