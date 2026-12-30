# PasswordInput

The tier-3 secret text field of [ADR-064](../../../decisions/ADR-064-astryx-style-component-system.md)
item 3, written against the [template](_template.md). It is `TextField` with the intrinsic's
`secure` flag on, the schema's password contract.

```text
component: PasswordInput
family: Form Controls
tier: 3
status: draft
implementation: complete (packages/tessera-ui/PasswordInput.tsx, textfield.css)
verified_by: [library_text_variants]
```

## 1. Contract at a glance

| Aspect | Contract | Rules |
|---|---|---|
| Props | `label`, `defaultValue`, `placeholder`, `helper`, `error`, `required`, `disabled`, `onChange` | section 3 |
| Behavior | A single-line text field whose value is secret; a component of its own, not a `TextField` flag | FR1 to FR3 |
| Accessibility | `textbox` with `secure`, named by `label`; the value is never spoken | AR1, AR2 |
| Theming | Shares `textfield.css` (`ttf*`), adds the `tpw` class | section 6 |
| Compatibility | No built-in reveal button; a leak cannot be accidental | AV1 |

## 2. Intent and ownership

A PasswordInput is where a caller types a secret: a sign-in, a connection key, an API token. It is
`TextField` with the password contract, and it is **not** a `TextField` prop so a secret and an
ordinary field cannot be confused at a call site.

- **Owns:** the `secure` flag, the value state, and the refusal to echo the value anywhere.
- **Does not own:** the "show password" affordance (the caller places its own `ToggleButton` or
  `IconButton`, so a reveal is an explicit, visible decision), the validation (a `Form`), or the
  masking, which the engine does for any `secure` field (section 9).

## 3. Public concepts

| Concept | Closed values or type | Default | Meaning | Invalid value |
|---|---|---|---|---|
| `label` | text | required | The accessible name | Compile error when missing |
| `defaultValue` | string | `""` | The uncontrolled initial secret | n/a |
| `placeholder` | string | `""` | The placeholder shown while empty | n/a |
| `helper` | text | `""` | Help text below the field | n/a |
| `error` | text | `""` | The error message; non-empty shows the invalid look | n/a |
| `required` | boolean | false | Reports `aria-required` | n/a |
| `disabled` | boolean | false | No focus, no input | n/a |
| `onChange` | `() => void` | none | Reports each committed edit (payload-free; a string is not a scalar callback) | n/a |

## 4. Behavior rules

| Id | Rule | Reason |
|---|---|---|
| FR1 | The field MUST set `secure` on the intrinsic and keep the value in its own state. | The `secure` flag is the schema's password contract; the state matches TextField. |
| FR2 | The component MUST NOT render the value in any `Text`, helper or error. | A secret echoed beside its field is a leak by construction. |
| FR3 | The component MUST NOT add a reveal button of its own. | A reveal is the caller's explicit decision; the component cannot leak by accident. |
| AV1 | A theme restyles it through `textfield.css`; it may not add a value echo. | The look is themeable; the secret is not. |
| PR1 | Typing MUST repaint only the field, not its parent. | A form of secrets must not relayout per keystroke. |

| State | Carried by | Painted by |
|---|---|---|
| rest | `ttf` | `textfield.css` |
| invalid | `ttf-invalid` | `textfield.css` |
| disabled | `ttf-disabled`, `aria-disabled` | `textfield.css` |

## 5. Accessibility rules

| Id | Rule | Criterion |
|---|---|---|
| AR1 | The field is a `textbox` with `secure`, named by `label`, with `aria-required` when required. | 4.1.2 |
| AR2 | The value MUST never be exposed to the accessibility tree (a password field reports its length, not its text). | 1.3.1 |
| AR3 | The error MUST be visual text, not colour alone. | 1.4.1 |

## 6. Anatomy, parts and theming

| Part | Mapping | Notes |
|---|---|---|
| `field` | delegatesTo TextField | Shares `textfield.css` (`ttf`, `ttf-label`, `ttf-input`, `ttf-help`, `ttf-error`); adds `tpw`. |

- **Attributes:** `secure`, `aria-label`, `aria-required`, `aria-disabled`.
- **Variables:** TextField's.
- **Theme keys:** TextField's.
- **Tokens read:** TextField's tokens.

## 7. Relationships

- **Composes:** the `TextInput` intrinsic (`secure`), `Text`.
- **Hooks:** `useState` for the value. No `useAnnounce`: a secret is never announced.
- **Families:** Form Controls. Beside `TextField`, `SearchInput` and `NumberInput`.

## 8. Verification map

| Rule | Test | States | Failure signal |
|---|---|---|---|
| FR1 | `library_text_variants` (the `secure` prop reaches a node) | rest | No secure flag |
| FR2, FR3 | `secure_field`, `scene_canvas_secure` (engine masking, not this component) | typed | Value echoed |
| AV1 | Evidence gap: no golden per theme | all | Unreadable in one theme |
| PR1 | Evidence gap: no repaint probe | typing | Parent relayouts |
| AR2 | `secure_field` (the accessibility value is the mask) | typed | Value spoken |
| AR1, AR3 | Evidence gap: no accessibility snapshot | all | No name |

## 9. Current state

`packages/tessera-ui/PasswordInput.tsx` implements the field and sets `secure={true}` on the
`TextInput`. `library_text_variants` lowers it as a project (it keeps `useState` and an `onChange`
handler, so the presentational writer rejects it), assigns identity, validates, generates, and
checks that `secure` reaches the tree.

The engine consumes `secure` ([text-editing-v1](../text-editing-v1.md) sections 6 and 12.1): the value
is painted as bullets and reads as bullets to accessibility and snapshots, Copy and Cut are refused,
and the input method is told it is a password and gets no surrounding text. The value the component
keeps in its own state is secret
([ADR-164](../../../decisions/ADR-164-secret-state.md)): state snapshots and saved dev states leave it
out.

Gaps: no theme golden; no native leak test of the component itself; no password role in the
accessibility tree (the value is masked, the node is a plain `textbox`).

## 10. Decisions and open questions

- **DEC1:** A component of its own, not a `TextField` prop, so a secret cannot be an ordinary field by
  a missing flag.
- **DEC2:** No reveal button, because a reveal must be the caller's explicit, visible choice.
- **DEC3:** Masking belongs to the text runtime that writes the painted text, and the password
  keyboard to the `hal` purpose seam, so every `secure` field gets both.
