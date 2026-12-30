---
component: RangeSlider
family: Form Controls
tier: 3
status: partial
implementation: partial, packages/tessera-ui/RangeSlider.tsx and range-slider.css (pipeline-verified: library_forms_inputs forms_code_entries lowers/validates/generates; range-slider.css in library_controls_style)
verified_by: [library_forms_inputs, library_controls_style, gallery_slider_pointer]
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
| FR2 | A press MUST move the nearer thumb; a drag keeps moving it. The pointer maps over the thumb travel (`width - 2 * thumb`), so a press on the middle of a thumb does not move it. | One track, two thumbs. |
| FR3 | Arrows, PageUp/PageDown and Home/End on a thumb move that thumb as Slider does, clamped to the other thumb. In a right-to-left page the control mirrors, and so do the pointer and Left and Right. | Slider keys, as a browser. |
| FR4 | Callbacks MUST fire only when that value changes. | Same as Range. |
| FR5 | A `disabled` RangeSlider MUST NOT call a callback. | Disabled contract. |
| FR6 | With `controlled` the shown values MUST be `low` and `high`. | Controlled contract. |

| State | Carried by | Painted by |
|---|---|---|
| disabled | `aria-disabled`, `trs-disabled` | `--opacity-disabled` |
| thumb hover | `:hover` | `--accent-hover` border and `--surface-hover` fill |
| thumb active | `:active` | `--accent-pressed` border and `--surface-pressed` fill |
| thumb focus-visible | `:focus-visible` | `--focus-ring` outline at `--focus-ring-width`/`--focus-ring-offset` |

- ORD1: when both thumbs are equal, a press away from them moves the thumb on that side; a press on them waits for the drag: towards the minimum moves the low thumb, towards the maximum the high one.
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
- **Tokens read:** `--accent`, `--accent-hover`, `--accent-pressed`, `--border-strong`, `--surface-raised`, `--surface-hover`, `--surface-pressed`, `--border-width`, `--size-slider-track`, `--size-slider-thumb`, `--focus-ring`, `--focus-ring-width`, `--focus-ring-offset`, `--opacity-disabled`, `--space-2`, `--control-height-compact`.

## 7. Relationships

Look of `Range`; behavior mapping copied from `primitives/Slider` (not composed, see the file header). Hooks: `useState`.

## 8. Verification map

RangeSlider lowers with its page in `library_forms_inputs` (forms_code_entries: four state cells, View tree) and `range-slider.css` is in `library_controls_style`. `gallery_slider_pointer` drives the pointer through the generated `WaveAPage`. The other expectations in `_registration/RangeSlider.txt` are not yet run end to end.

## 9. Current state

Verified through the pipeline and, for the pointer, headless through `gallery_slider_pointer` (press on the track and the fill, drag of each thumb past both ends, a press on a thumb, equal thumbs, right-to-left pointer and keys). Callbacks are not exercised headless. Gaps: no vertical orientation (no `orientation` prop; the TSX maps the pointer on x only); one callback per thumb.

## 10. Decisions and open questions

- DEC1: not composed from two Sliders: a Slider owns its whole width and cannot pass the other value.
- DEC2: one callback per thumb, carrying that thumb's value.
- Open: a `minGap` prop?
