# ValidationSummary

The form-level error list ([forms-and-validation-v1.md](../forms-and-validation-v1.md) section 3: submit "announces an error summary"), written against the [template](_template.md).

```text
component: ValidationSummary
family: Feedback and Status
tier: 4
status: implemented-pending-verification
implementation: complete (packages/tessera-ui/ValidationSummary.tsx, validationsummary.css)
verified_by: [pending: library_validationsummary]
```

## 1. Contract at a glance

| Aspect | Contract | Rules |
|---|---|---|
| Props | `label`, `errors`, `polite`, `onSelect` | section 3 |
| Behavior | Renders a heading and one link per error; nothing when `errors` is empty | FR1 to FR4 |
| Accessibility | `alert` live region, `list` of `listitem` with `link`s | AR1 to AR4 |
| Theming | Parts `tvs`, `tvs-title`, `tvs-list`, `tvs-item`, `tvs-link`, `tvs-message`; theme tokens only | section 6 |
| Compatibility | Part names and prop names are API | AV1 |

## 2. Intent and ownership

A ValidationSummary lists the current errors and reports which one the user picked, so the caller can focus the matching field.

- **Owns:** the alert, the list, the keyboard click on each message and the empty case.
- **Does not own:** the errors themselves (a `Form`), moving focus to a field (the caller, with `r.focus()`) and the first-invalid-field focus on submit.

## 3. Public concepts

| Concept | Closed values or type | Default | Meaning | Invalid value |
|---|---|---|---|---|
| `label` | text | required | The heading and the alert name ("2 problems") | Compile error when missing |
| `errors` | list of text | `[]` | The messages, in order | n/a |
| `polite` | boolean | `false` | `aria-live="polite"` instead of `assertive` | n/a |
| `onSelect` | `(index: int) => void` | none | A message was activated; 0-based position in `errors` | n/a |

## 4. Behavior rules

| Id | Rule | Reason |
|---|---|---|
| FR1 | With an empty `errors` the component MUST render no alert, heading or list. | An alert must not announce an empty box. |
| FR2 | The component MUST render one `listitem` per error, in order. | Order is the form's. |
| FR3 | A click or Enter on a message MUST call `onSelect(index)`. | The caller focuses the field. |
| FR4 | The component MUST NOT call `onSelect` for any other input. | No stray focus moves. |

| State | Carried by | Painted by |
|---|---|---|
| empty | `errors` is empty | nothing painted |
| listing | `tvs` | `tvs`, `tvs-link` |
| focus-visible | `:focus-visible` | `tvs-link` |

AV1: a theme may restyle every part; it may not remove the accessible name or the role.

## 5. Accessibility rules

| Id | Rule | Criterion |
|---|---|---|
| AR1 | The block MUST be a `role="alert"` named by `label`, with `aria-live` `assertive` (or `polite` with `polite`). | 4.1.3 |
| AR2 | Each message MUST be a focusable `link` named by the message, inside a `list`. | 2.1.1, 4.1.2 |
| AR3 | Enter and click MUST activate a link (the runtime's keyboard click for `link`). | 2.1.1 |
| AR4 | The focus ring MUST be visible. | 2.4.7 |

## 6. Anatomy, parts and theming

| Part | Mapping | Notes |
|---|---|---|
| `tvs` | target | The alert block |
| `tvs-title` | target | The heading |
| `tvs-list` | target | The list |
| `tvs-item` | target | One list item |
| `tvs-link` | target | The activatable row |
| `tvs-message` | target | The message text |

- **Attributes:** `role="alert"`, `aria-live`, `aria-label`, `role="list"`/`"listitem"`/`"link"`.
- **Variables:** none.
- **Theme keys:** `base`.
- **Tokens read:** `--danger`, `--surface-sunken`, `--accent`, `--focus-ring`, `--space-*`, `--border-width`, `--radius-md`, `--font-*`, `--on-surface`.

## 7. Relationships

Composes only intrinsics. Used with `Form`; the caller maps the index to a field ref. No hooks.

## 8. Verification map

Evidence gap: the integrator registers the headless test (see `packages/tessera-ui/_registration/ValidationSummary.txt`); every FR and AR id above is covered by that test's role, name and state expectations until a numbered test exists.

## 9. Current state

Implemented in the package, not yet built or registered. No focus by id: `onSelect(index)` plus the caller's ref is the only route. `length(errors) > 0` is the empty test; confirm the compiler accepts `length()` on a list prop.

## 10. Decisions and open questions

1. DEC1: Focus is the caller's, through `onSelect`, because TSX has no dynamic path or focus-by-id.
2. DEC2: The alert is hidden by not rendering, so the live region is created when errors appear and announced.
