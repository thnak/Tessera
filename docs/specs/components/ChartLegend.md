# ChartLegend

The shared legend of the chart parts: a row of swatch and series name.

```text
---
component: ChartLegend (and LegendItem)
family: Content
tier: 1
status: current
implementation: complete, packages/tessera-ui/ChartLegend.tsx, chart.css
verified_by: [library_behaviour_content]
---
```

## 1. Contract at a glance

| Aspect | Contract | Rules |
|---|---|---|
| Props | `ChartLegend{children}`, `LegendItem{label, series}` | section 3 |
| Behavior | Static | FR1 |
| Accessibility | `group` named "Legend"; hidden swatches | AR1, AR2 |
| Themeability | The four series colors of the theme, `chart.css` | section 6 |
| Compatibility | Part names and prop names are API | AV1 |

## 2. Intent and ownership

- **Owns:** the legend row and the swatch colour of a series.
- **Does not own:** the chart and the series data.

## 3. Public concepts

| Concept | Closed values or type | Default | Meaning | Invalid value |
|---|---|---|---|---|
| children | `LegendItem`s | none | The entries | n/a |
| `label` | string | required | Series name | none |
| `series` | 1 to 4 | 1 | Which theme colour | no swatch colour |

## 4. Behavior rules

| Id | Rule | Reason |
|---|---|---|
| FR1 | Items MUST be read in source order and take no focus. | Static content |

| State | Carried by | Painted by |
|---|---|---|
| rest | `tchart-s<series>` | swatch colour |

AV1: a theme may change colour, spacing and size; it may not remove the non-colour signal of a state.

## 5. Accessibility rules

| Id | Rule | Criterion |
|---|---|---|
| AR1 | The legend is a `group` named "Legend". | 1.3.1 |
| AR2 | The swatch MUST be hidden; the name carries the meaning. | 1.4.1 |

## 6. Anatomy, parts and theming

| Part | Mapping | Notes |
|---|---|---|
| `tchart-legend`, `tchart-legend-item` | target | Row and entry |
| `tchart-swatch`, `tchart-s1` to `tchart-s4` | target | Swatch |

- **Attributes:** `role="group"`, `aria-label`, `aria-hidden`.
- **Variables:** none.
- **Theme keys:** `base`.
- **Tokens read:** accent, success, warning, danger, spacing and font tokens (see `chart.css`).

## 7. Relationships

Used beside [ChartAxisX](ChartAxisX.md) by the chart components; [ChartSwatch](ChartSwatch.md) is the swatch alone.

## 8. Verification map

`library_behaviour_content` covers FR1, AR1 and AR2.

## 9. Current state

The group name "Legend" is fixed English text: there is no `label` prop to localize it.

## 10. Decisions and open questions

- DEC1: the four series colours are shared with the charts, so the two agree by construction.
