# ChartErrorBar

One value with its uncertainty range, drawn as a whisker: caps at the lower and upper bounds joined by a stem. A mark for a bar or point chart, placed in a plot whose value range it shares.

```text
component: ChartErrorBar
family: Data Visualization
tier: 1
status: implemented-pending-verification
implementation: complete (packages/tessera-ui/ChartErrorBar.tsx, chart-marks.css)
verified_by: [library_dataviz_marks]
```

## 1. Contract at a glance

| Aspect | Contract | Rules |
|---|---|---|
| Props | `label`, `value`, `lower`, `upper`, `min`, `max`, `series` | section 3 |
| Behavior | Whisker positioned by flex-grow shares of the value range | FR1 to FR4 |
| Accessibility | `img` named with value and range | AR1 to AR3 |
| Theming | Theme tokens only, no colour literals; parts in section 6 | section 6 |
| Compatibility | Closed prop values are never removed in a minor release | AV1 |

## 2. Intent and ownership

- **Owns:** whisker geometry from the shares and the accessible range text.
- **Does not own:** the axis, the grid or the plot (`BarChart` parts), value computation.

## 3. Public concepts

| Concept | Closed values or type | Default | Meaning | Invalid value |
|---|---|---|---|---|
| `label` | string | required | Name of the point | n/a |
| `value` | int | 50 | Central value, announced only | n/a |
| `lower`, `upper` | int | 40, 60 | Whisker bounds | clamped into min..max; `upper` raised to `lower` |
| `min`, `max` | int | 0, 100 | Value range of the host | must equal the host's range |
| `series` | int 1 to 4 | 1 | Theme color | no color |

## 4. Behavior rules

| Id | Rule | Reason |
|---|---|---|
| FR1 | The column MUST be five stacked boxes whose `flexGrow` are `max-upper`, cap, `upper-lower`, cap, `lower-min`. | No height is measured. |
| FR2 | `lower` and `upper` MUST be clamped into the range and `upper` MUST NOT be below `lower`. | A bad bound never inverts the stem. |
| FR3 | Caps MUST have a fixed height and the stem a fixed width. | Only the shares scale. |
| FR4 | The label MUST be drawn under the column. | Same layout as `Bar`. |
| AV1 | A theme may change colours, spacing and sizes; it may not remove the non-colour signal of a state. | Meaning must survive a monochrome theme. |

## 5. Accessibility rules

| Id | Rule | Criterion |
|---|---|---|
| AR1 | Role is `img`, name "label: value, lower to upper". | 1.1.1 |
| AR2 | The caps and stem carry no separate text. | 4.1.2 |
| AR3 | Not focusable. | 2.1.1 |

## 6. Anatomy, parts and theming

Starting anatomy from the [catalogue](../../design/component-catalogue/data-visualization.md).

| Part | Mapping | Notes |
|---|---|---|
| `tcerr` | target | Root |
| `tcerr-column` | target | Share stack |
| `tcerr-gap` | inherits | Spacers above and below |
| `tcerr-cap` | target | Upper and lower cap |
| `tcerr-stem` | target | Whisker |
| `tcerr-label` | target | Name under the column |

- **Attributes:** `role="img"`, `aria-label`.
- **Variables:** none.
- **Tokens read:** `--accent`, `--success`, `--warning`, `--danger`, `--on-surface-muted`, font tokens.

## 7. Relationships

Shares the value-range convention of `Bar` and the series colors of `ChartSwatch`; sits beside the `BarChart` plot.

## 8. Verification map

| Rule | Test | States | Failure signal |
|---|---|---|---|
| FR1 to FR4, AR1 to AR3 | `library_dataviz_marks` (lowers, validates, props, css parts); layout numbers wait for the headless runtime test (see `_registration/ChartErrorBar.txt`) | default | Lowering error, missing part rule |

## 9. Current state

`packages/tessera-ui/ChartErrorBar.tsx` and `chart-marks.css` implement the component; not built or registered in the gallery yet.

- Horizontal orientation and asymmetric marker dot not drawn.
- No overlay of a bar and its whisker in one column (needs positioned stacking inside `Bar`).

## 10. Decisions and open questions

- **DEC1:** Boxes and flex-grow shares, no path, per chart-node-v1 section 11.
- **Open:** composing with `Bar` in one column.
