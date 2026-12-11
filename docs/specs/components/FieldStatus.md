# FieldStatus

The status lines of the tier-4 field stack of [ADR-064](../../../decisions/ADR-064-astryx-style-component-system.md)
item 3, written against the [template](_template.md): the help (or current value) line and the error
line. `Field`, `TextField` and `TextAreaField` compose it (issue #1386). It is a multi-root
component ([ADR-132](../../../decisions/ADR-132-multi-root-components.md)): its two lines land directly
in the caller's field container, with no wrapper.

```text
component: FieldStatus
family: Form Controls
tier: 4
status: draft
implementation: complete (packages/tessera-ui/FieldStatus.tsx)
verified_by: [library_field_parts, codegen_multi_root_runtime]
```

## 1. Contract at a glance

| Aspect | Contract | Rules |
|---|---|---|
| Props | `help`, `error`, `helpClass`, `errorClass`, `hideEmpty` | section 3 |
| Behavior | Two `Text` lines in the caller's container; with `hideEmpty` an empty line is absent | FR1 to FR3 |
| Accessibility | The error is text, never only a color | AR1 |
| Theming | `::part(field-status)` on both lines, plus the caller's classes | section 6 |

## 2. Intent and ownership

The one spelling of a field's status, so every field component exposes the same `field-status`
part on its help and error lines.

- **Owns:** the two lines, their `field-status` part, and whether an empty line is shown.
- **Does not own:** validation (a `Form` or the caller computes `error`), the danger color of the
  control (the caller's state class), or the field's layout.

## 3. Public concepts

| Concept | Closed values or type | Default | Meaning | Invalid value |
|---|---|---|---|---|
| `help` | text | `""` | The first line: a help text, or `Field`'s current value | n/a |
| `error` | text | `""` | The second line: the error message | n/a |
| `helpClass` | class list | `""` | The caller's class for the first line (`ttf-help`) | n/a |
| `errorClass` | class list | `""` | The caller's class for the second line (`ttf-error`) | n/a |
| `hideEmpty` | boolean | false | Leave out a line whose text is empty | n/a |

## 4. Behavior rules

| Id | Rule | Reason |
|---|---|---|
| FR1 | The component MUST draw `help` then `error`, each one `Text` with part `field-status` and its class. | One part for the status block, styled together or apart. |
| FR2 | With `hideEmpty`, a line whose text is empty MUST be absent from the tree; it MUST come back in place when its text is set. | The text fields show a line only when there is one. |
| FR3 | The component MUST add no node of its own: the lines are children of the caller's parent, at the instance's position. | Composing it must not change a field's scene tree. |

## 5. Accessibility rules

| Id | Rule | Criterion |
|---|---|---|
| AR1 | The error is rendered as text, so the danger color is never the only signal. | 1.4.1 |

## 6. Anatomy, parts and theming

| Part | Mapping | Notes |
|---|---|---|
| `field-status` | part (`::part(field-status)` on the field component) | Both lines; their classes tell them apart. |

- **Theme keys:** none of its own; the caller's sheet styles the lines.

## 7. Relationships

- **Composes:** nothing; a two-root fragment with conditional roots.
- **Used by:** `Field` (both lines always), `TextField` and `TextAreaField` (`hideEmpty`).
- **Families:** Form Controls.

## 8. Verification map

| Rule | Test | States | Failure signal |
|---|---|---|---|
| FR1, FR3 | `library_field_parts` (the Field family keeps its trees) | rest | A wrapper node, wrong order |
| FR2 | `codegen_multi_root_runtime` (a conditional root attaches and detaches in place) | empty, filled | A line in the wrong position, or a stale one |
| AR1 | Evidence gap: no accessibility snapshot test | error | Color-only error |

## 9. Current state

`packages/tessera-ui/FieldStatus.tsx` implements it; it is also in the bundled library registry beside
`Field`. Gaps: no status icon (the Astryx anatomy's detached icon), no accessibility snapshot test.

## 10. Decisions and open questions

- **DEC1:** A multi-root component with conditional roots instead of a wrapper (ADR-132): `Field`
  keeps both lines in place, the text fields show a line only when it has text.
- **Open:** a status icon part, once a field needs one.
