# TransferList (and TransferListRow)

```text
---
component: TransferList (and TransferListRow)
family: Form Controls
tier: 5
status: implemented-pending-verification
implementation: partial, packages/tessera-ui/TransferList.tsx, TransferListRow.tsx, transferlist.css
verified_by: [library_form_selectors (lowering, validation, codegen, class coverage); gallery_wavec_runtime (headless runtime)]
---
```

The dual-list picker of the tier-5 catalogue ([form-controls](../../design/component-catalogue/form-controls.md)),
written against [ADR-064](../../../decisions/ADR-064-astryx-style-component-system.md).

## 1. Contract at a glance

| Aspect | Contract | Rules |
|---|---|---|
| Props | `label`, `items`, `defaultValue`, `value`, `controlled`, `disabledItems`, `addIcon`, `removeIcon`, `moveUpIcon`, `moveDownIcon`, `availableLabel`, `selectedLabel`, `searchable`, `footer`, `applyLabel`, `cancelLabel`, `disabled`, `onChange`, `onApply`, `onCancel` | section 3 |
| Behavior | Activating a row moves it between the Available and Selected columns; bulk buttons move all enabled rows; search narrows both; selected rows reorder with Move up/Move down; per-row disabled and icon props | FR1 to FR9 |
| Accessibility | A `group`; two roving `listbox`es of `option` rows; a polite count; named reorder buttons | AR1 to AR4 |
| Reordering | Built: an ordered Selected column with Move up and Move down controls while the search is empty | FR5, FR8 |

## 2. Intent and ownership

Chooses many of a long list while showing what was chosen. Not the in-popup multi choice
([MultiSelector](MultiSelector.md)) and not a table selection ([Table](Table.md)).

- **Owns:** the ordered draft list, the applied list (with `footer`), the search text, the row move,
  the row reorder and the announcement.
- **Does not own:** the data (the caller's `items`), the popup around it ([TransferListSelector](TransferListSelector.md)).

## 3. Public concepts

| Concept | Closed values or type | Default | Meaning | Invalid value |
|---|---|---|---|---|
| `label` | string | required | Name of the group and prefix of the search name | n/a |
| `items` | `string[]` | `[]` | The closed list. Texts MUST be unique: the ordered list holds the text | a duplicate moves with its twin |
| `defaultValue` | `string[]` | `[]` | Uncontrolled: item texts that start in Selected, in this order; texts MUST be members of `items` | not filtered |
| `value` | `string[]` | `[]` | With `controlled`: the applied item texts in order, seeding the draft at build and restored by Cancel | not filtered |
| `controlled` | bool | false | The caller owns the applied list through `value`; Apply reports the count and does not write the component's own applied list | n/a |
| `disabledItems` | `int[]` | `[]` | 1-based positions in `items` that cannot move, reorder, be swapped over or shift in a bulk move | out of range ignored |
| `addIcon`, `removeIcon`, `moveUpIcon`, `moveDownIcon` | string | `""` | Optional icon names from the caller's data (`Icon` names); when empty the text glyphs (`+`, `-`, arrows, `<<`, `>>`) draw | unknown name draws no glyph |
| `availableLabel`, `selectedLabel` | string | "Available", "Selected" | Column headings and listbox names | n/a |
| `searchable` | bool | true | Shows the search input | n/a |
| `footer` | bool | false | Adds Apply and Cancel; moves then edit a draft | n/a |
| `applyLabel`, `cancelLabel` | string | "Apply", "Cancel" | Footer button names | n/a |
| `disabled` | bool | false | No move, no reorder, no search | n/a |
| `onChange` | `(position: int) => void` | none | The 1-based position of the row in the column it moved from; for a reorder its new Selected position; 0 for a bulk move | n/a |
| `onApply` | `(count: int) => void` | none | The number applied | n/a |
| `onCancel` | `() => void` | none | The draft was discarded | n/a |

## 4. Behavior rules

| Id | Rule | Reason |
|---|---|---|
| FR1 | Initially every item MUST be in the Available column and none in the Selected column, unless `defaultValue` seeds Selected (or, with `controlled`, `value` seeds the draft and applied list) with those item texts in the given order. | A seed starts an edit from a chosen set. |
| FR2 | Activating an enabled Available row MUST append it to Selected and report its Available position; activating an enabled Selected row MUST remove it and report its Selected position; a row at a `disabledItems` position MUST NOT move. | The row is the action. |
| FR3 | The bulk buttons MUST move every enabled item (">>", in `items` order, keeping disabled rows already in Selected) or remove every enabled Selected row ("<<", keeping disabled chosen rows) and report 0. | Bulk actions respect disabled rows. |
| FR4 | The search MUST hide, in both columns, rows whose text does not contain the query, case-insensitively; a hidden row leaves layout, focus and the accessibility tree. While the query is non-empty the Selected reorder controls MUST NOT render. | Narrowing keeps the chosen order; visible neighbours need not be adjacent in it. |
| FR5 | The Selected column MUST show the chosen texts in their chosen order: seeded `defaultValue` order, appended on individual add, `items` order after a bulk add. | The caller sees the order it will apply. |
| FR6 | With `footer`, Apply MUST commit the draft list and its order (uncontrolled) or report the count only (`controlled`, caller owns `value`); Cancel MUST restore the last applied list and order (`value` when controlled). | Commit or discard a draft. |
| FR7 | After a change the live region MUST read "<n> of <m> selected". | A move changes nothing the user is focused on. |
| FR8 | A selected row's Move up/Move down buttons MUST swap it with its immediate predecessor/successor in the chosen list and report its new 1-based Selected position; up on the first, down on the last, on a disabled row or across a disabled neighbour MUST be disabled; a reorder click MUST stop propagation so it never also removes the row. | Keyboard and pointer reorder without drag. |
| FR9 | When `addIcon`, `removeIcon`, `moveUpIcon` or `moveDownIcon` is non-empty the matching action, reorder or bulk control MUST draw that `Icon` from data instead of the text glyph. | Icons come from the product's data. |
| AV1 | A theme may restyle columns, rows and buttons; it may not change the move-on-activation rule or the 24 px target. | Interaction is portable. |
| PR1 | The Available column draws every item once and hides the chosen ones; the Selected column draws the chosen rows once, keyed by their text. | No duplicate row; a reorder moves keyed rows. |

States: hidden row `xfl-row-hidden`, disabled `aria-disabled`/`xfl-disabled`, reorder at an end
`xfl-row-move-off`. ORD1: `disabled` beats every action.

## 5. Accessibility rules

| Id | Rule | Criterion |
|---|---|---|
| AR1 | The root is a `group` named by `label`; each column is a `listbox` named by its heading, one tab stop, arrows and typeahead. | 4.1.2, 2.1.1 |
| AR2 | A row is an `option` named "<text>, add" or "<text>, remove"; Enter and Space activate it. A selected row's reorder controls are `button`s named "Move up <text>" and "Move down <text>" with `aria-disabled` at the ends. | 4.1.2 |
| AR3 | Bulk buttons are named "Add all to <selected>" and "Remove all from <selected>". | 4.1.2 |
| AR4 | The count is a polite live region; focus ring and 24 px targets on every control; direction is shown by heading and glyph, not colour. | 4.1.3, 2.4.7, 2.5.8 |

## 6. Anatomy, parts and theming

| Part | Mapping | Notes |
|---|---|---|
| `xfl-search` | target | The search input. |
| `xfl-col`, `xfl-col-head`, `xfl-list` | inherits | A column and its heading. |
| `xfl-row`, `xfl-row-label`, `xfl-row-action` | delegatesTo TransferListRow | Row and action glyph/icon. |
| `xfl-row-reorder`, `xfl-row-move` | delegatesTo TransferListRow | Reorder group and Move up/Move down buttons/text or icons (`xfl-row-move-off` at the ends). |
| `xfl-bulk` | target | Bulk action buttons. |
| `xfl-status` | inherits | Live announcement. |
| `xfl-footer` | delegatesTo Button | Apply and Cancel. |

Tokens read: `--surface`, `--surface-raised`, `--on-surface`, `--on-surface-muted`, `--border-strong`, `--control-height`, `--radius-md`, `--space-*`, focus tokens.

## 7. Relationships

Composes `TransferListRow`, `Button`, `TextInput`; hooks `useState`. Used by [TransferListSelector](TransferListSelector.md).

## 8. Verification map

| Rule | Test | Failure signal |
|---|---|---|
| FR1, FR2, AR1, AR2 | `library_form_selectors` (roles, text input, list state lowers and generates) and `gallery_wavec_runtime` (`test_transferlist_reorder`: seed order, add, remove, count) | wrong IR or state |
| FR3, FR5, FR8, AR2 | `gallery_wavec_runtime` (`test_transferlist_reorder`: bulk order, reorder swap, ends disabled, stopPropagation, search hides controls; `test_transferlist_locked_and_controlled`: disabled row, disabled neighbour, bulk keeps disabled chosen rows) | wrong order |
| FR2, FR3, FR6, FR9 | `gallery_wavec_runtime` (`test_transferlist_locked_and_controlled`: controlled seed/Cancel/Apply count, icons drawn from data) | controlled or icon mismatch |
| FR6, FR7 | `gallery_wavec_runtime` (`test_transferlist_reorder`: Apply reports and Cancel restores the applied order; live count; `test_transferlist_selector_default`) | wrong commit or count |
| AR3, AR4 | `gallery_wavec_runtime` (bulk names and live region text) | missing name or announcement |
| Section 6 | `library_form_selectors` class coverage of `transferlist.css` | unstyled class |

## 9. Current state

Implemented and run headless through the gallery (`test_transferlist_reorder`, the sheet test and
the seeded selector test, `test_transferlist_locked_and_controlled`): two columns, seed order,
reorder with Move up/Move down, bulk moves, search, Apply and Cancel restore, live count, `value`
with `controlled` (the draft seeds from `value` and Cancel restores it; Apply reports the count),
`disabledItems` across rows, bulk actions and reorder neighbours, and optional icon names from data
for add/remove/reorder. Gaps:

- **No item-text callback payload (#1091).** The controlled applied list is the caller's `value`;
  scalar callbacks report positions and counts, not strings.
- **No pointer drag reorder.** Reordering is the Move up/Move down button pair.
- **No automatic sheet variant.** TransferList is a body; the popup/sheet choice belongs to
  [TransferListSelector](TransferListSelector.md) and its caller.

## 10. Decisions and open questions

- DEC1: the chosen list holds item texts in chosen order, so `defaultValue`/`value` are lists of
  texts and bulk add is `new Set(items.filter(enabled or already chosen))`.
- DEC2: the Available column draws every item and hides the chosen ones; the Selected column
  iterates the chosen list, keyed by text.
- DEC3: reordering is a pair of buttons inside the selected row with `e.stopPropagation()`, and the
  controls step aside while a search narrows the list; pointer drag and a reorderable toggle are
  open.
- DEC4: `disabledItems` are 1-based positions in `items` (the same indexing as `onChange`); a
  disabled selected row stays out of bulk moves and blocks reordering across it.
- DEC5: icons are optional string names drawn through `Icon`; the text glyph remains the fallback.
