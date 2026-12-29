# ListInput

The editable list of records, written against the [template](_template.md). The catalogue lists it as a `lab` component ([form-controls](../../design/component-catalogue/form-controls.md)): label and description, record fields, remove action, reorder handle, empty state, add action and validation messages.

```text
---
component: ListInput
family: Form Controls
tier: 3
status: partial (multi-field records and drag reorder blocked)
implementation: partial (packages/tessera-ui/ListInput.tsx, ListInputRow.tsx, list-input.css)
verified_by: [library_forms_inputs, gallery_choices_runtime]
---
```

## 1. Contract at a glance

| Aspect | Contract | Rules |
|---|---|---|
| Props | `label`, `description`, `items`, `itemLabel`, `addLabel`, `emptyText`, `error`, `max`, `disabled`, `onAdd`, `onEdit`, `onRemove`, `onMoveUp`, `onMoveDown` | section 3 |
| Behavior | Controlled list of one-field records with add, remove and reorder | FR1 to FR7 |
| Accessibility | `group`, `textbox` rows, named `button`s | AR1 to AR4 |
| Theming | Parts `tlinp*`; `list-input.css` | section 6 |
| Compatibility | Prop names, 1-based positions, classes | AV1 |

## 2. Intent and ownership

Settings such as a list of hosts or tags are a list of records the user edits in place. The caller owns the list; the component renders rows and reports each action.

- **Owns:** Row layout, the per-row actions, the empty state, the Add action and `max`.
- **Does not own:** The list data and applying an action (the caller), reading the edited text (a `bind::` member), validation (the caller sets `error`).

## 3. Public concepts

| Concept | Closed values or type | Default | Meaning | Invalid value |
|---|---|---|---|---|
| `label` | text | required | Group name and visible label | Compile error when missing |
| `description` | text | `""` | Muted help below the label | n/a |
| `items` | `string[]` | `[]` | The field text of each record | n/a |
| `itemLabel` | text | `"Item"` | Row name prefix ("Item 2") | n/a |
| `addLabel` | text | `"Add item"` | Add button text and name | n/a |
| `emptyText` | text | `"No items yet"` | Shown when `items` is empty | n/a |
| `error` | text | `""` | Validation message; non-empty shows the invalid look | n/a |
| `max` | int | 0 | Largest count; 0 means unbounded; Add is disabled at it | Negative treated as 0 |
| `disabled` | bool | false | No edit, no actions | n/a |
| `onAdd` | `() => void` | none | Add pressed | n/a |
| `onEdit`, `onRemove`, `onMoveUp`, `onMoveDown` | `(index: int) => void` | none | 1-based position of the row | n/a |
| `onItemFocus` | `(index: int) => void` | none | Focus entered the row at this position | n/a |
| `onItemText` | `(text: string) => void` | none | The new text of the row last reported by `onItemFocus` | n/a |

## 4. Behavior rules

| Id | Rule | Reason |
|---|---|---|
| FR1 | Each item MUST render one row with its text field, reorder buttons and remove button. | One record per row. |
| FR2 | An empty `items` MUST show `emptyText`. | An empty list must say so. |
| FR3 | Add MUST call `onAdd` and MUST be disabled (`aria-disabled`, no call) when `max > 0` and the count reached it. | Bounded lists. |
| FR4 | Remove MUST call `onRemove(position)`; the move buttons MUST call `onMoveUp`/`onMoveDown(position)`; the first row's up and the last row's down MUST be disabled. | The caller applies the reorder. |
| FR5 | An edit MUST call `onEdit(position)` and then `onItemText(text)`; the row field is seeded from `items` with `defaultValue`, so a caller that ignores the text does not undo it. Focus entering a row MUST call `onItemFocus(position)`. | A callback has one parameter; focus is its own event, so the position is committed before any typing. |
| FR6 | A non-empty `error` MUST render as text below the list. | Color is never the only signal. |
| FR7 | A disabled ListInput MUST NOT call any callback. | Disabled contract. |
| AV1 | A theme may restyle rows and buttons; reorder MUST stay available without a pointer drag. | Keyboard reorder is the contract. |
| PR1 | The component MUST NOT allocate or relayout the surrounding page per keystroke or per repaint beyond its own subtree. | A form of many fields must stay cheap. |

| State | Carried by | Painted by |
|---|---|---|
| invalid | `tlinp-invalid` | `list-input.css` |
| disabled | `tlinp-disabled`, `aria-disabled` | `list-input.css` |
| action off | `tlinp-action-off`, `tlinp-add-off` | `list-input.css` |

ORD1: disabled beats max.

## 5. Accessibility rules

| Id | Rule | Criterion |
|---|---|---|
| AR1 | The list is a `group` named `label`; each field is a `textbox` named "<itemLabel> n". | 4.1.2 |
| AR2 | Each action is a `button` named "<action> <itemLabel> n" with `aria-disabled`. | 2.5.3 |
| AR3 | Reordering MUST work from the keyboard (the move buttons). | 2.1.1 |
| AR4 | The error is visible text. | 1.4.1 |

## 6. Anatomy, parts and theming

| Part | Mapping | Notes |
|---|---|---|
| `labelAndDescription` | target | Shared `field-label` / `field-status` parts |
| `firstRecordFieldLabels` | none | `reachability-gap`: needs multi-field records |
| `recordFields` | target | `tlinp-field` in `tlinp-row` |
| `removeAction` | target | `tlinp-action` |
| `reorderHandle` | target | Two buttons `tlinp-action` ("Move up", "Move down"), not a drag handle |
| `reorderHint` | none | `unsettled`: not needed while reorder is buttons |
| `emptyState` | target | `tlinp-empty` |
| `addAction` | target | `tlinp-add` |
| `validationMessages` | target | `tlinp-error` |

- **Attributes:** `aria-label`, `aria-disabled`, `role=status` on the empty state.
- **Variables:** none; the sheet reads role tokens only.
- **Theme keys:** `base` and the state classes of section 4.
- **Tokens read:** `--surface`, `--surface-raised`, `--surface-hover`, `--on-surface`, `--on-surface-muted`, `--border-strong`, `--border-width`, `--accent`, `--danger`, `--focus-ring`, `--radius-md`, `--control-height`, `--control-height-compact`, `--control-padding-x`, `--space-*`, the font tokens.

## 7. Relationships

- **Composes:** `ListInputRow`, the `TextInput` intrinsic.
- **Hooks:** none (controlled).
- **Families:** Form Controls, beside `TextField` and `Tokenizer`.

## 8. Verification map

| Rule | Test | States | Failure signal |
|---|---|---|---|
| FR1 to FR7, AR1 to AR4 (structure, roles, classes) | `library_forms_inputs` (lowers, validates, generates; the sheet styles every class) | rest | Lowering error, an unstyled class, a color literal |
| FR5 | `gallery_choices_runtime` (`test_list_input`: a clicked row and a keyboard-focused row) | text written to the wrong row |
| Interaction rules | Headless expectations in `packages/tessera-ui/_registration/ListInput.txt` section (c); evidence gap until a runtime test is registered | all | Wrong role, focus or callback |
| AV1, PR1 | Evidence gap: no golden or repaint probe | all | Unreadable theme, parent relayout |

## 9. Current state

Implemented for one-field records, keyboard reorder through buttons.

**Blocked capabilities.** (1) Multi-field records and first-record field labels need a record-typed list prop; `items` is `string[]` today. (2) Pointer drag-to-reorder is not wired; the buttons reorder. (3) A callback cannot carry the position and the text together (one parameter), hence `onItemFocus` plus `onItemText`; a caller must not combine the two in one handler, where the position read is still the previous one ([state-updates-v1](../state-updates-v1.md) U1).

## 10. Decisions and open questions

- **DEC1:** Reorder by buttons so it is accessible by default; drag is additive later.
- **DEC2:** Controlled, so the caller applies reorders to its own list.
