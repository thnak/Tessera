# Label

The tier-1 form label of [ADR-064](../../../decisions/ADR-064-astryx-style-component-system.md)
item 3, written against the [template](_template.md). It is the visible text a control is named by,
with an optional required marker.

```text
component: Label
family: Form Controls
tier: 1
status: draft
implementation: complete (packages/tessera-ui/Label.tsx, label.css)
verified_by: [library_label_aspect]
```

## 1. Contract at a glance

| Aspect | Contract | Rules |
|---|---|---|
| Props | `label`, `required`, `requiredText` | section 3 |
| Behavior | Draws the label text and, with `required`, a trailing marker | FR1 to FR3 |
| Accessibility | Plain text; the control owns the label association; the marker is `aria-hidden` | AR1, AR2 |
| Theming | Three targets (`label`, `text`, `required`) | section 6 |
| Compatibility | The marker is decorative; a missing-label error is actionable | AV1 |

## 2. Intent and ownership

A Label is the text above or beside a control. It is the shared spelling of a form label so a
caller does not hand-write `<Text>` for each field, and so a theme has one class to target. It is
not the control and not the accessible-name mechanism: the control's `aria-label` (or a `Field`
that reaches it) associates the label.

- **Owns:** the text, the required marker and their layout.
- **Does not own:** the association between the label and the control (the control's `aria-label` or
  a `Field`), the error text (a `Field`), or the required state the control reports
  (`aria-required`).

## 3. Public concepts

| Concept | Closed values or type | Default | Meaning | Invalid value |
|---|---|---|---|---|
| `label` | text | required | The visible label | Compile error when missing |
| `required` | boolean | false | Draws a trailing marker | n/a |
| `requiredText` | text | `"*"` | The marker's text | n/a |

## 4. Behavior rules

| Id | Rule | Reason |
|---|---|---|
| FR1 | The component MUST draw `label` as one text run. | A label is one line of name. |
| FR2 | With `required`, the component MUST draw `requiredText` after the label, spaced so it reads as "Label *". | The marker is the visible cue; the control reports `aria-required` separately. |
| FR3 | The marker MUST be `aria-hidden`: the control already reports required, and a screen reader that reads "asterisk" adds noise. | An already-announced state should not be double-spoken. |
| AV1 | A theme may restyle the text and the marker's colour; it may not make the marker the only required signal, because `aria-required` on the control is the real one. | The state is on the control; the marker is a visual echo. |

| State | Carried by | Painted by |
|---|---|---|
| rest | `tlbl` | `text` |
| required | the marker node present | `required` |

## 5. Accessibility rules

| Id | Rule | Criterion |
|---|---|---|
| AR1 | The label is plain text with no role; the control associates it (`aria-label` or a `Field`). | 1.3.1 |
| AR2 | The required marker is `aria-hidden`; the control's `aria-required` is the only announcement. | 4.1.2 |

## 6. Anatomy, parts and theming

| Part | Mapping | Notes |
|---|---|---|
| `label` | target | The row (`tlbl`). |
| `text` | target | The label run (`tlbl-text`). |
| `required` | target | The marker run (`tlbl-required`). |

- **Attributes:** `aria-hidden="true"` on the marker.
- **Variables:** none yet.
- **Theme keys:** `base`, `state:required`.
- **Tokens read:** `--font-sans`, `--font-size-body`, `--line-height-body`, `--on-surface`,
  `--danger`, `--space-1`.

## 7. Relationships

- **Composes:** nothing; a two- or three-element leaf.
- **Hooks:** none.
- **Families:** Form Controls. Sits above `TextInput`/`TextArea`, and inside a `Field` when the field
  owns the label.

## 8. Verification map

| Rule | Test | States | Failure signal |
|---|---|---|---|
| FR1 | `library_label_aspect` (the label prop and the text) | rest | Wrong text |
| FR2, FR3 | Evidence gap: no runtime test for the marker | required | Marker visible to a11y, or missing |
| AV1 | Evidence gap: no golden per theme | all | Unreadable in one theme |
| AR1 | Evidence gap: no accessibility snapshot test | all | Added role |
| AR2 | Evidence gap: no marker `aria-hidden` test | required | "asterisk" read |

## 9. Current state

`packages/tessera-ui/Label.tsx` and `label.css` implement the component. `library_label_aspect`
lowers both this and `AspectRatio`, assigns identity, validates, generates, and checks the props and
the sheet.

Gaps: no runtime test for the marker, no theme golden, no accessibility snapshot proving the marker
is `aria-hidden`, and no association helper (the control still sets its own `aria-label`).

## 10. Decisions and open questions

- **DEC1:** A `label` prop, not children: the JSX subset gives `<Text>` one run, and a label is one
  run, so a `label` is the honest shape.
- **DEC2:** The marker is `requiredText` with a `"*"` default, so a locale or theme can choose the
  glyph without a new component.
- **Open:** whether Label should also emit the `aria-for` link to a control id once the id relation
  is expressible (it needs the control's id, which the component does not see today).
