# FieldLabel

The label line of the tier-4 field stack of [ADR-064](../../../decisions/ADR-064-astryx-style-component-system.md)
item 3, written against the [template](_template.md). `Field`, `TextField` and `TextAreaField`
compose it (issue #1386). It is a multi-root component
([ADR-132](../../../decisions/ADR-132-multi-root-components.md)): it returns a fragment, so its line
lands directly in the caller's field container.

```text
component: FieldLabel
family: Form Controls
tier: 4
status: draft
implementation: complete (packages/tessera-ui/FieldLabel.tsx)
verified_by: [library_field_parts, codegen_multi_root_runtime]
```

## 1. Contract at a glance

| Aspect | Contract | Rules |
|---|---|---|
| Props | `label`, `className` | section 3 |
| Behavior | One `Text` line, placed in the caller's container with no node of its own | FR1, FR2 |
| Accessibility | Plain text; the control carries its accessible name | AR1 |
| Theming | `::part(field-label)`, plus the caller's class | section 6 |

## 2. Intent and ownership

The one spelling of a field's visible label, so every field component exposes the same
`field-label` part and a theme styles it once.

- **Owns:** the label line and its `field-label` part.
- **Does not own:** the accessible name of the control (its `aria-label`), the required marker
  (`Label` draws one; a field reports `aria-required` on its control), or the field's layout.

## 3. Public concepts

| Concept | Closed values or type | Default | Meaning | Invalid value |
|---|---|---|---|---|
| `label` | text | `""` | The visible label | n/a |
| `className` | class list | `""` | The caller's class for the line (`ttf-label` in the text fields) | n/a |

## 4. Behavior rules

| Id | Rule | Reason |
|---|---|---|
| FR1 | The component MUST draw `label` as one `Text` with part `field-label` and the class `className`. | One part name across every field. |
| FR2 | The component MUST add no node of its own: the `Text` is a child of the caller's parent, at the instance's position. | Composing it must not change a field's scene tree, layout or part matching. |

## 5. Accessibility rules

| Id | Rule | Criterion |
|---|---|---|
| AR1 | The line is plain text with no role; the control it labels carries the name. | 1.3.1 |

## 6. Anatomy, parts and theming

| Part | Mapping | Notes |
|---|---|---|
| `field-label` | part (`::part(field-label)` on the field component) | The label `Text`; the host side of the selector is the caller (`Field`, `TextField`, ...). |

- **Theme keys:** none of its own; the caller's sheet styles the line.

## 7. Relationships

- **Composes:** nothing; a one-node fragment.
- **Used by:** `Field`, `TextField`, `TextAreaField`.
- **Families:** Form Controls.

## 8. Verification map

| Rule | Test | States | Failure signal |
|---|---|---|---|
| FR1, FR2 | `library_field_parts` (the Field family keeps its trees; the part and class on the line) | rest | A wrapper node, or a missing part |
| FR2 | `codegen_multi_root_runtime` (a hostless instance appends its roots) | rest | An extra node |
| AR1 | Evidence gap: no accessibility snapshot test | all | Added role |

## 9. Current state

`packages/tessera-ui/FieldLabel.tsx` implements it; it is also in the bundled library registry beside
`Field` (src/compiler/lowering). Gaps: no accessibility snapshot test, no theme golden of its own (the
field goldens cover it).

## 10. Decisions and open questions

- **DEC1:** A multi-root component instead of a wrapper: the line must stay a direct child of the
  field container (ADR-132).
- **DEC2:** `className` is a prop, so the text fields keep their `ttf-label` class.
