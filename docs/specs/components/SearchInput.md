# SearchInput

The tier-3 search box of [ADR-064](../../../decisions/ADR-064-astryx-style-component-system.md)
item 3, written against the [template](_template.md). It is `TextField` with `inputMode="search"`:
a text field whose keyboard is a search one.

```text
component: SearchInput
family: Form Controls
tier: 3
status: draft
implementation: complete (packages/tessera-ui/SearchInput.tsx, textfield.css)
verified_by: [library_text_variants]
```

## 1. Contract at a glance

| Aspect | Contract | Rules |
|---|---|---|
| Props | `label`, `defaultValue`, `placeholder`, `helper`, `required`, `disabled`, `onChange` | section 3 |
| Behavior | A single-line text field with the search keyboard mode | FR1, FR2 |
| Accessibility | `textbox` with `inputMode="search"`, named by `label`; the search landmark is the caller's | AR1, AR2 |
| Theming | Shares `textfield.css` (`ttf*`), adds the `tsrch` class | section 6 |
| Compatibility | No clear button of its own; the caller places one | AV1 |

## 2. Intent and ownership

A SearchInput is where a caller filters a list: a project search, a settings filter, a command
palette's field. It is `TextField` with `inputMode="search"` and a component of its own so the mode
is not forgotten.

- **Owns:** the `inputMode="search"` flag, the value state and the field's parts.
- **Does not own:** the clear affordance (the caller's `IconButton`), the search landmark
  (`role="search"` on the caller's container), or the filtering (the caller's data).

## 3. Public concepts

| Concept | Closed values or type | Default | Meaning | Invalid value |
|---|---|---|---|---|
| `label` | text | required | The accessible name | Compile error when missing |
| `defaultValue` | string | `""` | The uncontrolled initial text | n/a |
| `placeholder` | string | `""` | The placeholder shown while empty | n/a |
| `helper` | text | `""` | Help text below the field | n/a |
| `required` | boolean | false | Reports `aria-required` | n/a |
| `disabled` | boolean | false | No focus, no input | n/a |
| `onChange` | `() => void` | none | Reports each committed edit | n/a |

## 4. Behavior rules

| Id | Rule | Reason |
|---|---|---|
| FR1 | The field MUST set `inputMode="search"` on the intrinsic and keep the value in its own state. | The search keyboard mode is the component's reason to exist. |
| FR2 | The component MUST NOT add a clear button of its own; the caller places one. | A second tab stop inside a field is the caller's decision. |
| AV1 | A theme restyles it through `textfield.css`; it may not change the keyboard mode. | The mode is the contract; the look is not. |
| PR1 | Typing MUST repaint only the field, not the list it filters. | A search field that relayouts per keystroke is unusable. |

| State | Carried by | Painted by |
|---|---|---|
| rest | `ttf` | `textfield.css` |
| disabled | `ttf-disabled`, `aria-disabled` | `textfield.css` |

## 5. Accessibility rules

| Id | Rule | Criterion |
|---|---|---|
| AR1 | The field is a `textbox` with `inputMode="search"`, named by `label`. | 4.1.2 |
| AR2 | The search landmark (`role="search"`) is the caller's container; the field does not imply one. | 1.3.1 |

## 6. Anatomy, parts and theming

| Part | Mapping | Notes |
|---|---|---|
| `field` | delegatesTo TextField | Shares `textfield.css`; adds `tsrch`. |

- **Attributes:** `inputMode="search"`, `aria-label`, `aria-required`, `aria-disabled`.
- **Variables:** TextField's.
- **Theme keys:** TextField's.
- **Tokens read:** TextField's tokens.

## 7. Relationships

- **Composes:** the `TextInput` intrinsic, `Text`.
- **Hooks:** `useState` for the value.
- **Families:** Form Controls. Beside `TextField`, `PasswordInput` and `NumberInput`.

## 8. Verification map

| Rule | Test | States | Failure signal |
|---|---|---|---|
| FR1 | `library_text_variants` (the `inputMode` prop reaches a node) | rest | No search mode |
| FR2 | Evidence gap: no runtime test | rest | Extra button |
| AV1 | Evidence gap: no golden per theme | all | Unreadable in one theme |
| PR1 | Evidence gap: no repaint probe | typing | List relayouts |
| AR1, AR2 | Evidence gap: no accessibility snapshot | all | No name, implied landmark |

## 9. Current state

`packages/tessera-ui/SearchInput.tsx` implements the field and sets `inputMode="search"` on the
`TextInput`. `library_text_variants` lowers it as a project, assigns identity, validates, generates,
and checks that the search mode reaches the tree.

Gaps: no runtime test that the list it filters does not relayout per keystroke, no clear-button
contract test (the caller places it), no theme golden, no accessibility snapshot.

## 10. Decisions and open questions

- **DEC1:** A component of its own, not a `TextField` prop, so the search keyboard mode is the
  component's guarantee rather than a caller's discipline.
- **DEC2:** No clear button: a second tab stop inside a field belongs to the caller.
- **Open:** whether a `role="search"` container should be part of the component; today the caller
  wraps it, which keeps the field a field.
