# Tokenizer

The multi-value token entry, written against the [template](_template.md): removable token chips, a search input and a suggestion dropdown, following the catalogue row in [form-controls](../../design/component-catalogue/form-controls.md).

```text
---
component: Tokenizer
family: Form Controls
tier: 5
status: implemented
implementation: partial (packages/tessera-ui/Tokenizer.tsx, TokenizerToken.tsx, tokenizer.css; rows and popup from select.css)
verified_by: [library_forms_inputs, gallery_choices_runtime]
---
```

## 1. Contract at a glance

| Aspect | Contract | Rules |
|---|---|---|
| Props | `label`, `tokens`, `suggestions`, `placeholder`, `removeLabel`, `clearLabel`, `loading`, `disabled`, `endContent`, `onAdd`, `onCreate`, `onQueryChange`, `onRemove`, `onClear` | section 3 |
| Behavior | Controlled tokens; choosing a suggestion reports its position | FR1 to FR6 |
| Accessibility | `group` of tokens, `textbox`, `listbox`, `button`s | AR1 to AR4 |
| Theming | Parts `ttk*`; `tokenizer.css`, `select.css` | section 6 |
| Compatibility | Prop names, 1-based positions, classes | AV1 |

## 2. Intent and ownership

A field that collects several values as chips. The caller owns the data, so the component reports what the user chose, not a new list.

- **Owns:** The input text, the open state, the filtering of suggestions, the layout of tokens and input.
- **Does not own:** The token list and suggestions (the caller), turning free text into a token (the caller, from `onCreate`), placement and dismissal (the overlay host).

## 3. Public concepts

| Concept | Closed values or type | Default | Meaning | Invalid value |
|---|---|---|---|---|
| `label` | text | required | Visible label and names | Compile error when missing |
| `tokens` | `string[]` | `[]` | The current tokens | n/a |
| `suggestions` | `string[]` | `[]` | The dropdown rows; the caller excludes the used ones | n/a |
| `placeholder` | string | `""` | Input placeholder | n/a |
| `removeLabel` | text | `"Remove"` | Prefix of each remove button name ("Remove Bug") | n/a |
| `clearLabel` | text | `"Clear all"` | Clear-all button name | n/a |
| `loading` | bool | false | Spinner in the end lane | n/a |
| `disabled` | bool | false | No input, no remove, no popup | n/a |
| `endContent` | `ReactNode` | none | Named slot after the clear button (ADR-131) | n/a |
| `onAdd` | `(index: int) => void` | none | 1-based position of the chosen suggestion | n/a |
| `onCreate` | `(text: string) => void` | none | Enter in a non-empty input made a free-text token; unset, Enter does nothing | n/a |
| `onQueryChange` | `(query: string) => void` | none | The typed text, and `""` once a token is taken | n/a |
| `onRemove` | `(index: int) => void` | none | 1-based position of the removed token | n/a |
| `onClear` | `() => void` | none | Clear all | n/a |

## 4. Behavior rules

| Id | Rule | Reason |
|---|---|---|
| FR1 | Each token MUST render as a chip with its own remove button; the remove MUST call `onRemove(position)`. | The caller applies it to its list. |
| FR2 | ArrowDown in the input MUST open the suggestion listbox; focus moves into it. | Combobox pattern. |
| FR3 | A suggestion not containing the typed text (case-insensitive) MUST be hidden, keeping positions. | ADR-100. |
| FR4 | Choosing a suggestion MUST clear the text, close the popup and call `onAdd(position)`. | One action per choice. |
| FR5 | Clear-all MUST show only when there is at least one token and the field is enabled, and MUST call `onClear`. | Destructive control stays hidden when useless. |
| FR6 | A disabled Tokenizer MUST NOT open, edit or remove. | Disabled contract. |
| FR11 | With `onCreate`, Enter in a non-empty, enabled input MUST call it with the text, empty the input and close the popup. | Free-text tokens. |
| FR12 | Every edit of the text MUST call `onQueryChange(text)`; taking a token MUST call `onQueryChange("")`. | The caller loads `suggestions` for the query. |
| FR7 | Backspace in an empty, enabled input with tokens MUST call `onRemove` with the last position. | Keyboard removal without leaving the field. |
| AV1 | A theme may restyle the chips and field; token wrapping is part of the contract. | Many tokens must stay reachable. |
| PR1 | The component MUST NOT allocate or relayout the surrounding page per keystroke or per repaint beyond its own subtree. | A form of many fields must stay cheap. |

| State | Carried by | Painted by |
|---|---|---|
| open | `ttk-open` | `tokenizer.css` |
| disabled | `ttk-disabled`, `aria-disabled` | `tokenizer.css` |
| loading | Spinner in the end lane | `spinner.css` |

ORD1: disabled beats open.

## 5. Accessibility rules

| Id | Rule | Criterion |
|---|---|---|
| AR1 | The token row is a `group` named `label`; the input is a `textbox` with `aria-haspopup="listbox"`. | 4.1.2 |
| AR2 | Each remove control is a `button` named "<removeLabel> <token>". | 2.5.3 |
| AR3 | The popup is a `listbox`; Escape, an outside press and a blur close it. | 2.1.2 |
| AR4 | Clear-all is a `button` named `clearLabel`. | 4.1.2 |

## 6. Anatomy, parts and theming

| Part | Mapping | Notes |
|---|---|---|
| `label` | target | Shared `field-label` part |
| `field` | target | `ttk-field` |
| `tokenChips` | target | `ttk-tokens`, `ttk-token`, `ttk-token-label`, `ttk-token-remove` |
| `searchInput` | target | `ttk-input` |
| `dropdown` | delegatesTo Select | `tsel-popup`, `tsel-opt` |
| `spinner` | delegatesTo Spinner | End lane |
| `endContent` | target | `ttk-end`, the caller's `endContent` slot |
| `clearButton` | target | `ttk-clear` |
| `statusIcon` | none | `reachability-gap`: no status-icon slot in the family yet |

- **Attributes:** `aria-label`, `aria-haspopup`, `aria-expanded`, `aria-disabled`.
- **Variables:** none; the sheet reads role tokens only.
- **Theme keys:** `base` and the state classes of section 4.
- **Tokens read:** `--surface`, `--surface-raised`, `--surface-hover`, `--on-surface`, `--on-surface-muted`, `--border-strong`, `--border-width`, `--accent`, `--danger`, `--focus-ring`, `--radius-md`, `--control-height`, `--control-height-compact`, `--control-padding-x`, `--space-*`, the font tokens.

## 7. Relationships

- **Composes:** `TokenizerToken`, `SelectOption`, `Spinner`, the `Overlay` intrinsic (ADR-081, needs `OverlayService`).
- **Hooks:** `useState`, `useRef`.
- **Families:** Form Controls, beside `Typeahead`, `ComboBox` and `Chip`.

## 8. Verification map

| Rule | Test | States | Failure signal |
|---|---|---|---|
| FR1 to FR6, AR1 to AR4 (structure, roles, classes) | `library_forms_inputs` (lowers, validates, generates; the sheet styles every class) | rest | Lowering error, an unstyled class, a color literal |
| FR1, FR7, `endContent` | `gallery_catalogue_runtime` (fields page); `gallery_golden_fields_*` pin the look | rest, typed text, empty text | A token removed while text is typed, or not removed when empty |
| FR11, FR12 | `gallery_choices_runtime` (`test_tokenizer_create`: empty Enter, typed Enter, pointer remove) | no token, or a token from empty text |
| Other interaction rules | Headless expectations in `packages/tessera-ui/_registration/Tokenizer.txt` section (c); evidence gap until a runtime test is registered | all | Wrong role, focus or callback |
| AV1, PR1 | Evidence gap: no golden or repaint probe | all | Unreadable theme, parent relayout |

## 9. Current state

Implemented: suggestion tokens, free-text tokens (`onCreate`), the query callback, the `endContent` slot
and Backspace removal of the last token. The text is not trimmed; the caller does that if it wants to.

## 10. Decisions and open questions

- **DEC1:** Controlled, because tokens are the caller's data.
- **DEC2:** Remove is a separate button per token (as in Chip), not a nested control.
- **DEC3:** `onCreate` is opt-in: without it Enter keeps the typed text.
