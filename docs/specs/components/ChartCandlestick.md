# ChartCandlestick

One open-high-low-close candle: wicks to the high and low and a body between open and close, colored by direction. The box-based mark; the options-driven stock chart with volume, indicators and a business-time axis is the C++ `StockChartRaster` ([chart-companion-types.md](../../design/chart-companion-types.md) section 2).

```text
component: ChartCandlestick
family: Data Visualization
tier: 1
status: implemented-pending-verification
implementation: complete (packages/tessera-ui/ChartCandlestick.tsx, chart-marks.css)
verified_by: [library_dataviz_marks]
```

## 1. Contract at a glance

| Aspect | Contract | Rules |
|---|---|---|
| Props | `label`, `open`, `high`, `low`, `close`, `min`, `max` | section 3 |
| Behavior | Wicks and body by flex-grow shares; up or down class | FR1 to FR4 |
| Accessibility | `img` named with all four prices and direction | AR1 to AR3 |
| Theming | Theme tokens only, no colour literals; parts in section 6 | section 6 |
| Compatibility | Closed prop values are never removed in a minor release | AV1 |

## 2. Intent and ownership

- **Owns:** candle geometry from the shares, direction and the accessible text.
- **Does not own:** the time axis, volume pane, indicators (`StockChartRaster`), the plot and axis.

## 3. Public concepts

| Concept | Closed values or type | Default | Meaning | Invalid value |
|---|---|---|---|---|
| `label` | string | required | Time or name under the candle | n/a |
| `open`, `close` | int | 50, 55 | Body ends | clamped into min..max |
| `high`, `low` | int | 60, 40 | Wick ends | clamped, widened to contain the body |
| `min`, `max` | int | 0, 100 | Price range of the host | must equal the host's range |

## 4. Behavior rules

| Id | Rule | Reason |
|---|---|---|
| FR1 | The column MUST be five boxes with `flexGrow` `max-high`, `high-top`, body span, `bottom-low`, `low-min`. | No height is measured. |
| FR2 | The root MUST carry `tcandle-up` when `close >= open`, otherwise `tcandle-down`. | Direction is a class, a theme paints it. |
| FR3 | `high` and `low` MUST contain the body after clamping. | Inconsistent data never draws a wick through the body backwards. |
| FR4 | A zero-span body (doji) MUST keep a minimum height from the stylesheet. | It stays visible. |
| AV1 | A theme may change colours, spacing and sizes; it may not remove the non-colour signal of a state. | Meaning must survive a monochrome theme. |

## 5. Accessibility rules

| Id | Rule | Criterion |
|---|---|---|
| AR1 | Role is `img`, name "label: open O, high H, low L, close C, up|down". | 1.1.1 |
| AR2 | Direction is in the name, not only the color. | 1.4.1 |
| AR3 | Not focusable. | 2.1.1 |

## 6. Anatomy, parts and theming

Starting anatomy from the [catalogue](../../design/component-catalogue/data-visualization.md).

| Part | Mapping | Notes |
|---|---|---|
| `tcandle` | target | Root, with `tcandle-up` or `tcandle-down` |
| `tcandle-column` | target | Share stack |
| `tcandle-gap` | inherits | Spacers above and below |
| `tcandle-wick` | target | High and low wicks |
| `tcandle-body` | target | Open-close body; colored by direction |
| `tcandle-label` | target | Name under the candle |

- **Attributes:** `role="img"`, `aria-label`.
- **Variables:** none.
- **Tokens read:** `--success`, `--danger`, `--on-surface-muted`, `--radius-sm`, font tokens.

## 7. Relationships

Alternative box-path mark to `StockChartRaster`; shares the range convention of `Bar`.

## 8. Verification map

| Rule | Test | States | Failure signal |
|---|---|---|---|
| FR1 to FR4, AR1 to AR3 | `library_dataviz_marks` (lowers, validates, props, css parts); layout numbers wait for the headless runtime test (see `_registration/ChartCandlestick.txt`) | up, down, doji | Lowering error, missing part rule |

## 9. Current state

`packages/tessera-ui/ChartCandlestick.tsx` and `chart-marks.css` implement the component; not built or registered in the gallery yet.

- Hollow-up cue and OHLC stem form exist only in the C++ stock raster.
- No time axis in TSX.

## 10. Decisions and open questions

- **DEC1:** Up color is the success token and down the danger token; a theme may swap them (AV1 keeps the name signal).
- **Open:** hollow candles for monochrome themes.
