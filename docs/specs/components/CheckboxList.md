# CheckboxList

The tier-3 multi-choice list of [ADR-064](../../../decisions/ADR-064-astryx-style-component-system.md)
item 3, written against the [template](_template.md). It is the labelled group of checkboxes built
from an options list; `RadioOptions` is its single-choice sibling.

```text
component: CheckboxList
family: Form Controls
tier: 3
status: draft
implementation: complete (packages/tessera-ui/CheckboxList.tsx, checkbox-list.css)
verified_by: [library_checkbox_list]
```

## 1. Contract at a glance

| Aspect | Contract | Rules |
|---|---|---|
| Props | `label`, `options`, `checkedIndex`, `onToggle`, `disabled` | section 3 |
| Behavior | One `Checkbox` per option, uncontrolled; toggling a row reports its index | FR1 to FR4 |
| Accessibility | A `group` named by `label`; each row is the ordinary focusable `checkbox` | AR1 to AR3 |
| Theming | One target (`group`); each row is styled by Checkbox's own parts | section 6 |
| Compatibility | A closed prop shape is never removed in a minor release | AV1 |

## 2. Intent and ownership

A CheckboxList renders "pick any number of these" from one array: notification settings, filters,
permission matrices in a small form. It is not the single-choice list (RadioOptions), not the
divider-separated data list (List/ListItem) and not the choice control itself (Checkbox).

- **Owns:** the group's name and role, the column layout, the per-row seed and the report of which
  row changed.
- **Does not own:** the selection set. V1 has no list state update (`#1091`, ADR-066 item 3), so the
  rows are uncontrolled and the caller reads the changed index back through `onToggle` and keeps the
  set in its own data.
- **Does not own:** each row's look, keyboard, focus ring and `aria-checked` — those are Checkbox's.

## 3. Public concepts

| Concept | Closed values or type | Default | Meaning | Invalid value |
|---|---|---|---|---|
| `label` | text | required | The accessible name of the group | Compile error when missing |
| `options` | `string[]` | `[]` | The closed list; each entry is a row's label | An empty list draws an empty group |
| `checkedIndex` | 1-based `int`, `0` for none | `0` | The one row that starts checked | A value past the last row checks nothing |
| `onToggle` | `(index: int) => void` | none | Reports the 0-based row whose box toggled | n/a |
| `disabled` | boolean | false | Every row is disabled | n/a |

## 4. Behavior rules

| Id | Rule | Reason |
|---|---|---|
| FR1 | The group MUST render exactly one `Checkbox` per `options` entry, in order, with the entry as both name and label. | The list is the options; a row the caller declared is the row shown. |
| FR2 | Each row MUST be uncontrolled: its own click toggles it, and `onToggle` reports that row's 0-based index. | V1 has no list-state update, so the control that owns the state is the row. |
| FR3 | `checkedIndex` MUST seed exactly one row on the first build; after that the seed is not re-applied. | A seed is an initial value, not a controlled value. |
| FR4 | `disabled` MUST disable every row; a disabled row neither toggles nor reports. | A disabled group is inert as a whole. |
| AV1 | A theme may restyle the column gap and each row through Checkbox's parts; it may not change the group's name, the row order or the one-control-per-row rule. | The interaction is portable; the look is not. |
| PR1 | A group MUST allocate one row per option and nothing per frame; an empty list allocates no rows. | A settings pane of 20 rows is a one-time cost. |

| State | Carried by | Painted by |
|---|---|---|
| row checked | the row's `aria-checked="true"` | Checkbox |
| row mixed | the row's `aria-checked="mixed"` (a caller that passes `indeterminate`, future) | Checkbox |
| row disabled | the row's `aria-disabled` | Checkbox |
| group disabled | `disabled` on every row | `group` |

| Id | Rule |
|---|---|
| ORD1 | `disabled` beats `checkedIndex`: a disabled group still shows the seeded row, it just cannot change it. |

## 5. Accessibility rules

| Id | Rule | Criterion |
|---|---|---|
| AR1 | The group is a `group` named by `label`; it adds no tab stop of its own. | 1.3.1 |
| AR2 | Each row is the ordinary focusable `checkbox` from Checkbox: named by its option, `aria-checked` true/false/mixed, Space toggles. | 4.1.2, 2.1.1 |
| AR3 | The focus ring and target size are Checkbox's; the group inherits them and adds nothing. | 2.4.7, 2.5.8 |

## 6. Anatomy, parts and theming

| Part | Mapping | Notes |
|---|---|---|
| `group` | target | The column; `tcl` in `checkbox-list.css`. |
| `row` | delegatesTo Checkbox | Each row is a Checkbox with its own `tchk*` parts. |

- **Attributes:** `role="group"`, the group's `aria-label`; each row carries its own ARIA.
- **Variables:** `--checkbox-list-gap` (default `var(--space-2)`).
- **Theme keys:** `base` for the column; a theme styles the rows through Checkbox's keys.
- **Tokens read:** `--space-2` and Checkbox's own tokens.

## 7. Relationships

- **Composes:** Checkbox (one per option), Text (the row label).
- **Hooks:** none of its own; each Checkbox keeps its own state.
- **Families:** Form Controls. Sibling of RadioOptions (single choice) and the field stack (Field +
  Checkbox for one boolean).

## 8. Verification map

| Rule | Test | States | Failure signal |
|---|---|---|---|
| FR1, FR2 | `library_checkbox_list` (a row per option, a Checkbox instance) | checked, unchecked | Wrong row count or order |
| FR3 | Evidence gap: no runtime test for the seed | seeded, unseeded | Seed re-applied, or two rows |
| FR4 | Evidence gap: no runtime test for a disabled group | disabled | A row toggles |
| AV1 | Evidence gap: no golden per theme | all | Unreadable in one theme |
| PR1 | Evidence gap: no allocation probe | empty, N rows | Per-frame allocation |
| ORD1 | Evidence gap: no precedence test | disabled + seed | Seed lost |
| AR1 to AR3 | Evidence gap: no accessibility snapshot test | all | Wrong role, lost focus |

## 9. Current state

`packages/tessera-ui/CheckboxList.tsx` and `checkbox-list.css` implement the group: a named `group`
with one uncontrolled `Checkbox` per option, a 1-based `checkedIndex` seed and an index-reporting
`onToggle`. `library_checkbox_list` lowers it as part of a project (with Checkbox, Icon and the glyph
table), assigns identity, validates and checks the sheet.

Gaps against sections 3 to 6:

- **No whole-set controlled mode.** A caller cannot hand the group an array of booleans; V1 has no
  list state update (`#1091`) and a predicate callback prop has no IR form (tried:
  `TESSERA_IR_UNSUPPORTED` for `(index:int)=>bool`). The rows are uncontrolled, and `checkedIndex`
  seeds one row.
- **Only one seed.** A caller that wants several rows pre-checked needs the controlled mode above.
- **No accessibility snapshot.** Shown on the gallery Fields page (goldens `fields_light` and `fields_dark`), with a runtime check in `gallery_catalogue_runtime`;
  the unit test proves lowering, identity, validation and the sheet.
- **Not windowed.** A row keeps state, so a windowed list would lose it; the list is not windowed and
  is meant for a settings pane, not thousands of rows.

## 10. Decisions and open questions

- **DEC1:** The list is a group of Checkboxes, not a private row type, so keyboard, focus ring and
  the checked state have one implementation.
- **DEC2:** The rows are uncontrolled and report their index, because V1 has no list state; a
  controlled mode waits on #1091.
- **DEC3:** `checkedIndex` is 1-based with `0` meaning none, matching `RadioOptions`' 1-based value
  convention and the HTML default.
- **Open:** whether to add a controlled `checked: bool[]` mode once #1091 lands, and whether the
  group should then also expose an `onChange(indices)`.
- **Open:** whether `disabled` should be per-row (`disabledIndices`) rather than group-wide.
