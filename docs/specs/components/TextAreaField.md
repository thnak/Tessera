# TextAreaField

The multi-line text field of the Instrument library (issue #240, stage 1, ADR-047), written
against the [template](_template.md). It is the `TextArea` intrinsic with the label, helper and
error lines a settings screen needs; the intrinsic name is reserved by the schema, so the library
component is `TextAreaField`.

```text
component: TextAreaField
family: Form Controls
tier: 4
status: current
implementation: complete, packages/tessera-ui/TextAreaField.tsx, FieldLabel.tsx, FieldStatus.tsx, textfield.css
verified_by: [gallery_inputs_runtime, library_text_field_submit, library_text_field_readonly, library_field_focus, library_field_parts, library_controls_style, tests/golden/gallery/inputs_*.png]
```

## 1. Contract at a glance

| Aspect | Contract | Rules |
|---|---|---|
| Props | `label`, `defaultValue`, `value`, `controlled`, `placeholder`, `helper`, `error`, `required`, `disabled`, `readOnly`, `onChange`, `onFocus`, `onBlur`, `rows` | section 3 |
| Behavior | A labelled multi-line field owning its text; Enter inserts a line break; edits call `onChange` | FR1 to FR5 |
| Accessibility | One named `textbox`, `aria-required`, `aria-disabled` and `aria-placeholder` as set | AR1 to AR4 |
| Theming | Classes `ttf`, `ttf-area`, `ttf-label`, `ttf-help`, `ttf-error` and state classes; tokens only | section 6 |
| Compatibility | The intrinsic `TextArea` name stays reserved; the component name is `TextAreaField` | AV1 |

## 2. Intent and ownership

A TextAreaField is the multi-line sibling of [TextField](TextField.md): the same label, field and
status tree around a `TextArea`. It keeps its text in its own state, reports it through `onChange(value)` (#1091) and composes the
multi-root `FieldLabel`/`FieldStatus` parts instead of `Field` (#1064), so the tree is the one the
fields have always built.

- **Owns:** the label/area/status tree, the value while the caller does not control it, the
  state classes, `rows`, and the edit/focus/blur notifications.
- **Does not own:** validation logic and error text, a controlled selection, or submitting
  (Enter is a newline in a multi-line field, so there is no `onSubmit`).

## 3. Public concepts

| Concept | Closed values or type | Default | Meaning | Invalid value |
|---|---|---|---|---|
| `label` | `string` | required | Visible label and the field's `aria-label` | Compile error when missing |
| `defaultValue` | `string` | `""` | Initial text held in the field's state | n/a |
| `value`, `controlled` | `string`, `boolean` | `""`, `false` | With `controlled` the field shows `value` and ignores `defaultValue` (#1091) | n/a |
| `placeholder` | `string` | `""` | Hint painted at half alpha while empty (#1101) | n/a |
| `helper`, `error` | `string` | `""` | Status lines; a non-empty `error` marks the field invalid | n/a |
| `required`, `disabled`, `readOnly` | `boolean` | `false` | `aria-required`, skipped/disabled editor, selectable read-only editor (#1090) | n/a |
| `rows` | `int` | `3` | Visible lines, forwarded to the `TextArea` and applied as a `min-height` (#1252) | n/a |
| `onChange` | `(value: string) => void` | none | The field's text after each committed edit; a handler may take no argument | none |
| `onFocus`, `onBlur` | `() => void` | none | Payload-free notifications | none |

## 4. Behavior rules

| Id | Rule | Reason |
|---|---|---|
| FR1 | The field MUST render `ttf` with a `FieldLabel` line, one `TextArea` named by `label`, and `FieldStatus` help/error lines (hidden when empty), in that order. | The shared tree across the three field components. |
| FR2 | The field MUST own a `string` state starting at `defaultValue`; each committed edit, including an inserted line break, updates it and calls `onChange` once with the new text. | Multi-line editing is the point of the component. |
| FR3 | The `TextArea` MUST be told it is multi-line so Enter inserts a line break; the field MUST NOT declare or bind `onSubmit`. | Enter is a newline, not a submit. |
| FR4 | `rows` MUST reach the `TextArea`, which applies the line count as an inline `min-height`. | Issue #1252. |
| FR5 | `onFocus`/`onBlur` MUST be bound on the root `ttf` box; the area keeps its `onChange` event slot only. | The editor owns six slots plus `TextChange`; bubbling focus/blur avoids the slot budget. |
| FR6 | The look MUST use theme tokens only; a non-empty `error` sets `ttf-invalid`, `disabled` sets `ttf-disabled`, `readOnly` sets `ttf-readonly`. | State is visible and themeable. |
| FR7 | A `controlled` field MUST show `value`, as [TextField](TextField.md) FR6 states. | The caller owns the text. |
| AV1 | A theme may restyle the border, padding, label and status colours; it may not remove the `field-label`/`field-status` parts or the area. | Structure stays portable. |
| PR1 | The component MUST allocate its label, area and status lines and nothing per frame. | Fields are on the steady path. |

| State | Carried by | Painted by |
|---|---|---|
| rest | `ttf`, `ttf-valid`, `ttf-enabled` | `base` |
| invalid | `ttf-invalid` | danger border and `ttf-error` line |
| disabled | `ttf-disabled` | `opacity: var(--opacity-disabled)` |
| read-only | `ttf-readonly` | sunken surface and muted text |
| focused | `:focus-visible` on `ttf-area` | focus ring |

## 5. Accessibility rules

| Id | Rule | Criterion |
|---|---|---|
| AR1 | The area MUST be one `textbox` named by `label` (`aria-label`), with `aria-required` when `required`. | 1.3.1, 4.1.2 |
| AR2 | A disabled field MUST carry `disabled` and `aria-disabled` so the runtime skips focus and input. | 4.1.2 |
| AR3 | A non-empty `error` MUST be drawn as text in the danger colour; colour is never the only signal. | 1.4.1, 3.3.1 |
| AR4 | `readOnly` takes focus and allows selection/copy without committing an edit. | 1.3.1, 4.1.2 |

## 6. Anatomy, parts and theming

| Part | Mapping | Notes |
|---|---|---|
| `ttf` | target | Field container and state classes. |
| `ttf-label` | target | Label line (`field-label` part on its `Text`). |
| `ttf-area` | target | The multi-line `TextArea` editor. |
| `ttf-help`, `ttf-error` | target | Status lines (`field-status` part on each `Text`). |
| `ttf-valid`, `ttf-invalid`, `ttf-enabled`, `ttf-disabled`, `ttf-readonly`, `ttf-editable` | target | State classes. |

- **Attributes:** `aria-label`, `aria-required`, `aria-disabled`, `aria-placeholder`, `disabled`,
  `readOnly`, `rows`.
- **Variables:** none.
- **Theme keys:** `base`, `variant:invalid`, `variant:disabled`, `variant:readonly`.
- **Tokens read:** `--font-sans`, `--font-size-label`, `--font-size-body`,
  `--line-height-label`, `--line-height-body`, `--on-surface`, `--on-surface-muted`, `--surface`,
  `--surface-sunken`, `--border-width`, `--border-strong`, `--radius-md`, `--danger`,
  `--control-padding-x`, `--space-1`, `--space-2`, `--space-3`, `--focus-ring`,
  `--focus-ring-width`, `--focus-ring-offset`, `--opacity-disabled`.

## 7. Relationships

- **Composes:** `FieldLabel`, `FieldStatus` (multi-root, ADR-133), `View`, the intrinsic `TextArea`.
- **Hooks:** `useState`.
- **Families:** Form Controls, beside `TextField` and `Field`.

## 8. Verification map

| Rule | Test | States | Failure signal |
|---|---|---|---|
| FR1, FR2, AR1 to AR3 | `gallery_inputs_runtime` (Bio field is a named `TextArea`, typing and Enter edit, buffer check) | rest, edit | Lost name or no line break |
| FR3, FR4 | `library_text_field_submit` (no `onSubmit`; `rows` reaches inline `MinHeight`) | rest | Submit binding or missing `rows` |
| FR5 | `library_field_focus` (root `View` binds focus/blur; the area keeps one event) and `gallery_inputs_runtime` | focus, blur | Handler dropped or on the area |
| FR6, AR4 | `library_controls_style` (`textfield.css` classes and tokens) and `library_text_field_readonly` | themes, read-only | Missing state class or token |
| FR1 | `library_field_parts` (tree, parts, conditional status lines) | rest | Wrapper node or missing part |

## 9. Current state

Complete in `packages/tessera-ui/TextAreaField.tsx`, `FieldLabel.tsx`, `FieldStatus.tsx` and
`textfield.css`. Since #1090/#1101/#1252/#1083 the component forwards `readOnly`, `placeholder`
(painted), `rows` (inline min-height) and focus/blur on its root box; the generated editor is
multi-line. The text is reported by `onChange(value)` and the caller may own it with `controlled` (#1091). Gaps: `Field` composition waits on its `onValidate` prop rule (#1064).

## 10. Decisions and open questions

- **DEC1:** No `onSubmit`: in a multi-line field Enter is the line break itself.
- **DEC2:** Focus and blur are forwarded on the root box (bubbling `Focus`/`Blur`), keeping the
  area's one free event slot unused rather than binding an area event.
