---
component: Rating
family: Form Controls
tier: 2
status: implemented-pending-verification
implementation: partial, implemented-pending-verification, packages/tessera-ui/Rating.tsx and rating.css
verified_by: []
---

# Rating

## 1. Contract at a glance

| Aspect | Contract | Rules |
|---|---|---|
| Props | `label` (required), `max` 1 to 5, `half`, `defaultValue`, `value`, `controlled`, `readOnly`, `disabled`, `onChange(value: float)` | FR1 to FR6 |
| Behavior | click a star half or press arrows, Home and End to set a 0 to `max` value | FR1 to FR5 |
| Accessibility | focusable `slider` with `aria-valuenow/min/max` | AR1 to AR3 |
| Themeability | parts `trt`, `trt-star`, `trt-half`, `trt-glyph`; tokens only | none |

## 2. Intent and ownership

`Rating` collects or shows a small score as stars. It follows `Range`: one role-based `slider` whose value is a number, so assistive technology reads it as a value and not as five buttons.

- **Owns:** the value (uncontrolled), the step, the key handling and the star painting.
- **Does not own:** the caller owns the value when `controlled`; a theme owns the colors; the page owns the label text.

## 3. Public concepts

| Concept | Closed values or type | Default | Meaning | Invalid value |
|---|---|---|---|---|
| `label` | string | required | accessible name | n/a |
| `max` | int 1 to 5 | 5 | stars drawn and the top value | clamped to 1 to 5 |
| `half` | bool | false | half-star steps (0.5) | n/a |
| `defaultValue` / `value` | float | 0 | start value / controlled value | clamped to 0 to `max` |
| `controlled` | bool | false | the caller owns `value` | n/a |
| `readOnly` | bool | false | shows the value, ignores input, stays focusable | n/a |
| `disabled` | bool | false | dims, `aria-disabled`, no focus | n/a |
| `onChange` | (value: float) => void | none | next value, only when it changes | n/a |

## 4. Behavior rules

| Id | Rule | Reason |
|---|---|---|
| FR1 | A click on star n sets the value to n (right half, or any click without `half`) or n - 0.5 (left half with `half`). | Half steps need no pointer coordinates. |
| FR2 | ArrowRight and ArrowUp MUST add one step, ArrowLeft and ArrowDown subtract it, Home sets 0, End sets `max`; the value is clamped. | Slider keys. |
| FR3 | `onChange` MUST fire only when the value changes. | Same as Range. |
| FR4 | A `disabled` or `readOnly` Rating MUST NOT call `onChange` or change its value. | Locked control. |
| FR5 | With `controlled` the shown value MUST be `value`, not the internal state. | Controlled contract. |
| FR6 | A star beyond `max` MUST NOT be rendered. | No loop over a count in the subset. |

| State | Carried by | Painted by |
|---|---|---|
| on / off | glyph class `trt-on` or `trt-off` | accent or border-strong color |
| readOnly | `trt-readonly` | default cursor |
| disabled | `aria-disabled`, `trt-disabled` | opacity |
| focus-visible | `:focus-visible` | focus-ring shadow |

- ORD1: disabled wins over readOnly; both lock the value.
- PR1: no allocation on the hot path beyond the handler's own state writes; the pointer and key handlers are pure setter and callback sequences.

## 5. Accessibility rules

| Id | Rule | Criterion |
|---|---|---|
| AR1 | The root MUST be a focusable `slider` named by `label` with `aria-valuenow`, `aria-valuemin` 0 and `aria-valuemax` = `max`. | 4.1.2 |
| AR2 | Keyboard: arrows, Home, End as FR2. | 2.1.1 |
| AR3 | The value is carried by the star fill and by `aria-valuenow`, not by color alone; the focus ring is visible. | 1.4.1, 2.4.7 |

## 6. Anatomy, parts and theming

| Part | Mapping | Notes |
|---|---|---|
| trt | target | root slider |
| trt-star | target | one star (two halves) |
| trt-half | target | clipping hit box, left or right |
| trt-glyph | target | the star glyph, `trt-on` or `trt-off` |

- **Attributes:** `role="slider"`, `aria-valuenow`, `aria-valuemin`, `aria-valuemax`, `aria-disabled`.
- **Variables:** none.
- **Theme keys:** `base`, `disabled`.
- **Tokens read:** `--accent`, `--border-strong`, `--focus-ring`, `--radius-md`, `--space-2`, `--control-height-compact`, `--font-sans`.

## 7. Relationships

Pattern of `Range` and `primitives/Slider`. Hooks: `useState`. No overlay behavior.

## 8. Verification map

Evidence gap: no test is registered yet. The integrator registers a headless gallery test from `packages/tessera-ui/_registration/Rating.txt` and the style rows in `library_controls_style`.

## 9. Current state

Implemented in the package and pending verification (not built or run when written). Gaps: no `aria-readonly` (not in the attribute set yet); max is capped at 5 (no count loop); the star glyph depends on font coverage; RTL does not mirror the star order.

## 10. Decisions and open questions

- DEC1: a value of type float, not half-units, so `aria-valuenow` is the real score.
- DEC2: two hit boxes per star instead of reading `e.x`, to avoid target-local coordinate ambiguity.
- Open: should clicking the current value clear it?
