# Chart components v1

**Status:** partly implemented (issue #1076, tag m5-chart2). **Scope:** the TSX chart components of
`packages/tessera-ui`: the shared axis, grid and legend parts and the `BarChart`. The Sparkline, Line
and Area components over the C++ rasters of [`chart-line-v1.md`](chart-line-v1.md) are **not built**;
section 5 states the engine gap that blocks them and the follow-up that owns it.

Normative for the parts' props, accessibility exposure and style hooks. Drawing model:
[`chart-node-v1.md`](chart-node-v1.md) section 11 (bars and markers stay on `fill_rect`, no path).

## 1. Shared parts (written once)

[`chart-node-v1.md`](chart-node-v1.md) section 11 requires axis, grid and legend to be shared by every chart.
They are five small TSX components with one stylesheet, `chart.css` (theme tokens only, no color
literals, enforced by `library_controls_style`).

| Component | Props | What it draws |
| --- | --- | --- |
| `ChartGrid` | none | Five hairlines at 0, 25, 50, 75 and 100 percent of the plot height. Fills a positioned parent. |
| `ChartAxisY` | `min`, `max` (int, 0 and 100) | Five tick labels, `max` at the top to `min` at the bottom, at the grid's five positions. Quarter ticks use integer division. |
| `ChartAxisX` | `start`, `mid`, `end` (string) | Up to three labels under the plot; an empty label keeps its slot. |
| `ChartLegend` | children | A row of items; a `group` named "Legend". |
| `LegendItem` | `label`, `series` (int 1 to 4, default 1) | A swatch and the series name. |

**Series colors.** `series` 1 to 4 map to the theme tokens `--accent`, `--success`, `--warning` and
`--danger` through `tchart-s1` to `tchart-s4`. Charts and legends use the same classes, so a legend
agrees with its chart by construction, and every theme (including high contrast) restyles both.
Color is never the only carrier: bars and legend items always have a text name.

**Accessibility.** The axes, the grid and the swatches are hidden `presentation` boxes: their
information is in the chart's name and in each data point. None of the parts is focusable.

## 2. BarChart

`BarChart { label, max = 100, children }` with `Bar { label, value = 0, max = 100, series = 1 }`
children.

- Bars are boxes. A bar is a `tbar-rest` and a `tbar-fill` sharing the column by flex-grow in the
  proportion `max - value` to `value` (both clamped to 0..`max`), exactly like `ProgressBar`, so no
  height is measured and the layout engine does the scaling.
- **A `Bar`'s `max` must equal its chart's `max`.** The subset has no context to carry it; a mismatch
  scales that bar against the wrong range. The value axis starts at 0 and values are integers.
- Plot geometry: the value axis and a positioned plot of fixed 160 px height; the grid ends one label
  line above the plot bottom, where the bar labels sit, so gridlines and ticks align.
- Accessibility: the chart is a `group` named by `label`; each bar is an `img` named
  "<label>: <value>", so a screen reader gets every data point.
- Style hooks: `tbarchart`, `tchart-body`, `tchart-plot`, `tbarchart-bars`, `tbar`, `tbar-column`,
  `tbar-rest`, `tbar-fill`, `tbar-label`, `tchart-s<series>`.

## 3. Verification

- `gallery_charts_runtime` (headless, through the generated `ChartsPage`): roles, names, hidden
  axis/grid/swatches, five gridlines and ticks, one rest and fill per bar, shared series classes.
- `library_controls_style`: `chart.css` compiles with no diagnostics, reads only theme tokens, names no
  color literal and has a rule for every class the components set.
- Goldens `tests/golden/gallery/charts_{light,dark,high_contrast,rtl}.png`, generated on lavapipe
  (`--page charts`), compared by the existing `gallery_golden_*` CTest cases.

## 4. Non-goals of this step

- Area, Pie/Donut, crosshair and tooltip.
- Negative values, a non-zero axis origin, stacked or grouped bars, more than four series colors.
- A dynamic number of grid lines or ticks (the subset has no loop over a numeric range).

## 5. Not built: Sparkline, Line and Area components

The rasters of [`chart-line-v1.md`](chart-line-v1.md) are C++ (`SparklineRaster`, `LineChartRaster`: a
`PathRasterizer` RGBA8 raster and the quads that draw it). A TSX component cannot reach them yet:

1. **No dynamic path in the subset.** `Path` takes a literal `d` and the compiler embeds one SVG
   document per node at build time ([`jsx-intrinsics-v1/elements-other.md`](jsx-intrinsics-v1/elements-other.md)
   section 1), and the subset rejects computed arrays ([`jsx-subset-v1.md`](jsx-subset-v1.md) section
   8.3), so a polyline over streaming samples cannot be a `Path`.
2. **No native surface node.** The only route from a native raster to a node is `CustomElement`, which
   is a compiler schema entry without a runtime ([`custom-elements-v1.md`](custom-elements-v1.md) is
   proposed). The rasters need a node that owns an RGBA8 texture (`write_region` band uploads,
   device-loss `invalidate`) and exposes a `ChartSeriesRing` handle to developer C++.

Until a chart surface node exists, the streaming dashboard sample (`samples/stream_dashboard`) stays
on the C++ box chart node, and the TSX components here are the static, data-in-props half of the
track. The follow-up issue owns the surface node, the Sparkline, Line and Area components, the
dashboard move and its lavapipe re-baseline.
