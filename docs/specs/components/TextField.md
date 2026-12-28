# TextField

The single-line text field of the Instrument library (issue #240, stage 1, ADR-047), written
against the [template](_template.md). It is the `TextInput` intrinsic with the visible label,
helper and error lines a settings screen needs; the intrinsic name is reserved by the schema, so
the library component is `TextField`.

```text
component: TextField
family: Form Controls
tier: 4
status: current
implementation: complete, packages/tessera-ui/TextField.tsx, FieldLabel.tsx, FieldStatus.tsx, textfield.css
verified_by: [gallery_inputs_runtime, library_text_field_submit, library_text_field_readonly, library_field_focus, library_field_parts, library_controls_style, tests/golden/gallery/inputs_*.png]
```

## 1. Contract at a glance

| Aspect | Contract | Rules |
|---|---|---|
| Props | `label`, `defaultValue`, `value`, `controlled`, `placeholder`, `helper`, `error`, `required`, `disabled`, `readOnly`, `onChange`, `onSubmit`, `onFocus`, `onBlur` | section 3 |
| Behavior | A labelled single-line field owning its text; edits call `onChange`, Enter calls `onSubmit` | FR1 to FR5 |
| Accessibility | One named `textbox`, `aria-required`, `aria-disabled` and `aria-placeholder` as set | AR1 to AR4 |
| Theming | Classes `ttf`, `ttf-input`, `ttf-label`, `ttf-help`, `ttf-error` and state classes; tokens only | section 6 |
| Compatibility | The intrinsic `TextInput` name stays reserved; the component name is `TextField` | AV1 |

## 2. Intent and ownership

A TextField pairs a visible label with a single-line editor and the two status lines under it. It
keeps the text in its own state and reports it through `onChange(value)` (#1091),
and it does not compose `Field` because `Field` requires an `onValidate` payload callback only a
`Form` can supply (#1064).

- **Owns:** the label/field/status tree, the value while the caller does not control it, the
  required/disabled/read-only/invalid state classes and the edit/submit/focus notifications.
- **Does not own:** validation rules or error messages (the caller supplies `error`), a controlled
  selection, or the surrounding `Form`.

## 3. Public concepts

| Concept | Closed values or type | Default | Meaning | Invalid value |
|---|---|---|---|---|
| `label` | `string` | required | Visible label and the field's `aria-label` | Compile error when missing |
| `defaultValue` | `string` | `""` | Initial text held in the field's state | n/a |
| `value`, `controlled` | `string`, `boolean` | `""`, `false` | With `controlled` the field shows `value` and ignores `defaultValue` (#1091) | n/a |
| `placeholder` | `string` | `""` | Hint painted at half alpha while empty (#1101) | n/a |
| `helper`, `error` | `string` | `""` | Status lines below the field; a non-empty `error` marks it invalid | n/a |
| `required`, `disabled`, `readOnly` | `boolean` | `false` | `aria-required`, skipped/disabled editor, selectable read-only editor (#1090) | n/a |
| `onChange` | `(value: string) => void` | none | The field's text after each committed edit; a handler may take no argument | none |
| `onSubmit`, `onFocus`, `onBlur` | `() => void` | none | Payload-free notifications | none |

## 4. Behavior rules

| Id | Rule | Reason |
|---|---|---|
| FR1 | The field MUST render `ttf` with a `FieldLabel` line, one `TextInput` named by `label`, and `FieldStatus` help/error lines (hidden when empty), in that order. | The shared tree across the three field components. |
| FR2 | The field MUST own a `string` state starting at `defaultValue`; each committed edit updates it and calls `onChange` once with the new text. | A caller keeps what it needs without reading the field. |
| FR6 | A `controlled` field MUST show `value`: after `onChange` an edit the caller did not put there is undone, and a change to `value` replaces the text (caret to the end, undo history cleared). | The caller owns the text. |
| FR3 | `onSubmit` MUST be forwarded to the `TextInput` so Enter dispatches `TextSubmit`; the single-line field never inserts a line break. | Issue #1246. |
| FR4 | `onFocus`/`onBlur` MUST be bound on the root `ttf` box, not the input: `Focus`/`Blur` bindings bubble, so the input keeps only its `onChange` and `onSubmit` event slots. | The editor owns six slots plus `TextChange`; a field has one free slot. |
| FR5 | The look MUST use theme tokens only; `error !== ""` sets `ttf-invalid` and `disabled` sets `ttf-disabled`; `readOnly` sets `ttf-readonly`. | State is visible and themeable. |
| AV1 | A theme may restyle the border, padding, label and status colours; it may not remove the `field-label`/`field-status` parts or the input. | Structure stays portable. |
| PR1 | The component MUST allocate its label, input and status lines and nothing per frame. | Fields are on the steady path. |

| State | Carried by | Painted by |
|---|---|---|
| rest | `ttf`, `ttf-valid`, `ttf-enabled` | `base` |
| invalid | `ttf-invalid` | danger border and `ttf-error` line |
| disabled | `ttf-disabled` | `opacity: var(--opacity-disabled)` |
| read-only | `ttf-readonly` | sunken surface and muted text |
| focused | `:focus-visible` on `ttf-input` | focus ring |

## 5. Accessibility rules

| Id | Rule | Criterion |
|---|---|---|
| AR1 | The input MUST be one `textbox` named by `label` (`aria-label`), with `aria-required` when `required`. | 1.3.1, 4.1.2 |
| AR2 | A disabled field MUST carry `disabled` and `aria-disabled` so the runtime skips focus and input. | 4.1.2 |
| AR3 | A non-empty `error` MUST be drawn as text in the danger colour; colour is never the only signal. | 1.4.1, 3.3.1 |
| AR4 | `readOnly` takes focus and allows selection/copy without committing an edit. | 1.3.1, 4.1.2 |

## 6. Anatomy, parts and theming

| Part | Mapping | Notes |
|---|---|---|
| `ttf` | target | Field container and state classes. |
| `ttf-label` | target | Label line (`field-label` part on its `Text`). |
| `ttf-input` | target | The `TextInput` editor. |
| `ttf-help`, `ttf-error` | target | Status lines (`field-status` part on each `Text`). |
| `ttf-valid`, `ttf-invalid`, `ttf-enabled`, `ttf-disabled`, `ttf-readonly`, `ttf-editable` | target | State classes. |

- **Attributes:** `aria-label`, `aria-required`, `aria-disabled`, `aria-placeholder`, `disabled`,
  `readOnly`.
- **Variables:** none.
- **Theme keys:** `base`, `variant:invalid`, `variant:disabled`, `variant:readonly`.
- **Tokens read:** `--font-sans`, `--font-size-label`, `--font-size-body`,
  `--line-height-label`, `--line-height-body`, `--on-surface`, `--on-surface-muted`, `--surface`,
  `--surface-sunken`, `--border-width`, `--border-strong`, `--radius-md`, `--danger`,
  `--control-padding-x`, `--control-height`, `--space-1`, `--space-3`, `--focus-ring`,
  `--focus-ring-width`, `--focus-ring-offset`, `--opacity-disabled`.

## 7. Relationships

- **Composes:** `FieldLabel`, `FieldStatus` (multi-root, ADR-133), `View`, the intrinsic `TextInput`.
- **Hooks:** `useState`.
- **Families:** Form Controls, beside `TextAreaField` and `Field`.

## 8. Verification map

| Rule | Test | States | Failure signal |
|---|---|---|---|
| FR1, FR2, AR1 to AR3 | `gallery_inputs_runtime` (names, required, invalid class, typing buffer, callbacks, disabled) | rest, edit, disabled | Lost name or wrong edit count |
| FR3 | `library_text_field_submit` (`onSubmit` on `TextInput`, `set_submit_on_enter`, two event slots) | rest | Missing submit wiring |
| FR4 | `library_field_focus` (props declared, root `View` binds focus/blur, input stays within slot budget) and `gallery_inputs_runtime` | focus, blur | Handler on the input or dropped |
| FR5, AR4 | `library_controls_style` (`textfield.css` classes and tokens) and `library_text_field_readonly` | themes, read-only | Missing state class or token |
| FR1 | `library_field_parts` (tree, parts, conditional status lines) | rest | Wrapper node or missing part |

## 9. Current state

Complete in `packages/tessera-ui/TextField.tsx`, `FieldLabel.tsx`, `FieldStatus.tsx` and
`textfield.css`. The focus/blur forwarding (#1083) binds both on the root box, so the input keeps
its event slots for the editor and `onSubmit`. The page reads the text through
`onChange(value)` and may own it with `controlled`. Gaps: composing `Field` waits on its
`onValidate` prop rule (#1064); the placeholder is painted since #1101 and `readOnly` is wired since
#1090.

## 10. Decisions and open questions

- **DEC1:** Unless `controlled`, the field owns its string state and reports each edit with `onChange(value: string)`
  (#1091).
- **DEC2:** Focus and blur are forwarded on the root box (bubbling `Focus`/`Blur`) instead of the
  input's last event slot, which `onSubmit` uses.
