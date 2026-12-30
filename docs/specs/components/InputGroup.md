# InputGroup

The text field with fixed addons (a prefix such as `https://` or `$`, a suffix such as `.com` or `kg`) written against the [template](_template.md). It follows the catalogue row in [form-controls](../../design/component-catalogue/form-controls.md): label, prefix addon, input, suffix addon, status message.

```text
---
component: InputGroup
family: Form Controls
tier: 3
status: draft
implementation: complete (packages/tessera-ui/InputGroup.tsx, input-group.css)
verified_by: [library_forms_inputs]
---
```

## 1. Contract at a glance

| Aspect | Contract | Rules |
|---|---|---|
| Props | `label`, `prefixText`, `suffixText`, `defaultValue`, `placeholder`, `helper`, `error`, `required`, `disabled`, `readOnly`, `onChange`, `onSubmit` | section 3 |
| Behavior | One bordered frame holds the addons and the borderless input | FR1 to FR4 |
| Accessibility | One `textbox` named by `label`; addons are hidden | AR1 to AR4 |
| Theming | Parts `tigr*`; `input-group.css` | section 6 |
| Compatibility | Prop names, class names, the single-input contract | AV1 |

## 2. Intent and ownership

A unit or scheme that is never part of the edited text. It is `TextField` with the addons drawn inside the frame so a caller cannot confuse the unit with the value.

- **Owns:** The value state, the frame, the addons and the status text.
- **Does not own:** Validation (a `Form`), an icon or button addon (section 9), the value text reaching the caller (a `bind::` member).

## 3. Public concepts

| Concept | Closed values or type | Default | Meaning | Invalid value |
|---|---|---|---|---|
| `label` | text | required | Visible label and accessible name | Compile error when missing |
| `prefixText`, `suffixText` | text | `""` | Addon text before and after the input; empty draws none | n/a |
| `defaultValue` | string | `""` | Initial text | n/a |
| `placeholder` | string | `""` | Shown while empty | n/a |
| `helper`, `error` | text | `""` | Status line; a non-empty `error` shows the invalid look | n/a |
| `required`, `disabled`, `readOnly` | bool | false | `aria-required`; no focus or input; focus but no edit | n/a |
| `onChange`, `onSubmit` | `() => void` | none | Each committed edit; Enter (payload-free, a string is not a callback payload) | n/a |

## 4. Behavior rules

| Id | Rule | Reason |
|---|---|---|
| FR1 | The addons MUST be drawn inside the same frame as the input and MUST NOT be part of the edited text. | The unit is not data. |
| FR2 | A non-empty `prefixText` or `suffixText` MUST draw its addon; an empty one MUST draw none. | No empty gutter. |
| FR3 | The frame MUST show the focus ring while the input has keyboard focus (`:has(:focus-visible)`), and none for pointer focus. | One ring around the unit, not two. |
| FR4 | A non-empty `error` MUST render as text and mark the frame invalid. | Color is never the only signal. |
| AV1 | A theme may restyle the frame and addons; it may not move an addon outside the frame. | The grouping is the contract. |
| PR1 | The component MUST NOT allocate or relayout the surrounding page per keystroke or per repaint beyond its own subtree. | A form of many fields must stay cheap. |

| State | Carried by | Painted by |
|---|---|---|
| invalid | `tigr-invalid` | `input-group.css` |
| disabled | `tigr-disabled`, `aria-disabled` | `input-group.css` |
| focus-visible | `:has(:focus-visible)` on the frame | `input-group.css` |

ORD1: disabled beats invalid in presentation (dimmed); the error text still shows.

## 5. Accessibility rules

| Id | Rule | Criterion |
|---|---|---|
| AR1 | The input is a `textbox` named by `label`, with `aria-required` when required. | 4.1.2 |
| AR2 | Addons are `aria-hidden`: they are part of the visible layout and read with the label by the page. | 1.3.1 |
| AR3 | The error is visible text. | 1.4.1 |
| AR4 | A disabled group takes no focus. | 2.1.1 |

## 6. Anatomy, parts and theming

| Part | Mapping | Notes |
|---|---|---|
| `label` | target | Shared `field-label` part |
| `frame` | target | `tigr-frame` |
| `prefixAddon`, `suffixAddon` | target | `tigr-addon`, `tigr-addon-start`, `tigr-addon-end` |
| `input` | target | `tigr-input` |
| `status` | target | Shared `field-status` part: `tigr-help`, `tigr-error` |

- **Attributes:** `aria-label`, `aria-required`, `aria-disabled`, `aria-hidden` on addons.
- **Variables:** none; the sheet reads role tokens only.
- **Theme keys:** `base` and the state classes of section 4.
- **Tokens read:** `--surface`, `--surface-raised`, `--surface-hover`, `--on-surface`, `--on-surface-muted`, `--border-strong`, `--border-width`, `--accent`, `--danger`, `--focus-ring`, `--radius-md`, `--control-height`, `--control-height-compact`, `--control-padding-x`, `--space-*`, the font tokens.

## 7. Relationships

- **Composes:** the `TextInput` intrinsic, `Text`.
- **Hooks:** `useState`.
- **Families:** Form Controls, beside `TextField`, `NumberInput` and `PasswordInput`.

## 8. Verification map

| Rule | Test | States | Failure signal |
|---|---|---|---|
| FR1 to FR4, AR1 to AR4 (structure, roles, classes) | `library_forms_inputs` (lowers, validates, generates; the sheet styles every class) | rest | Lowering error, an unstyled class, a color literal |
| Interaction rules | Headless expectations in `packages/tessera-ui/_registration/InputGroup.txt` section (c); evidence gap until a runtime test is registered | all | Wrong role, focus or callback |
| AV1, PR1 | Evidence gap: no golden or repaint probe | all | Unreadable theme, parent relayout |

## 9. Current state

Implemented with text addons only. Gaps: icon and button addons, and an addon that is itself a `Select`, are not built (they need a slot prop for a component child inside the frame).

## 10. Decisions and open questions

- **DEC1:** Text addons only in V1, because the subset passes a `Children` slot but a frame with two typed slots is a later design.
- **Open:** whether an interactive addon is a separate component.
