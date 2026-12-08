---
component: PinInput
family: Form Controls
tier: 3
status: implemented-pending-verification
implementation: partial, implemented-pending-verification, packages/tessera-ui/PinInput.tsx and pin-input.css
verified_by: []
---

# PinInput

## 1. Contract at a glance

| Aspect | Contract | Rules |
|---|---|---|
| Props | `label` (required), `length` 4 to 6, `mask`, `error`, `readOnly`, `disabled`, `onChange`, `onComplete` | FR1 to FR6 |
| Behavior | one-character cells, focus moves with typing and keys | FR1 to FR4 |
| Accessibility | a `group` of `textbox` cells | AR1 to AR3 |
| Themeability | parts `tpin`, `tpin-row`, `tpin-cell`, `tpin-input`, `tpin-error` | none |

## 2. Intent and ownership

`PinInput` enters a short code one character per cell. The subset cannot loop a count or split a string, so every cell is its own input.

- **Owns:** the cell values, focus movement between cells, the invalid look.
- **Does not own:** the caller reads the code through a `bind::` member (a string is not a callback payload); validation of the characters is the caller's.

## 3. Public concepts

| Concept | Closed values or type | Default | Meaning | Invalid value |
|---|---|---|---|---|
| `label` | string | required | group name; cells are "<label> digit n" | n/a |
| `length` | int 4 to 6 | 6 | cells drawn | below 4 draws 4, above 6 draws 6 |
| `mask` | bool | false | secure cells | n/a |
| `error` | string | "" | message below the row, invalid look | n/a |
| `readOnly`, `disabled` | bool | false | apply to every cell | n/a |
| `onChange` | () => void | none | after each cell edit | n/a |
| `onComplete` | () => void | none | an edit left every cell filled | n/a |

## 4. Behavior rules

| Id | Rule | Reason |
|---|---|---|
| FR1 | Each cell MUST hold at most one character (`maxLength` 1). | Single-character cells. |
| FR2 | A non-empty edit MUST move focus to the next drawn cell. | Typing flow. |
| FR3 | Backspace in an empty cell MUST clear the previous cell and focus it; ArrowLeft and ArrowRight MUST move focus. | Correction flow. |
| FR4 | `onComplete` MUST fire only when every drawn cell is non-empty after the edit. | Completion signal. |
| FR5 | A `disabled` PinInput MUST take no focus or input. | Disabled contract. |
| FR6 | A non-empty `error` MUST render its text. | Color is not the only signal. |

| State | Carried by | Painted by |
|---|---|---|
| invalid | `tpin-invalid` plus the error text | danger border |
| disabled | `aria-disabled`, `tpin-disabled` | opacity |
| focus-visible | `:focus-visible` on the input | focus-ring border and shadow |

- ORD1: disabled wins over readOnly.
- PR1: no allocation on the hot path beyond the handler's own state writes; the pointer and key handlers are pure setter and callback sequences.

## 5. Accessibility rules

| Id | Rule | Criterion |
|---|---|---|
| AR1 | The container MUST be a `group` named by `label`; each cell a `textbox` named "<label> digit n". | 4.1.2 |
| AR2 | Keyboard: typing, Backspace and arrows as FR2 and FR3; Tab also moves cell to cell. | 2.1.1 |
| AR3 | The error is text, shown below the row. | 1.4.1, 3.3.1 |

## 6. Anatomy, parts and theming

| Part | Mapping | Notes |
|---|---|---|
| tpin | target | root column |
| tpin-row | target | cell row |
| tpin-cell | target | cell wrapper (key handler) |
| tpin-input | target | the input |
| tpin-error | target | error text, also `field-status` |

- **Attributes:** `role="group"`, `aria-label` on the cells, `aria-disabled`.
- **Variables:** none.
- **Theme keys:** `base`, `disabled`.
- **Tokens read:** `--border-strong`, `--surface`, `--on-surface`, `--danger`, `--focus-ring`, `--radius-md`, `--border-width`, `--control-height`, `--space-*`, `--font-*`.

## 7. Relationships

Pattern of `TextField`. Hooks: `useState`, `useRef`.

## 8. Verification map

Evidence gap: no test is registered yet. The integrator registers a headless gallery test from `packages/tessera-ui/_registration/PinInput.txt` and the style rows in `library_controls_style`.

## 9. Current state

Implemented in the package and pending verification (not built or run when written). Gaps: no paste of a whole code across cells (no string split); no digit-only filter or `inputMode` (needs a conditional enum); no `autoFocus`; no default value.

## 10. Decisions and open questions

- DEC1: six fixed state cells instead of a list, because the subset has no count loop.
- Open: an engine string slice function would allow one input plus display cells.
