# Gauge

A scalar reading in a known range with a large readout. Drawn as a bar gauge, not an arc: the subset cannot quantise an angle (no int division, no dynamic conic gradient, no arc node). Built on the `Progress` primitive like `Meter`.

```text
component: Gauge
family: Feedback and Status
tier: 2
status: current
implementation: complete (packages/tessera-ui/Gauge.tsx, gauge.css)
verified_by: [gallery_wavea_runtime, gallery_golden_wavea_light, a11y_tree, schema_golden]
```

## 1. Contract at a glance

| Aspect | Contract | Rules |
|---|---|---|
| Props | `label`, `value`, `min`, `max`, `low`, `high`, `optimum`, `valueText` | section 3 |
| Behavior | Readout, zone-coloured bar, min and max scale labels | FR1 to FR4 |
| Accessibility | `meter` named "label: readout" with valuenow/min/max | AR1 to AR4 |
| Theming | Theme tokens only, no colour literals; parts in section 6 | section 6 |
| Compatibility | Closed prop values are never removed in a minor release | AV1 |

## 2. Intent and ownership

- **Owns:** bar geometry, zone colour, readout and scale.
- **Does not own:** value source, formatting, the arc form.

## 3. Public concepts

| Concept | Closed values or type | Default | Meaning | Invalid value |
|---|---|---|---|---|
| `label` | string | required | Name | n/a |
| `value`, `min`, `max` | int | 0, 0, 100 | Reading and range | value clamped |
| `low`, `high`, `optimum` | int | 0, 100, 50 | Zone thresholds | n/a |
| `valueText` | string | "" | Readout text | empty shows value |

## 4. Behavior rules

| Id | Rule | Reason |
|---|---|---|
| FR1 | The fill MUST share the track by `flexGrow` of `value-min` and `max-value`, clamped to the range. | No width is measured. |
| FR2 | Fill colour MUST follow the Meter zone rule (same region as `optimum` good, neighbouring warn, far bad). | Same semantics as Meter. |
| FR3 | The readout MUST show `valueText`, or the integer `value` when empty. | Formatting belongs to the caller. |
| FR4 | The scale labels MUST show `min` and `max` and be hidden from AT. | They duplicate valuemin/valuemax. |
| AV1 | A theme may change colours, spacing and sizes; it may not remove the non-colour signal of a state. | Meaning must survive a monochrome theme. |

| State | Carried by | Painted by |
|---|---|---|
| good / warn / bad | `tgau-good`, `tgau-warn`, `tgau-bad` | `tgau-fill` |

## 5. Accessibility rules

| Id | Rule | Criterion |
|---|---|---|
| AR1 | Role is `meter` with `aria-valuenow/min/max`. | 4.1.2 |
| AR2 | Name is "label: readout". | 4.1.2 |
| AR3 | Zone is colour only; callers who need it spoken put it in `valueText`. | 1.4.1 |
| AR4 | Not focusable. | 2.1.1 |

## 6. Anatomy, parts and theming

| Part | Mapping | Notes |
|---|---|---|
| `tgau` | target | Root |
| `tgau-readout` | target | Large readout |
| `tgau-box`, `tgau-zone` | inherits | Wrappers |
| `tgau-track`, `tgau-fill`, `tgau-rest` | target | Bar |
| `tgau-scale` | target | Min and max labels |

- **Attributes:** `role="meter"`, `aria-valuenow/min/max`, `aria-label`.
- **Variables:** none.
- **Theme keys:** `base`, `zone:good`, `zone:warn`, `zone:bad`.
- **Tokens read:** `--surface-sunken`, `--accent`, `--success`, `--warning`, `--danger`, `--on-surface`, `--on-surface-muted`, font tokens.

## 7. Relationships

Composes `Progress` (primitives/Progress.tsx). Sibling of `Meter`.

## 8. Verification map

| Rule | Test | States | Failure signal |
|---|---|---|---|
| FR1 to FR4, AR1 to AR4 | `gallery_wavea_runtime` (headless through `WaveAPage`: the meter role, "CPU: 62%" name, value 62 in 0..100, not focusable, warn zone class); `gallery_golden_wavea_light` (lavapipe pixels of the readout bar, warn fill 62% of the track, 0/100 scale labels); `library_controls_style` for `gauge.css`; `a11y_tree` and `schema_golden` for the `meter` role and token | warn (62 with low 50, high 80, optimum 20) | Wrong role, name, value, zone class or fill without a rule |

## 9. Current state

Implemented and verified: `packages/tessera-ui/Gauge.tsx, gauge.css` over the `Progress` primitive
with the engine `meter` role (trait row, schema token, TSX `role` prop). The wave A gallery page
draws the warn state (62 % with low 50, high 80, optimum 20); `gallery_wavea_runtime` checks the
role, name, range and zone class, and `gallery_golden_wavea_light` pins the pixels on lavapipe.
Chrome headless was unavailable on the verifying host, so no browser comparison is claimed; the
lavapipe golden is the visual evidence.

- Semicircular or ring arc not drawn (engine gap: needs an int division or a path/arc primitive).

## 10. Decisions and open questions

- **DEC1:** Closest honest form is a bar, documented rather than faked.
- **Open:** a ring via classes in 5 percent steps once int division exists.
