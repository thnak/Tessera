# ComplexSelector (and ComplexSelectorOption)

```text
---
component: ComplexSelector (and ComplexSelectorOption)
family: Form Controls
tier: 5
status: implemented-pending-verification
implementation: complete, packages/tessera-ui/ComplexSelector.tsx, ComplexSelectorOption.tsx, complexselector.css
verified_by: [library_form_selectors (lowering, validation, codegen, class coverage); gallery_wavec_runtime (headless runtime)]
---
```

The rich-option variant of the [Selector](Selector.md) contract: each option carries a description
line. Same popup model as [Select](Select.md) (declarative `<Overlay>`,
[ADR-081](../../../decisions/ADR-081-declarative-overlay-element.md)). Catalogue row:
[form-controls](../../design/component-catalogue/form-controls.md).

## 1. Contract at a glance

| Aspect | Contract | Rules |
|---|---|---|
| Props | `label`, `options` (`ComplexOptionRec[]`), `disabledOptions`, `placeholder`, `defaultValue`, `value`, `controlled`, `disabled`, `onChange` | section 3 |
| Behavior | The trigger shows the chosen label and description; a listbox of two-line rows; choosing sets, reports and closes | FR1 to FR6 |
| Accessibility | `button` trigger, `listbox` popup of `option`s named by their label | AR1 to AR3 |
| Compatibility | A closed prop value is never removed in a minor release | AV1 |

## 2. Intent and ownership

Use it when the choice needs explaining ("Pro: for teams"). It is not [Select](Select.md) (labels only)
and not a menu of actions ([Menu](Menu.md)).

- **Owns:** the open state, the value when uncontrolled, the trigger text, the rows' two-line layout.
- **Does not own:** placement, dismissal and focus restoration (the overlay host).

## 3. Public concepts

| Concept | Closed values or type | Default | Meaning | Invalid value |
|---|---|---|---|---|
| `label` | string | required | Name of the trigger and the listbox | n/a |
| `options` | `ComplexOptionRec[]` (`{ label, description }`) | `[]` | The closed list; the value is the 1-based position; an empty description draws one line | unknown record key is a compile error |
| `disabledOptions` | `int[]` | `[]` | 1-based positions that cannot be chosen | out of range ignored |
| `placeholder` | string | `"Select"` | Shown at value 0 | n/a |
| `defaultValue` / `value` / `controlled` | `int` / `int` / bool | 0 / 0 / false | Uncontrolled seed; the controlled value | out of range shows the placeholder |
| `disabled` | bool | false | The trigger does not open | n/a |
| `onChange` | `(value: int) => void` | none | The chosen 1-based position | n/a |

## 4. Behavior rules

| Id | Rule | Reason |
|---|---|---|
| FR1 | Closed, the trigger MUST show the chosen row's label and non-empty description, or `placeholder` at 0. | The value is the control's visible state. |
| FR2 | A click, ArrowDown or ArrowUp on the trigger MUST open the listbox; a click while open MUST close it. | Disclosure pattern. |
| FR3 | Choosing an enabled row MUST report its position, set it when uncontrolled and close the popup. | One action per choice. |
| FR4 | A disabled row MUST NOT report and MUST be skipped by the arrows. | Disabled contract. |
| FR5 | Escape, an outside press and a blur MUST close the popup and return focus to the trigger. | Host contract. |
| FR6 | A disabled ComplexSelector MUST NOT open and MUST report `aria-disabled`. | Disabled contract. |
| AV1 | A theme may restyle the trigger, the rows and the popup; it may not change the pattern or the 24 px minimum target. | Interaction is portable. |
| PR1 | A closed ComplexSelector MUST own no popup node. | The host creates a layer on first use. |

States: open `tcs-open`, chosen row `aria-selected`/`tcs-opt-on` (accent edge plus raised surface), disabled `aria-disabled`/`tcs-disabled`. ORD1: `disabled` beats open.

## 5. Accessibility rules

| Id | Rule | Criterion |
|---|---|---|
| AR1 | The trigger is a `button` named by `label` with `aria-expanded` and `aria-haspopup="listbox"`; its text is a polite live region. | 4.1.2, 4.1.3 |
| AR2 | The popup is a `listbox` named by `label`; a row is an `option` named by its label (the description is visual) with `aria-selected`. | 4.1.2 |
| AR3 | Focus ring on trigger and rows; targets at least 24 px; the chosen row is not colour alone. | 2.4.7, 2.5.8, 1.4.1 |

## 6. Anatomy, parts and theming

| Part | Mapping | Notes |
|---|---|---|
| `tcs-trigger` | target | The `button` box. |
| `tcs-text`, `tcs-desc`, `tcs-placeholder` | inherits | Value label, muted description, placeholder. |
| `tcs-chevron` | target | Trailing indicator. |
| `tcs-popup`, `tcs-opt*` | none (reason: reachability-gap) | Mounted in the overlay layer (component-parts-v1 section 2). |

Tokens read: as [MultiSelector](MultiSelector.md) plus `--font-size-label` for the description.

## 7. Relationships

Composes `ComplexSelectorOption`, `Overlay`; hooks `useState`, `useRef`; needs the built-in `OverlayService`.

## 8. Verification map

| Rule | Test | Failure signal |
|---|---|---|
| FR2, AR1, AR2 | `library_form_selectors` (Overlay, anchor, roles, record option list lowers) | wrong IR |
| Section 6 | `library_form_selectors` class coverage of `complexselector.css` | unstyled class |
| FR1, FR3 to FR6, AR3 | `gallery_wavec_runtime` (`test_complexselector`: trigger text, open/close, disabled row, keyboard choice, focus return) | wrong state |

## 9. Current state

Implemented, and run headless (`gallery_wavec_runtime`, `test_complexselector` in `samples/gallery/wavec_selector_tests.cpp`): placeholder at 0, two-line rows with the description drawn only when non-empty, a disabled row that reports nothing and is skipped by End, Escape without `onChange`, Enter on Pro reporting 2 and showing the chosen label plus description in the trigger, and a second trigger click closing without a report. Gaps:

- **Position, not string, values** (#1091), as Select.
- **No start icon or caller-rendered start content** from the catalogue row: a slot child cannot reach its parent's row yet (Select DEC2).
- **Record options are confirmed** (issue #1610, ADR-134): a caller passes an array of object literals, a `useState<ComplexOptionRec[]>` initialised with object literals, or a `filter`/`slice`/`sort` of one, and the `.map` reads `option.label`; `library_form_selectors` lowers, validates and generates each form.
- Focus enters on the first enabled option, and the popup width is a minimum (Select, section 9).

## 10. Decisions and open questions

- DEC1: a record option rather than parallel `options`/`descriptions` arrays: the record keeps a row's label and description together, which list indexing (ADR-134) would also allow but not enforce.
- Open: a start-icon field on the record once an `Icon` can be placed from data.
