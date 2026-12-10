# ChartSwatch

The series color chip, as a component of its own. It is the swatch of `LegendItem`, for a caller that lays out a key, a table column or a tooltip row itself.

```text
component: ChartSwatch
family: Data Visualization
tier: 1
status: implemented-pending-verification
implementation: complete (packages/tessera-ui/ChartSwatch.tsx; styles in chart.css)
verified_by: [library_dataviz_marks]
```

## 1. Contract at a glance

| Aspect | Contract | Rules |
|---|---|---|
| Props | `series` | section 3 |
| Behavior | One colored chip chosen from the four chart series colors | FR1 to FR2 |
| Accessibility | Hidden decorative box | AR1 to AR2 |
| Theming | Theme tokens only, no colour literals; parts in section 6 | section 6 |
| Compatibility | Closed prop values are never removed in a minor release | AV1 |

## 2. Intent and ownership

- **Owns:** the chip size and the series color mapping.
- **Does not own:** the series name or the legend layout (`ChartLegend`).

## 3. Public concepts

| Concept | Closed values or type | Default | Meaning | Invalid value |
|---|---|---|---|---|
| `series` | int 1 to 4 | 1 | Index into the shared series colors | other values paint no color (the chip stays transparent) |

## 4. Behavior rules

| Id | Rule | Reason |
|---|---|---|
| FR1 | The chip MUST use the classes `tchart-swatch` and `tchart-s<series>`, the same rules `LegendItem` uses. | A swatch and its chart agree by construction. |
| FR2 | The chip MUST NOT carry a name or text. | The caller supplies the series name beside it. |
| AV1 | A theme may change colours, spacing and sizes; it may not remove the non-colour signal of a state. | Meaning must survive a monochrome theme. |

## 5. Accessibility rules

| Id | Rule | Criterion |
|---|---|---|
| AR1 | Role is `presentation` and the box is `aria-hidden`. | 1.4.1 |
| AR2 | The caller puts the series name in text next to the chip. | 1.4.1 |

## 6. Anatomy, parts and theming

Starting anatomy from the [catalogue](../../design/component-catalogue/data-visualization.md).

| Part | Mapping | Notes |
|---|---|---|
| `tchart-swatch` | target | The chip |
| `tchart-s1` to `tchart-s4` | target | Series color, shared with the charts |

- **Attributes:** `role="presentation"`, `aria-hidden`.
- **Variables:** none.
- **Tokens read:** `--accent`, `--success`, `--warning`, `--danger`, `--radius-sm`, `--space-1`.

## 7. Relationships

Extracted from `LegendItem` (`ChartLegend.tsx`); `LegendItem` keeps its own markup so no existing page changes.

## 8. Verification map

| Rule | Test | States | Failure signal |
|---|---|---|---|
| FR1, FR2, AR1 | `library_dataviz_marks` (lowers, validates, props, css) | default | Lowering error or missing swatch rule |

## 9. Current state

`packages/tessera-ui/ChartSwatch.tsx` implements the component; the gallery page is pending (see `packages/tessera-ui/_registration/ChartSwatch.txt`).

## 10. Decisions and open questions

- **DEC1:** `LegendItem` is not rewritten to use `ChartSwatch` in this landing, to keep chart pages stable.
- **Open:** custom swatch shapes (line, dashed) once a part variant is needed.
