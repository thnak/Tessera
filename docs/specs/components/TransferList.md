# TransferList (and TransferListRow)

```text
---
component: TransferList (and TransferListRow)
family: Form Controls
tier: 5
status: implemented-pending-verification (reorder blocked)
implementation: partial, packages/tessera-ui/TransferList.tsx, TransferListRow.tsx, transferlist.css (reorder blocked)
verified_by: [library_form_selectors (lowering, validation, codegen, class coverage)]
---
```

The dual-list picker of the tier-5 catalogue ([form-controls](../../design/component-catalogue/form-controls.md)),
written against [ADR-064](../../../decisions/ADR-064-astryx-style-component-system.md).

## 1. Contract at a glance

| Aspect | Contract | Rules |
|---|---|---|
| Props | `label`, `items`, `availableLabel`, `selectedLabel`, `searchable`, `footer`, `applyLabel`, `cancelLabel`, `disabled`, `onChange`, `onApply`, `onCancel` | section 3 |
| Behavior | Activating a row moves it between the Available and Selected columns; bulk buttons move all; search narrows both | FR1 to FR7 |
| Accessibility | A `group`; two roving `listbox`es of `option` rows; polite count | AR1 to AR4 |
| Reordering | Blocked: see section 9 | none |

## 2. Intent and ownership

Chooses many of a long list while showing what was chosen. Not the in-popup multi choice
([MultiSelector](MultiSelector.md)) and not a table selection ([Table](Table.md)).

- **Owns:** the draft set, the applied set (with `footer`), the search text, the row move and the announcement.
- **Does not own:** the data (the caller's `items`), the popup around it ([TransferListSelector](TransferListSelector.md)).

## 3. Public concepts

| Concept | Closed values or type | Default | Meaning | Invalid value |
|---|---|---|---|---|
| `label` | string | required | Name of the group and prefix of the search name | n/a |
| `items` | `string[]` | `[]` | The closed list. Texts MUST be unique: the set holds the text | a duplicate moves with its twin |
| `availableLabel`, `selectedLabel` | string | "Available", "Selected" | Column headings and listbox names | n/a |
| `searchable` | bool | true | Shows the search input | n/a |
| `footer` | bool | false | Adds Apply and Cancel; moves then edit a draft | n/a |
| `applyLabel`, `cancelLabel` | string | "Apply", "Cancel" | Footer button names | n/a |
| `disabled` | bool | false | No move, no search | n/a |
| `onChange` | `(position: int) => void` | none | The 1-based position that moved; 0 for a bulk move | n/a |
| `onApply` | `(count: int) => void` | none | The number applied | n/a |
| `onCancel` | `() => void` | none | The draft was discarded | n/a |

## 4. Behavior rules

| Id | Rule | Reason |
|---|---|---|
| FR1 | Initially every item MUST be in the Available column and none in the Selected column. | There is no seed (section 9). |
| FR2 | Activating an Available row MUST move it to Selected and an activation of a Selected row MUST move it back; each reports its position once. | The row is the action. |
| FR3 | The bulk buttons MUST move every item (">>") or none ("<<") and report 0. | Bulk actions. |
| FR4 | The search MUST hide, in both columns, rows whose text does not contain the query, case-insensitively; a hidden row leaves layout, focus and the accessibility tree. | Narrowing keeps positions. |
| FR5 | The Selected column MUST keep the order of `items`. | Reorder is blocked (section 9). |
| FR6 | With `footer`, Apply MUST commit the draft and report the count; Cancel MUST restore the last applied set. | Commit or discard a draft. |
| FR7 | After a move the live region MUST read "<n> of <m> selected". | A move changes nothing the user is focused on. |
| AV1 | A theme may restyle columns, rows and buttons; it may not change the move-on-activation rule or the 24 px target. | Interaction is portable. |
| PR1 | A move MUST change classes only: no row is created or destroyed per move. | Both columns draw every item once. |

States: hidden row `ttl-row-hidden`, disabled `aria-disabled`/`ttl-disabled`. ORD1: `disabled` beats every action.

## 5. Accessibility rules

| Id | Rule | Criterion |
|---|---|---|
| AR1 | The root is a `group` named by `label`; each column is a `listbox` named by its heading, one tab stop, arrows and typeahead. | 4.1.2, 2.1.1 |
| AR2 | A row is an `option` named "<text>, add" or "<text>, remove"; Enter and Space activate it. | 4.1.2 |
| AR3 | Bulk buttons are named "Add all to <selected>" and "Remove all from <selected>". | 4.1.2 |
| AR4 | The count is a polite live region; focus ring and 24 px targets on every control; direction is shown by heading and glyph, not colour. | 4.1.3, 2.4.7, 2.5.8 |

## 6. Anatomy, parts and theming

| Part | Mapping | Notes |
|---|---|---|
| `ttl-search` | target | The search input. |
| `ttl-col`, `ttl-col-head`, `ttl-list` | inherits | A column and its heading. |
| `ttl-row`, `ttl-row-label`, `ttl-row-action` | delegatesTo TransferListRow | Row and action glyph. |
| `ttl-bulk` | target | Bulk action buttons. |
| `ttl-status` | inherits | Live announcement. |
| `ttl-footer` | delegatesTo Button | Apply and Cancel. |

Tokens read: `--surface`, `--surface-raised`, `--on-surface`, `--on-surface-muted`, `--border-strong`, `--control-height`, `--radius-md`, `--space-*`, focus tokens.

## 7. Relationships

Composes `TransferListRow`, `Button`, `TextInput`; hooks `useState`. Used by [TransferListSelector](TransferListSelector.md).

## 8. Verification map

| Rule | Test | Failure signal |
|---|---|---|
| FR1, FR2, AR1, AR2 | `library_form_selectors` (roles, text input, `Set<string>` state lowers and generates) | wrong IR |
| Section 6 | `library_form_selectors` class coverage of `transferlist.css` | unstyled class |
| FR3 to FR7, AR3, AR4 | Evidence gap: headless test not written | wrong state |

## 9. Current state

Implemented, not run headless. Gaps:

- **Reordering is not built.** The catalogue's "Reorder hint" needs moving an element within a list state by index. The expression for it exists now: list indexing (ADR-134) with `slice` and spread swaps two neighbours (`[...a.slice(0, i - 1), a[i], a[i - 1], ...a.slice(i + 1)]`). What is missing is the component side: the Selected column iterates `items` and hides rows (DEC2), so an order of its own needs a second list state and a column that iterates it. The Selected column keeps `items` order.
- **No seed prop and no controlled value.** The set state starts empty; a `Set` state initial can now be built at run time (`new Set(items)`, spread, `filter`; jsx-subset-v1 section 8.3), so a seed needs only a component prop, and a string or list is not a callback payload (#1091).
- **No per-row disabled list**, because "move all" cannot skip rows without index access.
- **`<<`/`>>` glyphs** are ASCII; no icon is placed from data yet.

## 10. Decisions and open questions

- DEC1: the set holds item texts so "move all" is `new Set(items)` without enumerating positions.
- DEC2: both columns draw every item and hide the other column's, so a move never changes the loop.
- Open: an ordered Selected column (its own `string[]` state updated by the index swap above) for reordering.
