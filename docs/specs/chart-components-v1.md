# Chart components v1

**Status:** implemented and verified on lavapipe (issues #1076, #1087, #1110). **Scope:** the TSX chart components of
`packages/tessera-ui`: the shared axis, grid and legend parts, the `BarChart`, and the `LineChart`,
`AreaChart` and `Sparkline` surface boxes over the C++ rasters of [`chart-line-v1.md`](chart-line-v1.md) (section 5).

Normative for the parts' props, accessibility exposure and style hooks. Drawing model:
[`chart-node-v1.md`](chart-node-v1.md) section 11 (bars and markers stay on `fill_rect`, no path).

## 1. Shared parts (written once)

[`chart-node-v1.md`](chart-node-v1.md) section 11 requires axis, grid and legend to be shared by every chart.
They are five small TSX components with one stylesheet, `chart.css` (theme tokens only, no color
literals, enforced by `library_controls_style`).

| Component | Props | What it draws |
| --- | --- | --- |
| `ChartGrid` | none | Five hairlines at 0, 25, 50, 75 and 100 percent of the plot height. Fills a positioned parent. |
| `ChartAxisY` | `min`, `max` (float, 0 and 100; int literals widen) | Five tick labels, `max` at the top to `min` at the bottom, at the grid's five positions. See the label rule below. |
| `ChartAxisX` | `start`, `mid`, `end` (string) | Up to three labels under the plot; an empty label keeps its slot. |
| `ChartLegend` | children | A row of items; a `group` named "Legend". |
| `LegendItem` | `label`, `series` (int 1 to 4, default 1) | A swatch and the series name. |

**Series colors.** `series` 1 to 4 map to the theme tokens `--accent`, `--success`, `--warning` and
`--danger` through `tchart-s1` to `tchart-s4`. Charts and legends use the same classes, so a legend
agrees with its chart by construction, and every theme (including high contrast) restyles both.
Color is never the only carrier: bars and legend items always have a text name.

**Accessibility.** The axes, the grid and the swatches are hidden `presentation` boxes: their
information is in the chart's name and in each data point. None of the parts is focusable.

**Axis label rule (#1706).** `ChartAxisY`'s `min`/`max` are floats, so a metric whose range lives
below 1 (a fitness score over 0.25..0.75) labels its axis instead of truncating to integers.
The smallest decimal count (0..6) that makes a quarter step whole -- the exact rule of the C++
`chart_tick_decimals` in `chart_text.hpp`, evaluated on the step -- picks one uniform precision
per axis, printed with `toFixed`: 0.25..0.75 labels 0.750, 0.625, 0.500, 0.375, 0.250, 0..1 labels
1.00, 0.75, 0.50, 0.25, 0.00, and an integer step needs no fraction, so 0..100 still labels 100,
75, 50, 25, 0. The float is never printed directly (the shortest `std::to_chars` spelling would
leak binary noise and switch large magnitudes to exponent form).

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
  axis/grid/swatches, five gridlines and ticks (with their integer labels, #1706), one rest and
  fill per bar, shared series classes. `library_line_chart_runtime` pins the float labels
  (0.25..0.75) and the integer labels (0..1000) of `LineChart`/`AreaChart`/`BarChart` axes;
  `chart_line` pins a sub-integer `LineChartConfig` domain.
- `library_controls_style`: `chart.css` compiles with no diagnostics, reads only theme tokens, names no
  color literal and has a rule for every class the components set.
- Goldens `tests/golden/gallery/charts_{light,dark,high_contrast,rtl}.png`, generated on lavapipe
  (`--page charts`), compared by the existing `gallery_golden_*` CTest cases. The gallery driver
  attaches real surfaces (`samples/gallery/charts_host.hpp`: `make_line`, `make_area`,
  `make_sparkline`, `make_pie` by id through `ChartSurfaceHost`, ticked in-pass), so the goldens
  pin the drawn line, area fill, sparkline and pie/donut slices, not only the BarChart boxes.
  Engine pixels are pinned separately by `chart_line_golden`, `chart_area_golden` and
  `chart_pie_golden` (lavapipe). Chrome headless was unavailable on the verifying host, so no
  browser comparison is claimed; the lavapipe goldens are the visual evidence.

## 4. Non-goals of this step

- Crosshair and tooltip (Area and Pie/Donut are in section 5).
- Negative values, a non-zero axis origin, stacked or grouped bars, more than four series colors.
- A dynamic number of grid lines or ticks (the subset has no loop over a numeric range).

## 5. LineChart and Sparkline surface boxes (issues #1087, #1097)

The rasters of [`chart-line-v1.md`](chart-line-v1.md) are C++ and the subset has no dynamic path
([`jsx-subset-v1.md`](jsx-subset-v1.md) section 8.3), so a TSX component cannot draw a streaming
polyline. `LineChart` and `Sparkline` instead lay out the frame and reserve **one empty surface box**
with a required `id`; developer C++ makes the `ChartSurface` (`series()` is the ADR-040 handle it
appends to) and `ChartSurfaceHost::attach_by_id(root, id, surface)` binds it. The host updates,
paints and restores it per frame and sets the box's `img` name and value text.

| Component | Props | Parts |
| --- | --- | --- |
| `LineChart` | `label`, `id`, `min`, `max` (float; axis labels only, must equal the surface's `LineChartConfig` range) | `tlinechart`, `tchart-body`, `tchart-plot`, `tchart-surface`, shared axis and grid |
| `AreaChart` (#1110) | as `LineChart`; the surface is `ChartSurface::make_area` | `tareachart` (shares the `tlinechart` rules), the same body, plot, surface, axis and grid |
| `PieChart`, `DonutChart` (#1076) | `label`, `id`; the surface is `ChartSurface::make_pie` (`inner_ratio` > 0 for the donut) | `tpiechart` / `tdonutchart` (160 px square), `tpie-surface` |
| `Sparkline` | `label`, `id` | `tspark` (120 by 32 px) |

Accessibility: `LineChart` is a `group` named by `label`; the surface box and `Sparkline` are `img`s (a pie's
value text lists every slice with its value and share);
axis and grid are hidden. Size the raster to the box. Checked by `gallery_charts_runtime`.

## 5a. Chart (options-object surface)

`Chart { label, id }` is the frame of the options-object chart ([`chart-options-api.md`](../design/chart-options-api.md)
section 5): a `group` named by `label` holding one empty surface `img` box (`tchartx`, `tchartx-surface`, 360 by
220 px) that `ChartSurface::make_options` fills (bar, scatter, bubble). Type, series and options are a C++
`ChartSpec`, not props. Checked by `gallery_chart_options_runtime`; pixels by `chart_options_golden`.

## 6. Not built

- **`samples/stream_dashboard`** is a C++ scene, not a TSX app. `HostedStreamDashboard` (#1111, #1117) is
  its ChartSurface-hosted twin with lavapipe goldens; the box-segment scene stays for the CPU goldens,
  the allocation proof and the `--frames` CLI ([`chart-line-v1.md`](chart-line-v1.md) section 9).
- Crosshair, tooltip and on-chart pie labels stay as in section 4.
