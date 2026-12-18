# PowerSearch (and PowerSearchToken)

```text
---
component: PowerSearch (and PowerSearchToken)
family: Form Controls
tier: 5
status: implemented-pending-verification
implementation: partial, packages/tessera-ui/PowerSearch.tsx, PowerSearchToken.tsx, powersearch.css
verified_by: [library_form_selectors (lowering, validation, codegen, class coverage); gallery_wavec_runtime (headless runtime)]
---
```

The token-based filter bar of the tier-5 catalogue ([form-controls](../../design/component-catalogue/form-controls.md)).

## 1. Contract at a glance

| Aspect | Contract | Rules |
|---|---|---|
| Props | `label`, `fields`, `operators`, `values`, `placeholder`, `clearLabel`, `saveLabel`, `cancelLabel`, `disabled`, `sheet`, `defaultValue`, `endContent`, `onChange` | section 3 |
| Behavior | Enter commits input text as a token; the filter editor picks field, operator and value; tokens edit or remove; Clear all empties; `endContent` trails the field | FR1 to FR10 |
| Accessibility | `group`, a `list` of `listitem` tokens, a `textbox`, named buttons, a polite count, an editor `group` | AR1 to AR4 |

## 2. Intent and ownership

A single bar for composing several filters ("status is open owner:me"). Not a single search box
([SearchInput](SearchInput.md)) and not a suggestions popup ([ComboBox](ComboBox.md)).

- **Owns:** the parallel token lists (label, field, operator, value), the raw input text, the editor
  draft, the token edit and remove, and Clear all.
- **Does not own:** what a token means for a query backend (the caller keeps its own copy of the
  count only), and result lists.

## 3. Public concepts

| Concept | Closed values or type | Default | Meaning | Invalid value |
|---|---|---|---|---|
| `label` | string | required | Name of the group, the list, the input and the editor prefix | n/a |
| `fields` | `string[]` | `[]` | Suggested filter names; quick buttons open the editor seeded with the field, and the editor's field picker lists them | n/a |
| `operators` | `string[]` | `["is"]` | Operators offered by the editor; a new filter starts with the first | empty removes the operator choice |
| `values` | `string[]` | `[]` | Value suggestions offered by the editor; the value input remains free text | n/a |
| `placeholder` | string | `"Search or add a filter"` | Input placeholder | n/a |
| `clearLabel` | string | `"Clear all"` | Name of the clear button | n/a |
| `saveLabel`, `cancelLabel` | string | `"Apply"`, `"Cancel"` | Editor button names | n/a |
| `disabled` | bool | false | No input, no token action, no editor | n/a |
| `sheet` | bool | false | Touch layout: collapse the bar to a trigger that opens the input, tokens and editor in a modal bottom sheet; chosen by the caller | n/a |
| `defaultValue` | `string[]` | `[]` | Initial token labels/values (no field or operator) | n/a |
| `endContent` | `ReactNode` (named slot) | absent | Trailing content at the end of the inline field row | empty draws nothing |
| `onChange` | `(count: int) => void` | none | The token count after a change | n/a |

## 4. Behavior rules

| Id | Rule | Reason |
|---|---|---|
| FR1 | Enter in the input with non-empty text MUST append it as an untyped token (label and value, empty field and operator), clear the input and report the new count. | Commit a raw filter. |
| FR2 | Enter with empty text MUST do nothing. | An empty filter is noise. |
| FR3 | A token's main button MUST open the filter editor prefilled with that token's field, operator and value, keeping the token in the list; Save replaces that token by index and reports the count. | Edit in place. |
| FR4 | A token's remove button MUST remove only that token (by index, including one of two duplicates), close the editor if open, and report the new count. | Direct removal. |
| FR5 | Clear all MUST show only while a token exists, empty every token list, close the editor and report 0. | Nothing to clear is not a control. |
| FR6 | A field button MUST open the editor for a new filter with that field, the first operator (empty when `operators` is empty) and an empty value, without committing. | Guided entry. |
| FR7 | With `sheet`, the bar MUST show a trigger named by `label` whose summary is `placeholder` while empty and "<n> filters" otherwise; opening mounts the same token field, input, field buttons, inline editor, end content and count in a modal bottom sheet (`<Overlay layer="modal" side="bottom">`) under a heading, and the inline bar MUST NOT mount. | Touch access to the same filters. |
| FR8 | The filter editor MUST offer the field picker (`fields`), operator picker (`operators`), a value input plus optional value picker (`values`), and Save/Cancel. Save with an empty value MUST do nothing; otherwise a new filter appends a typed token whose label is "<field> <operator> <value>" when both field and operator are set, "<field>:<value>" with a field and no operator, "<operator> <value>" with an operator and no field, or the value alone, reports its count and closes. Cancel and Escape or an outside press MUST close the editor without changing the list. | Typed filters without a record list. |
| FR9 | `endContent`, when given, MUST render at the end of the inline bar's field row; the sheet variant does not draw it (a named slot is placed once, ADR-131). | Caller-owned trailing control. |
| FR10 | At build `defaultValue` MUST seed the token labels and values (with empty field and operator) and the count; the inline editor is a declarative popup on the overlay layer anchored to the field, while the sheet editor mounts inline in the sheet. | Seed and editor placement. |
| AV1 | A theme may restyle the field, tokens, editor and buttons; it may not change the commit-on-Enter rule or the 24 px target. | Interaction is portable. |

States: disabled `aria-disabled`/`tps-disabled`. ORD1: `disabled` beats every action.

## 5. Accessibility rules

| Id | Rule | Criterion |
|---|---|---|
| AR1 | The bar is a `group` named by `label`; tokens are `listitem`s of a `list`; the input is a `textbox` named by `label`; with `sheet` the trigger is a `button` with `aria-haspopup="dialog"` and the sheet is a `region` named by `label`. | 4.1.2 |
| AR2 | A token's buttons are named "Edit <text>" and "Remove <text>"; a field button is "Filter by <field>"; a reorder-style picker is a `button` named "Field <field>", "Operator <operator>" or "Value <value>". | 2.5.3 |
| AR3 | The count ("<n> filters") is a polite live region; focus ring and 24 px targets; the filter is text, never colour alone. | 4.1.3, 2.4.7, 2.5.8 |
| AR4 | The filter editor is a `group` named "<label> filter editor"; its value input is a `textbox` named "<label> filter value"; field, operator and value pickers report `aria-pressed`; Save and Cancel are buttons named by `saveLabel` and `cancelLabel`. | 4.1.2, 1.4.1 |

## 6. Anatomy, parts and theming

| Part | Mapping | Notes |
|---|---|---|
| `tps-label` | inherits | Label (also the shared `field-label` part). |
| `tps-field`, `tps-tokens`, `tps-input` | target | Frame, token row, input. |
| `tps-token*` | delegatesTo PowerSearchToken | Pill, main and remove buttons. |
| `tps-fields`, `tps-field-btn` | target | Suggested field buttons (open the editor). |
| `tps-clear`, `tps-status` | target | Clear all and the live count. |
| `tps-editor*` | target | Editor panel, rows, labels, options, input and Save/Cancel buttons; the inline variant mounts in the overlay layer, the sheet variant inside the modal sheet. |
| `tps-end` | target | End-content wrapper in the field row. |
| `tps-bar` | inherits | Inline bar wrapper (non-sheet). |
| `tps-sheet-trigger`, `tps-value`, `tps-placeholder`, `tps-chevron` | target | Sheet trigger, summary, empty summary and indicator. |
| `tps-sheet`, `tps-sheet-heading` | reachable | Modal bottom sheet and heading (mounted in the modal layer). |

Tokens read: `--surface`, `--surface-raised`, `--on-surface`, `--on-surface-muted`, `--border-strong`, `--accent`, `--on-accent`, `--control-height-compact`, `--radius-lg`, `--space-*`, focus tokens.

## 7. Relationships

Composes `PowerSearchToken`, `TextInput`, `Overlay`; hooks `useState`, `useRef`; needs the built-in `OverlayService` for the inline editor and the `sheet` variant.

## 8. Verification map

| Rule | Test | Failure signal |
|---|---|---|
| AR1 | `library_form_selectors` (group role, text input, list state lowers and generates) | wrong IR |
| FR7 | `library_form_selectors` (modal-layer Overlay, bottom side, no anchor, region child, `sheet` bool prop) and `gallery_wavec_runtime` (`test_powersearch_sheet`: sheet trigger opens, filters work, editor mounts inside the sheet) | sheet does not open |
| FR1 to FR6, FR8, FR9, AR2 to AR4 | `gallery_wavec_runtime` (`test_powersearch_editor`: seed, typed field/operator/value replace, new filter, empty value no-op, Cancel, Escape, raw Enter, end content; `test_powersearch_sheet`) | wrong filter state |
| FR10 | `gallery_wavec_runtime` (`test_powersearch_editor` and `test_powersearch_sheet`) | wrong seed or overlay |
| Section 6 | `library_form_selectors` class coverage of `powersearch.css` | unstyled class |

## 9. Current state

Implemented and run headless through the gallery (`test_powersearch_editor`,
`test_powersearch_sheet`): seed tokens, raw Enter, typed filter editor with field/operator/value
pickers and Save/Cancel, remove by index, Clear all, end-content slot, inline overlay editor and the
sheet variant. Gaps:

- **The token texts are not readable by the caller**, and there is no controlled token list (#1091);
  the caller learns the count through `onChange`.
- **The token model is parallel scalar lists** (label, field, operator, value), not a record list:
  the subset has no object literal inside a list-typed setter yet.
- **No automatic sheet selection and no end content in the sheet.** `sheet` is chosen by the
  caller; `endContent` renders only in the inline field because a named slot is placed once
  (ADR-131).

## 10. Decisions and open questions

- DEC1: tokens are stored as four parallel `string[]` states (label, field, operator, value), so
  every add, replace and remove uses spread and `slice` by index and no record-list update is needed.
- DEC2: the inline filter editor is a declarative overlay-layer popup anchored to the field; inside
  the sheet the same editor mounts inline because the sheet is already modal.
- DEC3: `endContent` is a named `ReactNode` slot (`{endContent && ...}`), the same pattern as
  Layout's named slots (ADR-131); it is placed once, in the inline field, so the sheet variant does
  not repeat it.
- Open: a record token list once a list can be updated by index; a controlled value; automatic
  sheet selection; an end-content placement inside the sheet (one named slot cannot be placed in
  two exclusive branches).
