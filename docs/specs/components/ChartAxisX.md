# ChartAxisX

The category or time axis of the chart parts: up to three labels under the plot.

```text
---
component: ChartAxisX
family: Content
tier: 1
status: current
implementation: complete, packages/tessera-ui/ChartAxisX.tsx, chart.css
verified_by: [library_behaviour_content]
---
```

## 1. Contract at a glance

| Aspect | Contract | Rules |
|---|---|---|
| Props | `start`, `mid`, `end` | section 3 |
| Behavior | Static | FR1 |
| Accessibility | Hidden from assistive technology | AR1 |
| Themeability | Theme tokens only, `chart.css` | section 6 |
| Compatibility | Part names and prop names are API | AV1 |

## 2. Intent and ownership

- **Owns:** the three label slots.
- **Does not own:** ticks, scales and data.

## 3. Public concepts

| Concept | Closed values or type | Default | Meaning | Invalid value |
|---|---|---|---|---|
| `start`, `mid`, `end` | string | `""` | Labels at the left, middle and right | an empty one keeps its slot |

## 4. Behavior rules

| Id | Rule | Reason |
|---|---|---|
| FR1 | The three slots MUST keep their places when a label is empty. | Stable layout |

| State | Carried by | Painted by |
|---|---|---|
| rest | `tchart-axis-x` | muted labels |

AV1: a theme may change colour, spacing and size; it may not remove the non-colour signal of a state.

## 5. Accessibility rules

| Id | Rule | Criterion |
|---|---|---|
| AR1 | A `presentation` box, `aria-hidden`: the labels belong to the data points. | 1.1.1 |

## 6. Anatomy, parts and theming

| Part | Mapping | Notes |
|---|---|---|
| `tchart-axis-x`, `tchart-xlabel` | target | Row and label |

- **Attributes:** `role="presentation"`, `aria-hidden`.
- **Variables:** none.
- **Theme keys:** `base`.
- **Tokens read:** on-surface-muted, font and spacing tokens.

## 7. Relationships

Sits under a chart plot, beside [ChartLegend](ChartLegend.md).

## 8. Verification map

`library_behaviour_content` covers AR1 and the label order; the empty slot is not measured.

## 9. Current state

Implemented. Evidence gap: no layout test of an empty slot.

## 10. Decisions and open questions

- DEC1: three labels, not a tick list; a scaled axis is the chart node's.
