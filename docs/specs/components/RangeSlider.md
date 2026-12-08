---
component: RangeSlider
family: Form Controls
tier: 3
status: implemented-pending-verification
implementation: partial, implemented-pending-verification, packages/tessera-ui/RangeSlider.tsx and range-slider.css
verified_by: []
---

# RangeSlider

## 1. Contract at a glance

| Aspect | Contract | Rules |
|---|---|---|
| Props | `label` (required), `min`, `max`, `step`, `defaultLow`, `defaultHigh`, `low`, `high`, `controlled`, `disabled`, `onChangeLow`, `onChangeHigh` | FR1 to FR6 |
| Behavior | two thumbs, `min <= low <= high <= max` | FR1 to FR4 |
| Accessibility | a `group` holding two `slider` thumbs | AR1 to AR3 |
| Themeability | parts `trs`, `trs-track`, `trs-rest`, `trs-fill`, `trs-thumb` | none |

## 2. Intent and ownership

`RangeSlider` picks an interval of integers. It reuses the `Range` look and the `Slider` key and pointer mapping with one pointer owner for both thumbs.

- **Owns:** both values, the thumb choice on a press, the drag, the keys of each thumb.
- **Does not own:** the caller owns the values when `controlled`; the page owns the label.

## 3. Public concepts

| Concept | Closed values or type | Default | Meaning | Invalid value |
|---|---|---|---|---|
| `label` | string | required | group name; thumbs are "<label> minimum" and "<label> maximum" | n/a |
| `min`, `max`, `step` | int | 0, 100, 1 | bounds and step | values clamped |
| `defaultLow`, `defaultHigh` | int | 0, 100 | start values | clamped |
| `low`, `high` | int | 0, 100 | controlled values | clamped |
| `controlled` | bool | false | caller owns the values | n/a |
| `disabled` | bool | false | dims, `aria-disabled` | n/a |
| `onChangeLow`, `onChangeHigh` | (value: int) => void | none | next value of that thumb, only on change | n/a |

## 4. Behavior rules

| Id | Rule | Reason |
|---|---|---|
| FR1 | `low` MUST stay in [min, high] and `high` in [low, max]; thumbs never cross. | Interval invariant. |
| FR2 | A press MUST move the nearer thumb (low when left of low, high when right of high); a drag keeps moving it. | One track, two thumbs. |
| FR3 | Arrows, PageUp/PageDown and Home/End on a thumb move that thumb as Slider does, clamped to the other thumb. | Slider keys. |
| FR4 | Callbacks MUST fire only when that value changes. | Same as Range. |
| FR5 | A `disabled` RangeSlider MUST NOT call a callback. | Disabled contract. |
| FR6 | With `controlled` the shown values MUST be `low` and `high`. | Controlled contract. |

| State | Carried by | Painted by |
|---|---|---|
| disabled | `aria-disabled`, `trs-disabled` | opacity |
| thumb hover | `:hover` | opacity |
| thumb focus-visible | `:focus-visible` | focus-ring border and shadow |

- ORD1: when both thumbs are equal a press at or right of the value moves the high thumb, left of it the low thumb.
- PR1: no allocation on the hot path beyond the handler's own state writes; the pointer and key handlers are pure setter and callback sequences.

## 5. Accessibility rules

| Id | Rule | Criterion |
|---|---|---|
| AR1 | The container MUST be a `group` named by `label`; each thumb a focusable `slider` with `aria-valuenow/min/max` (low max = high value, high min = low value). | 4.1.2 |
| AR2 | Keys as FR3. | 2.1.1 |
| AR3 | The focused thumb shows a ring; the interval is also in the values, not only the fill color. | 1.4.1, 2.4.7 |

## 6. Anatomy, parts and theming

| Part | Mapping | Notes |
|---|---|---|
| trs | target | group |
| trs-track | target | bar row |
| trs-rest | target | unselected bar, two |
| trs-fill | target | selected bar between thumbs |
| trs-thumb | target | thumb, two |

- **Attributes:** `role="group"`, `role="slider"`, `aria-valuenow`, `aria-valuemin`, `aria-valuemax`, `aria-disabled`.
- **Variables:** none.
- **Theme keys:** `base`, `disabled`.
- **Tokens read:** `--accent`, `--border-strong`, `--surface-raised`, `--border-width`, `--focus-ring`, `--space-2`, `--control-height-compact`.

## 7. Relationships

Look of `Range`; behavior mapping copied from `primitives/Slider` (not composed, see the file header). Hooks: `useState`.

## 8. Verification map

Evidence gap: no test is registered yet. The integrator registers a headless gallery test from `packages/tessera-ui/_registration/RangeSlider.txt` and the style rows in `library_controls_style`.

## 9. Current state

Implemented in the package and pending verification (not built or run when written). Gaps: no vertical orientation; the pointer maps over the whole track width including the thumb widths (as Range); one scalar per callback.

## 10. Decisions and open questions

- DEC1: not composed from two Sliders: a Slider owns its whole width and cannot pass the other value.
- DEC2: two callbacks because a callback carries one scalar.
- Open: a `minGap` prop?
