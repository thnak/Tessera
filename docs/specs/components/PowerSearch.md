# PowerSearch (and PowerSearchToken)

```text
---
component: PowerSearch (and PowerSearchToken)
family: Form Controls
tier: 5
status: implemented-pending-verification (end content and typed filter editor blocked)
implementation: partial, packages/tessera-ui/PowerSearch.tsx, PowerSearchToken.tsx, powersearch.css
verified_by: [library_form_selectors (lowering, validation, codegen, class coverage)]
---
```

The token-based filter bar of the tier-5 catalogue ([form-controls](../../design/component-catalogue/form-controls.md)).

## 1. Contract at a glance

| Aspect | Contract | Rules |
|---|---|---|
| Props | `label`, `fields`, `placeholder`, `clearLabel`, `disabled`, `sheet`, `onChange` | section 3 |
| Behavior | Enter commits the input as a token; a token can be edited or removed; Clear all empties | FR1 to FR6 |
| Accessibility | `group`, a `list` of `listitem` tokens, a `textbox`, named buttons, a polite count | AR1 to AR3 |

## 2. Intent and ownership

A single bar for composing several filters ("status:open owner:me"). Not a single search box
([SearchInput](SearchInput.md)) and not a suggestions popup ([ComboBox](ComboBox.md)).

- **Owns:** the token list, the input text, the token edit and remove, and Clear all.
- **Does not own:** what a token means (the caller parses it), and result lists.

## 3. Public concepts

| Concept | Closed values or type | Default | Meaning | Invalid value |
|---|---|---|---|---|
| `label` | string | required | Name of the group, the list and the input | n/a |
| `fields` | `string[]` | `[]` | Suggested filter names; each button prefills "<field>:" | n/a |
| `placeholder` | string | `"Search or add a filter"` | Input placeholder | n/a |
| `clearLabel` | string | `"Clear all"` | Name of the clear button | n/a |
| `disabled` | bool | false | No input, no token action | n/a |
| `sheet` | bool | false | Touch layout: collapse the bar to a trigger that opens the input and tokens in a modal bottom sheet; chosen by the caller | n/a |
| `onChange` | `(count: int) => void` | none | The token count after a change | n/a |

## 4. Behavior rules

| Id | Rule | Reason |
|---|---|---|
| FR1 | Enter in the input with non-empty text MUST append the text as a token, clear the input and report the new count. | Commit a filter. |
| FR2 | Enter with empty text MUST do nothing. | An empty filter is noise. |
| FR3 | A token's main button MUST move its text back into the input and remove the token (the filter editor). | Edit in place. |
| FR4 | A token's remove button MUST remove only that token. | Direct removal. |
| FR5 | Clear all MUST show only while a token exists, empty the list and report 0. | Nothing to clear is not a control. |
| FR6 | A field button MUST set the input to "<field>:" without committing. | Guided entry. |
| FR7 | With `sheet`, the bar MUST show a trigger named by `label` whose summary is `placeholder` while empty and "<n> filters" otherwise; opening mounts the same token field, input, field buttons and count in a modal bottom sheet (`<Overlay layer="modal" side="bottom">`) under a heading, and the inline bar MUST NOT mount. | Touch access to the same filters. |
| AV1 | A theme may restyle the field, tokens and buttons; it may not change the commit-on-Enter rule or the 24 px target. | Interaction is portable. |

States: disabled `aria-disabled`/`tps-disabled`. ORD1: `disabled` beats every action.

## 5. Accessibility rules

| Id | Rule | Criterion |
|---|---|---|
| AR1 | The bar is a `group` named by `label`; tokens are `listitem`s of a `list`; the input is a `textbox` named by `label`; with `sheet` the trigger is a `button` with `aria-haspopup="dialog"` and the sheet is a `region` named by `label`. | 4.1.2 |
| AR2 | A token's buttons are named "Edit <text>" and "Remove <text>"; a field button is "Filter by <field>". | 2.5.3 |
| AR3 | The count ("<n> filters") is a polite live region; focus ring and 24 px targets; the filter is text, never colour alone. | 4.1.3, 2.4.7, 2.5.8 |

## 6. Anatomy, parts and theming

| Part | Mapping | Notes |
|---|---|---|
| `tps-label` | inherits | Label (also the shared `field-label` part). |
| `tps-field`, `tps-tokens`, `tps-input` | target | Frame, token row, input. |
| `tps-token*` | delegatesTo PowerSearchToken | Pill, main and remove buttons. |
| `tps-fields`, `tps-field-btn` | target | Suggested field buttons. |
| `tps-clear`, `tps-status` | target | Clear all and the live count. |
| `tps-bar` | inherits | Inline bar wrapper (non-sheet). |
| `tps-sheet-trigger`, `tps-value`, `tps-placeholder`, `tps-chevron` | target | Sheet trigger, summary, empty summary and indicator. |
| `tps-sheet`, `tps-sheet-heading` | reachable | Modal bottom sheet and heading (mounted in the modal layer). |

Tokens read: `--surface`, `--surface-raised`, `--on-surface`, `--on-surface-muted`, `--border-strong`, `--control-height-compact`, `--radius-lg`, `--space-*`, focus tokens.

## 7. Relationships

Composes `PowerSearchToken`, `TextInput`, `Overlay`; hooks `useState`; needs the built-in `OverlayService` for the `sheet` variant.

## 8. Verification map

| Rule | Test | Failure signal |
|---|---|---|
| AR1 | `library_form_selectors` (group role, text input, `string[]` state lowers and generates) | wrong IR |
| FR7 | `library_form_selectors` (modal-layer Overlay, bottom side, no anchor, region child, `sheet` bool prop) and `gallery_wavec_runtime` (sheet trigger opens the modal sheet and filters work) | sheet does not open |
| Section 6 | `library_form_selectors` class coverage of `powersearch.css` | unstyled class |
| FR1 to FR6, AR2, AR3 | Evidence gap: headless test not written | wrong state |

## 9. Current state

Implemented, not yet run headless as a standalone page; the `sheet` variant is covered headless through the gallery. Gaps:

- **End content is blocked.** An optional trailing slot is not built to avoid an untested `Children` path.
- **Filter editor is the input.** The catalogue's popup filter editor (field, operator, value pickers) is not built: it needs a typed filter model, and a token is one string. A record token list could now be read and rebuilt by index (ADR-134: `tokens[i].op`, `[...tokens.slice(0, i), next, ...tokens.slice(i + 1)]`); the field, operator and value pickers are the missing part.
- **The token texts are not readable by the caller**, only the count (#1091); a caller that needs them uses a custom element or waits for `callback<string>`.
- **No seed from a prop.** The token list starts empty; a `string[]` state initial can be a list-valued expression now, but there is no `defaultValue` prop.
- **No automatic sheet selection.** `sheet` is chosen by the caller.

## 10. Decisions and open questions

- DEC1: tokens are strings ("field:value"), so add, edit and remove are spread and `filter` over a `string[]`.
- Open: a record token (`field`, `op`, `value`) once a list can be updated by key.
