# FieldSet

The labelled group of related form controls (the HTML `fieldset` and `legend`), written against the [template](_template.md) and [forms-and-validation-v1.md](../forms-and-validation-v1.md) section 4.

```text
component: FieldSet
family: Form Controls
tier: 4
status: implemented-pending-verification
implementation: complete (packages/tessera-ui/FieldSet.tsx, fieldset.css)
verified_by: [pending: library_fieldset]
```

## 1. Contract at a glance

| Aspect | Contract | Rules |
|---|---|---|
| Props | `label`, `description`, `disabled`, children | section 3 |
| Behavior | Draws the legend, the optional description and the controls in one bordered group | FR1 to FR4 |
| Accessibility | `group` named by `label`, `aria-disabled` | AR1 to AR3 |
| Theming | Parts `tfs`, `tfs-legend`, `tfs-description`, `tfs-body`; theme tokens only | section 6 |
| Compatibility | Part names and prop names are API | AV1 |

## 2. Intent and ownership

A FieldSet gives a set of controls one name and one visual boundary, so a screen-reader user hears the group name when focus enters it.

- **Owns:** the legend, the description, the group role and the disabled look.
- **Does not own:** each control's own `disabled` (a component cannot push a prop into its Children slot, so the caller passes it), validation (a `Form`) and focus.

## 3. Public concepts

| Concept | Closed values or type | Default | Meaning | Invalid value |
|---|---|---|---|---|
| `label` | text | required | The legend and the group's accessible name | Compile error when missing |
| `description` | text | `""` | Help text under the legend, drawn only when non-empty | n/a |
| `disabled` | boolean | `false` | Dims the group and reports `aria-disabled` | n/a |
| children | Children slot | none | The controls | n/a |

## 4. Behavior rules

| Id | Rule | Reason |
|---|---|---|
| FR1 | The component MUST draw `label` as the legend. | A group is named visibly. |
| FR2 | The component MUST draw `description` only when it is non-empty. | No empty text run. |
| FR3 | With `disabled` the component MUST dim the group (`tfs-disabled`). | Visual state. |
| FR4 | The component MUST NOT take focus or handle keys. | The controls inside own interaction. |

| State | Carried by | Painted by |
|---|---|---|
| enabled | `tfs-enabled` | no rule |
| disabled | `tfs-disabled`, `aria-disabled` | `tfs` |

AV1: a theme may restyle every part; it may not remove the accessible name or the role.

## 5. Accessibility rules

| Id | Rule | Criterion |
|---|---|---|
| AR1 | The group MUST be a `group` named by `label`. | 1.3.1, 4.1.2 |
| AR2 | The group MUST report `aria-disabled` equal to `disabled`. | 4.1.2 |
| AR3 | The legend and description MUST be readable text on `--on-surface` / `--on-surface-muted`. | 1.4.3 |

## 6. Anatomy, parts and theming

| Part | Mapping | Notes |
|---|---|---|
| `tfs` | target | The bordered group |
| `tfs-legend` | target | The legend text |
| `tfs-description` | target | The help text |
| `tfs-body` | target | The controls column |

- **Attributes:** `role="group"`, `aria-label`, `aria-disabled`.
- **Variables:** none.
- **Theme keys:** `base`.
- **Tokens read:** `--space-*`, `--border-width`, `--border-strong`, `--radius-md`, `--font-*`, `--on-surface`, `--on-surface-muted`.

## 7. Relationships

Composes only intrinsics. Used inside a `Form` around `Field`s, `RadioOptions` or `CheckboxList`. No hooks.

## 8. Verification map

Evidence gap: the integrator registers the headless test (see `packages/tessera-ui/_registration/FieldSet.txt`); every FR and AR id above is covered by that test's role, name and state expectations until a numbered test exists.

## 9. Current state

Implemented in the package, not yet built or registered. `disabled` does not propagate to child controls (engine gap: no context).

## 10. Decisions and open questions

1. DEC1: The legend is a `Text` part, not a `legend` element, because no such intrinsic exists; the group `aria-label` carries the name.
