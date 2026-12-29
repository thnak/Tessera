# ColorPicker

The inline colour chooser, written against the [template](_template.md), following the catalog row in [component library](../../design/component-library.md) section 3.

```text
---
component: ColorPicker
family: Form Controls
tier: 3
status: current
implementation: complete (packages/tessera-ui/ColorPicker.tsx, color-picker.css)
verified_by: [gallery_catalogue_runtime, color_ops, gallery_golden_pickers_light, gallery_golden_pickers_dark, gallery_golden_pickers_high_contrast, gallery_golden_pickers_rtl]
---
```

## 1. Contract at a glance

| Aspect | Contract | Rules |
|---|---|---|
| Props | `label`, `value`, `defaultValue`, `alpha`, `swatches`, `disabled`, `onChange` | section 3 |
| Behavior | Area, hue, alpha, hex field and swatches edit one colour | FR1 to FR7 |
| Accessibility | `slider`s, a `textbox` and a `radiogroup` in a named `group` | AR1 to AR4 |
| Theming | `tcp*` classes; `color-picker.css` | section 6 |
| Compatibility | Prop names, the value format | AV1 |

## 2. Intent and ownership

A field for choosing any colour by eye, by number or from a short list.

- **Owns:** hue, saturation, brightness and alpha while editing, the hex draft, the layout of its parts and their keys.
- **Does not own:** the value when `value` is set, where the picker is shown (put it in a `Popover` for a dropdown), the list of swatches.

## 3. Public concepts

| Concept | Closed values or type | Default | Meaning | Invalid value |
|---|---|---|---|---|
| `label` | text | required | Name of the group and prefix of every part's name | Compile error when missing |
| `value` | hex text | `""` | The caller's colour; `""` is uncontrolled | Ignored: the picker keeps its colour |
| `defaultValue` | hex text | `"#3366cc"` | The first colour | Black |
| `alpha` | bool | false | Show the alpha slider and write alpha | n/a |
| `swatches` | list of hex text | `[]` | Preset colours; each must be distinct | A bad one does nothing |
| `disabled` | bool | false | No edits | n/a |
| `onChange` | `(value: string) => void` | none | Every change | n/a |

Hex text is `#rgb`, `#rgba`, `#rrggbb` or `#rrggbbaa`, the `#` optional. `onChange` writes `#rrggbb` in lower case, and `#rrggbbaa` when alpha is below full. The conversions are the pure functions `hexToHsv` and `hsvToHex` ([ir-v1-expr 4.2](../ir-v1-expr.md)).

## 4. Behavior rules

| Id | Rule | Reason |
|---|---|---|
| FR1 | A press or drag in the area MUST set saturation from x and brightness from y, clamped to the box. | Direct manipulation. |
| FR2 | The hue MUST survive black, white and grey. | A drag through black must not reset the hue. |
| FR3 | A `value` that differs from the picker's colour MUST replace it. | Controlled form. |
| FR4 | The hex field MUST commit on Enter or blur, not while typing. | A half-typed colour is not a colour. |
| FR5 | A draft that is not a colour MUST mark the field invalid and MUST be dropped on blur. | No silent change. |
| FR6 | A swatch press MUST choose its colour, and the matching swatch MUST be checked. | State is visible. |
| FR7 | With `alpha` false the picker MUST NOT write an alpha byte. | The value format is predictable. |
| AV1 | A theme may restyle borders, radii and sizes; the colour gradients are content, not theme. | They show the colour being chosen. |
| PR1 | Editing MUST repaint only the picker's subtree. | A drag changes state every move. |

| State | Carried by | Painted by |
|---|---|---|
| focus | `:focus-visible` | `color-picker.css` |
| invalid draft | `aria-invalid` | `color-picker.css` |
| chosen swatch | `aria-checked` | `color-picker.css` |
| disabled | `tcp-disabled`, `aria-disabled` | `color-picker.css` |

The area and the tracks are `direction: ltr` in every locale: a colour space has no reading direction.

## 5. Accessibility rules

| Id | Rule | Criterion |
|---|---|---|
| AR1 | The root is a `group` named `label`. | 1.3.1 |
| AR2 | The area is one focusable `slider` named "\<label> saturation N%, brightness M%" with `aria-valuenow` the saturation. Left/Right move saturation and Up/Down brightness by 1, by 10 with Shift; PageUp/PageDown move brightness by 10; Home/End set saturation to 0/100. | 2.1.1, 4.1.2 |
| AR3 | Hue and alpha are `slider`s named "\<label> hue" and "\<label> alpha" with the keys of the `Slider` primitive. | 2.1.1 |
| AR4 | The hex field is named "\<label> hex"; the swatches are a `radiogroup` of `radio`s named by their hex, one Tab stop with arrow roving. | 2.5.3 |

The area's two numbers are in its name because TSX has no `aria-valuetext`.

## 6. Anatomy, parts and theming

No `::part()` names: `intentional`, the classes are the contract of `color-picker.css`.

| Part | Mapping | Notes |
|---|---|---|
| `area` | none (intentional) | `tcp-area`; its colour is `--tcp-hue` |
| `thumb` | none (intentional) | `tcp-thumb` |
| `hueSlider`, `alphaSlider` | delegatesTo `primitives/Slider` | `tcp-hue`, `tcp-alpha`; the alpha gradient reads `--tcp-color` |
| `preview`, `hexInput` | none (intentional) | `tcp-preview`, `tcp-hex` |
| `swatch` | none (intentional) | `tcp-swatch` |

- **Variables:** `--tcp-hue` and `--tcp-color` are written by the component.
- **Tokens read:** `--surface`, `--on-surface`, `--border-strong`, `--border-width`, `--accent`, `--danger`, `--focus-ring*`, `--radius-md`, `--control-height*`, `--control-padding-x`, `--space-*`, `--opacity-disabled`, the font tokens.

## 7. Relationships

- **Composes:** `primitives/Slider`.
- **Families:** Form Controls, beside `RangeSlider`.

## 8. Verification map

| Rule | Test | States | Failure signal |
|---|---|---|---|
| FR1 to FR7, AR2 to AR4 | `gallery_catalogue_runtime` (keyboard and pointer through the real input pump) | all | Wrong name, value or report |
| The conversions | `color_ops` | n/a | A colour changes on the round trip |
| AV1, look | `gallery_golden_pickers_*` | light, dark, high contrast, RTL | Pixel diff |

The hue and alpha sliders measure their tracks through `onSizeChange`, so their pointer input needs the app to attach the layout observers, as any `Slider` does.

## 9. Current state

Complete. Not built: an eyedropper, other formats than hex, and a checkerboard behind the alpha track.

## 10. Decisions and open questions

- **DEC1:** Two pure functions rather than colour arithmetic in TSX: the arithmetic exceeds the helper node limit and would be expanded at every use.
- **DEC2:** Inline, not a popup: `Popover` composes it.
