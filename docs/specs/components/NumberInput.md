# NumberInput

The tier-3 numeric field of [ADR-064](../../../decisions/ADR-064-astryx-style-component-system.md)
item 3, written against the [template](_template.md). It is the field a settings screen uses for a
count, a price or a size: a numeric text input flanked by a decrement and an increment step.

```text
component: NumberInput
family: Form Controls
tier: 3
status: draft
implementation: complete (packages/tessera-ui/NumberInput.tsx, number-input.css)
verified_by: [library_number_grid]
```

## 1. Contract at a glance

| Aspect | Contract | Rules |
|---|---|---|
| Props | `label`, `min`, `max`, `step`, `defaultValue`, `placeholder`, `helper`, `error`, `required`, `disabled`, `onChange` | section 3 |
| Behavior | Owns an `int` value in `[min, max]`; typing commits on blur/Enter, the steps change it | FR1 to FR5 |
| Accessibility | A `group` named by `label` around a numeric `textbox` and two named `button`s | AR1 to AR3 |
| Theming | Seven targets; state classes `tni-invalid` and `tni-disabled` | section 6 |
| Compatibility | The value is an `int`; the strict parse never reads a partial number | AV1 |

## 2. Intent and ownership

A NumberInput is a text field whose value is a number: the caller wants typed entry *and* the
step buttons a spinner offers. It keeps the value in its own state and reports every committed
change, the same controlled/uncontrolled shape `TextField` uses.

- **Owns:** the value, the clamp to `[min, max]`, the draft text an edit is typed into, and the two
  step buttons.
- **Does not own:** the parsed text's meaning beyond an `int` (no decimal or localized input; see
  `i18n-v1.md` section on invalid input), the form's validation (`Field`/`Form`), or the focus
  ring (the stylesheet's `:focus-within`).

## 3. Public concepts

| Concept | Closed values or type | Default | Meaning | Invalid value |
|---|---|---|---|---|
| `label` | text | required | The field's name; names the input and both steps | Compile error when missing |
| `min` | `int` | `0` | The lower bound a commit clamps to | Compile error outside `int` |
| `max` | `int` | `100` | The upper bound a commit clamps to | Compile error outside `int` |
| `step` | `int` | `1` | The amount a step button adds or removes | A `0` step never changes the value |
| `defaultValue` | `int` | `0` | The starting value, clamped | n/a |
| `placeholder` | text | `""` | The empty-field hint | n/a |
| `helper` | text | `""` | The help line below the field | n/a |
| `error` | text | `""` | The error line, which also sets `tni-invalid` | n/a |
| `required` | `bool` | `false` | `aria-required` on the input | n/a |
| `disabled` | `bool` | `false` | No focus, no input, no steps | n/a |
| `onChange` | `(value: int) => void` | none | Called with the next value when it changes | n/a |

## 4. Behavior rules

| Id | Rule | Reason |
|---|---|---|
| FR1 | The component MUST own one `int` value, seeded from `defaultValue` and clamped to `[min, max]` on every read. | One source of truth; a seed outside the range still shows the bound. |
| FR2 | Typing MUST store a draft without committing it; blur and Enter MUST parse the whole draft with the strict parse (`parseIntOr`, #803), clamp it, and commit it. | A partial number (`12abc`) must not silently read `12`; committing on every keystroke would fight the caret. |
| FR3 | A step MUST clamp the next value and MUST be a no-op at the matching bound (no wrap). | A stepper that wraps from `max` to `min` is a data-entry hazard. |
| FR4 | `onChange` MUST fire only when the committed value differs from the current one, and with the value being committed. | A no-op edit is not a change. The handler reports before it moves its own state, because a later statement of a handler reads the state a setter already wrote ([`ir-v1.md`](../ir-v1.md): actions run in order). |
| FR5 | The component MUST keep the draft only while an edit is open: a step or a commit clears it, so the field shows the committed value again. | A stale draft would show text the value no longer is. |
| AV1 | A theme may restyle every part; it may not change the strict parse or the clamp. | The value contract is behavior; the chrome is the look. |
| PR1 | The component MUST allocate one box, one row, two steps and one input; the draft is one string, nothing per frame. | A settings form holds many numeric fields. |

| State | Carried by | Painted by |
|---|---|---|
| rest | `tni-valid`, `tni-enabled` | the sheet |
| editing | the draft string (no class) | the sheet |
| invalid | `tni-invalid` (non-empty `error`) | the sheet (danger border) |
| at bound | `tni-step-off` on the matching step | the sheet (muted glyph) |
| disabled | `tni-disabled`, `aria-disabled` | the sheet plus the runtime skipping the nodes |
| focus-visible | `:focus-within` on `tni-row` | the sheet's focus ring |

## 5. Accessibility rules

| Id | Rule | Criterion |
|---|---|---|
| AR1 | The box MUST be a `group` named by `label`; the input MUST be a `textbox` with the same name and `inputMode="numeric"`. | 1.3.1, 1.3.2 |
| AR2 | Each step MUST be a focusable `button` named "Decrease <label>" / "Increase <label>", so its purpose is spoken and its keyboard click (Enter/Space) steps like a pointer click. | 2.1.1, 4.1.2 |
| AR3 | A disabled field MUST take no focus and no input, and both steps MUST report `aria-disabled` and not fire. | 1.4.3, 3.3.1 |
| AR4 | A step at its bound MUST report `aria-disabled` without leaving the tab order. | 1.4.3 |

## 6. Anatomy, parts and theming

| Part | Mapping | Notes |
|---|---|---|
| `field` | target | The group box (`tni`). |
| `field-label` | target | The label text (`tni-label`); shared with every field component. |
| `row` | target | The bordered row (`tni-row`) that holds the steps and the input. |
| `step` | target | A step button (`tni-step`); state classes `tni-step-on`/`tni-step-off`. |
| `input` | target | The numeric input (`tni-input`), borderless inside the row. |
| `field-status` | target | The help (`tni-help`) and error (`tni-error`) lines; shared part name. |

- **Attributes:** `role="group"`, `role="button"` on the steps, `inputMode="numeric"`.
- **Variables:** none of its own; the theme tokens behind the rules.
- **Theme keys:** `base`, plus `danger` and `focus-ring` through the tokens.
- **Tokens read:** `--surface`, `--surface-sunken`, `--surface-raised`, `--border-strong`,
  `--on-surface`, `--on-surface-muted`, `--danger`, `--focus-ring`, `--control-height`.

## 7. Relationships

- **Composes:** the `TextInput` intrinsic directly, not `TextField` (the field also takes helper and
  error props, but its layout has no row to place the steps in).
- **Hooks:** `useState` twice (the value and the draft open/closed), no behavior primitive.
- **Families:** Form Controls, beside `TextField`, `SearchInput`, `PasswordInput` and `Range`. A
  `Form` validates the caller's data, not this field's text.

## 8. Verification map

| Rule | Test | States | Failure signal |
|---|---|---|---|
| FR1 to FR5 | `library_number_grid` (lowers as a project, the clamp and strict parse appear) | rest, editing | Unclamped value, partial parse |
| AV1 | Evidence gap: no golden per theme | all | Unreadable in one theme |
| PR1 | Evidence gap: no allocation probe | rest | Per-frame allocation |
| AR1, AR2 | `library_number_grid` (the group and two named steps are emitted) | rest | Unnamed step |
| AR3, AR4 | Evidence gap: no runtime input test | disabled, at bound | Step fires at a bound |

## 9. Current state

`packages/tessera-ui/NumberInput.tsx` and `number-input.css` implement the field.
`library_number_grid` lowers it as a project (it keeps state and handlers, so the presentational
writer rejects it), assigns identity, validates and generates C++.

Gaps against sections 3 to 6:

- **Enter is handled on the wrapper.** A controlled field binds the change handler and has one free
  event-binding slot (#1090), so the second handler rides the group box and reaches the input by
  key bubbling; blur rides the input itself.
- **No decimal or localized input.** The value is an `int` and the parse is the locale-independent
  strict one; a decimal or a grouping separator is rejected by that parse (which falls back to the
  current value), as `i18n-v1.md` requires instead of guessing.
- **Stepping only at run time.** Shown on the gallery Fields page (goldens `fields_light` and `fields_dark`), with a runtime check in `gallery_catalogue_runtime`
  of a step; typed commit is not exercised.
- **No step-and-hold repeat.** A held step clicks once; a repeat needs the press-and-hold timer
  that the pointer API does not yet expose for this component.

## 10. Decisions and open questions

- **DEC1:** The value is owned here (`useState`), not by a behavior primitive: the step buttons are
  ordinary `button`s whose click writes the state, so there is no second copy of the value.
- **DEC2:** Typing does not commit per keystroke; a draft commits on blur/Enter with the strict
  whole-string parse, so a half-typed number never becomes a value.
- **Open:** whether to add step-and-hold repeat, and a `float`/`step="any"` variant once decimal
  formatting is decided.
