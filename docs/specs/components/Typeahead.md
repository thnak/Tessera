# Typeahead

The search-as-you-type result picker, written against the [template](_template.md). It is [ComboBox](ComboBox.md) with the parts a result picker adds. The catalogue row ([form-controls](../../design/component-catalogue/form-controls.md)) names the engine contract `useListFocus` typeahead ([use-list-focus-v1](../use-list-focus-v1.md)), which is the popup's `typeahead` attribute here.

```text
---
component: Typeahead
family: Form Controls
tier: 5
status: implemented (open-while-typing)
implementation: partial (packages/tessera-ui/Typeahead.tsx, typeahead.css; rows and popup from select.css)
verified_by: [library_forms_inputs, gallery_choices_runtime]
---
```

## 1. Contract at a glance

| Aspect | Contract | Rules |
|---|---|---|
| Props | `label`, `options`, `groups`, `disabledOptions`, `defaultText`, `placeholder`, `emptyText`, `clearLabel`, `loading`, `disabled`, `onChange`, `onQueryChange`, `onClear` | section 3 |
| Behavior | Text filters the list on an overlay popup; choosing writes the label into the input | FR1 to FR7 |
| Accessibility | `textbox`, `listbox` popup, `button` clear, `status` empty | AR1 to AR5 |
| Theming | Parts `ttyp*`; `typeahead.css`, `select.css` | section 6 |
| Compatibility | Prop names, the 1-based `onChange` position, classes | AV1 |

## 2. Intent and ownership

A field where the user searches a result list. It owns the text, the chosen position, the open state, the loading spinner, the clear button and the empty state.

- **Owns:** Text, chosen position, open state, filtering, empty state.
- **Does not own:** Placement and dismissal (the overlay host), the results data, its grouping and async loading (the caller sets `options`, `groups` and `loading`).

## 3. Public concepts

| Concept | Closed values or type | Default | Meaning | Invalid value |
|---|---|---|---|---|
| `label` | text | required | Visible label, input name, listbox name | Compile error when missing |
| `options` | `string[]` | `[]` | The results | n/a |
| `groups` | `string[]` | `[]` | Group name of result i (`groups[i]`, ADR-134), parallel to `options`; results of one group are adjacent | A missing or empty entry is ungrouped |
| `disabledOptions` | `int[]` | `[]` | 1-based positions that cannot be chosen | Out of range ignored |
| `defaultText` | string | `""` | Initial input text | n/a |
| `placeholder` | string | `""` | Placeholder | n/a |
| `emptyText` | text | `"No results"` | Shown when no row matches | n/a |
| `clearLabel` | text | `"Clear"` | Name of the clear button | n/a |
| `loading` | bool | false | Shows a Spinner in the end lane | n/a |
| `disabled` | bool | false | No input, no popup | n/a |
| `onChange` | `(index: int) => void` | none | 1-based position of the chosen result; not called for hand edits | n/a |
| `onQueryChange` | `(query: string) => void` | none | The text the user typed, and `""` after the clear button; a chosen row is not a query | n/a |
| `onClear` | `() => void` | none | The clear button | n/a |

## 4. Behavior rules

| Id | Rule | Reason |
|---|---|---|
| FR1 | Typing MUST edit the text and clear the chosen position. | Free search text. |
| FR2 | Typing a non-empty query MUST open the listbox while focus stays in the input; clearing the text MUST close it. ArrowDown in the input MUST open the listbox (when closed) and move focus into it. | Open-while-typing (`focus="first"`); combobox pattern. |
| FR3 | While no result is chosen, a row whose label does not contain the text (case-insensitive `includes`) MUST be hidden (`tsel-opt-hidden`). | Narrowing keeps positions (ADR-100). |
| FR4 | Choosing an enabled row MUST write its label into the input, call `onChange(position)` once and close. | One action per choice. |
| FR5 | When no row matches and no result is chosen, the popup MUST show `emptyText`. | An empty list must say why. |
| FR6 | The clear button MUST empty the text and the choice, close the popup and call `onClear`; it MUST show only when the text is non-empty and the field enabled. | Clearing is explicit. |
| FR7 | The listbox MUST be a `focusGroup="vertical"` with `typeahead`; a disabled row MUST be skipped. | Engine behavior; disabled contract. |
| FR8 | Every edit of the text MUST call `onQueryChange(text)` once, and the clear button `onQueryChange("")`. | The caller loads `options` for the query. |
| AV1 | A theme may restyle the field, spinner and empty line; it may not drop the empty state. | The empty state is behavior. |
| PR1 | The component MUST NOT allocate or relayout the surrounding page per keystroke or per repaint beyond its own subtree. | A form of many fields must stay cheap. |

| State | Carried by | Painted by |
|---|---|---|
| open | `ttyp-open` | `typeahead.css` |
| chosen | `ttyp-chosen`, `aria-selected` on the row | `typeahead.css`, `select.css` |
| loading | Spinner in the end lane | `spinner.css` |
| disabled | `ttyp-disabled`, `aria-disabled` | `typeahead.css` |

ORD1: disabled beats open and loading.

## 5. Accessibility rules

| Id | Rule | Criterion |
|---|---|---|
| AR1 | The input is a `textbox` named by `label` with `aria-haspopup="listbox"` and `aria-expanded`. | 4.1.2 |
| AR2 | The popup is a `listbox` named by `label`; rows are `option`s. | 4.1.2 |
| AR3 | The clear control is a `button` named `clearLabel`. | 4.1.2 |
| AR4 | The Spinner is a `progressbar` named "Loading"; the empty state is a `status` text. | 4.1.3 |
| AR5 | Escape, an outside press and a blur MUST close the popup and return focus. While the popup is open on typing the input keeps focus (no `aria-activedescendant`); ArrowDown moves focus into the listbox, and closing then returns it. | 2.1.2, 4.1.2 |

## 6. Anatomy, parts and theming

| Part | Mapping | Notes |
|---|---|---|
| `label` | target | Shared `field-label` part |
| `field` | target | `ttyp-field` |
| `input` | target | `ttyp-input` |
| `spinner` | delegatesTo Spinner | End lane |
| `clear` | target | `ttyp-clear` |
| `popup` | delegatesTo Select | `tsel-popup` |
| `row` | delegatesTo SelectOption | `tsel-opt` |
| `empty` | target | `ttyp-empty` |
| `selectedToken` | none | `unsettled`: the chosen label is shown as the input text (`ttyp-chosen` tints the field); a separate token is a follow-up |
| `groupHeading` | none | `reachability-gap`: grouped results need a record-typed list (section 9) |

- **Attributes:** `aria-label`, `aria-haspopup`, `aria-expanded`, `aria-disabled`, `role=status`.
- **Variables:** none; the sheet reads role tokens only.
- **Theme keys:** `base` and the state classes of section 4.
- **Tokens read:** `--surface`, `--surface-raised`, `--surface-hover`, `--on-surface`, `--on-surface-muted`, `--border-strong`, `--border-width`, `--accent`, `--danger`, `--focus-ring`, `--radius-md`, `--control-height`, `--control-height-compact`, `--control-padding-x`, `--space-*`, the font tokens.

## 7. Relationships

- **Composes:** `SelectOption`, `Spinner`, the `Overlay` intrinsic (ADR-081, needs the window's `OverlayService`).
- **Hooks:** `useState`, `useRef`.
- **Families:** Form Controls, beside `ComboBox` and `Select`.

## 8. Verification map

| Rule | Test | States | Failure signal |
|---|---|---|---|
| FR1 to FR7, AR1 to AR5 (structure, roles, classes) | `library_forms_inputs` (lowers, validates, generates; the sheet styles every class) | rest | Lowering error, an unstyled class, a color literal |
| FR2, FR4, FR8 | `gallery_choices_runtime` (`test_typeahead_query`: typing, a keyboard choice, the clear button) | a missing or extra query report |
| Interaction rules | Headless expectations in `packages/tessera-ui/_registration/Typeahead.txt` section (c); evidence gap until a runtime test is registered | all | Wrong role, focus or callback |
| AV1, PR1 | Evidence gap: no golden or repaint probe | all | Unreadable theme, parent relayout |

## 9. Current state

Implemented, including open-while-typing. The popup is an `<Overlay focus="first">` (`OverlayFocus::First`): opening it takes no focus, so a non-empty query opens the listbox while the user keeps typing in the input, and clearing the text closes it. ArrowDown in the input opens the popup when closed and calls `focusFirst()`, which descends into the listbox subtree (a request made on the open edge stays pending on the entry and resolves at the host's per-frame `apply_focus`); closing while focus is in the listbox returns it to the input. There is no `aria-activedescendant`: while the popup is open on typing the input keeps focus and the listbox is pointer-only until ArrowDown moves in.

**Blocked capabilities.** A separate selected token needs a typed slot. Result group headings are built: a `ttyp-group` heading is drawn above the first result of each run of equal non-empty `groups[i]` and hides while the text matches no result of the run (list indexing, ADR-134).

## 10. Decisions and open questions

- **DEC1:** Built on the ComboBox engine contract, not a second popup path.
- **DEC2:** Open-while-typing uses `focus="first"` (`OverlayFocus::First` plus the `focusFirst()` handler action): opening never takes focus, ArrowDown descends explicitly. `aria-activedescendant` stays open.
