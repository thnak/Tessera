# Chart options API

Status: step 1 landed (record, validation, TSX surface, bar and scatter drawing; section 5). Owner decision 2026-12-08: charts
are authored as an ApexCharts-style options object, `<Chart type options series />`, over the C++
`ChartSurface`, because TSX cannot draw dynamic paths. This note maps each option group to the C++
unit that computes it. Existing chart behavior and goldens are unchanged; the units below sit beside
[`chart-line-v1.md`](../specs/chart-line-v1.md), [`chart-series-v1.md`](../specs/chart-series-v1.md),
[`chart-node-v1.md`](../specs/chart-node-v1.md) and [`chart-components-v1.md`](../specs/chart-components-v1.md).
The **typed public surface** (each group as a Tessera record, closed value sets, defaults and
diagnostics, and the rule that no option is a free-form object) is
[`chart-options-typed.md`](../reference/chart-options-typed.md).

## 1. Shape

```tsx
<Chart
  type="bar"                       // line | area | bar | scatter | bubble | pie | donut
  series={[{ name: "Sales", data: [10, -5, 20] }]}
  options={{
    xaxis: { categories: ["Q1", "Q2", "Q3"] },
    yaxis: { min: -10, max: 20, tickAmount: 6 },
    plotOptions: { bar: { horizontal: false, stacked: false, stackType: "100" } },
    legend: { show: true },
    dataLabels: { enabled: false },
    annotations: { yaxis: [{ y: 0 }] },
    tooltip: { shared: true },
  }}
/>
```

The options object lowers to a plain record (IR `record` value) and the host calls the layout
units each frame the data or the plot rectangle changes. Layout is pure geometry in plot pixels
(origin at the plot rectangle, y down); drawing stays in the existing rasters.

## 2. Option to unit map

| Option | Unit | Header |
| --- | --- | --- |
| `yaxis.min/max/tickAmount`, auto range | `chart_nice_scale`, `chart_nice_ticks`: round ends and step (1, 2, 5, 10 times a power of ten), negatives, non-zero origin, `include_zero` for bars and areas | [`chart_scale.hpp`](../../include/tessera/ui/chart/chart_scale.hpp) |
| `xaxis.type: "datetime"` | `chart_time_ticks` over integer epoch seconds, UTC: fixed steps 1 s to 7 d, then month, quarter, year and decade steps on calendar starts | same |
| `xaxis.categories` | `chart_category_band`: the band each category owns | [`chart_bar_layout.hpp`](../../include/tessera/ui/chart/chart_bar_layout.hpp) |
| `plotOptions.bar` (`horizontal`, `stacked`, `stackType`, gap) | `layout_bars`: `ChartBarMode` Grouped, Stacked, Stacked100; `ChartBarOrientation`; `category_padding`, `group_gap`; negatives stack in their own run away from the baseline | same |
| `series` of type scatter or bubble | `layout_scatter`: points with an optional size `z`, bubble area proportional to `z` | [`chart_scatter_layout.hpp`](../../include/tessera/ui/chart/chart_scatter_layout.hpp) |
| `tooltip` (shared or not) | `probe_bar`, `probe_bar_category`, `probe_scatter`: the same conventions as [`chart_probe.hpp`](../../include/tessera/ui/chart/chart_probe.hpp) (pointer in plot pixels, `max_distance <= 0` is unbounded, nullopt on a miss, a drawn anchor in the result) | [`chart_layout_probe.hpp`](../../include/tessera/ui/chart/chart_layout_probe.hpp) |
| `dataLabels` | every layout record carries an `anchor` (bar: centre of the value-end edge; scatter: the circle centre); the label text is formatted by the host | same layout headers |
| `annotations` | a value to pixel map on the same scale (`ChartNiceScale`, bar value axis), so a reference line is a ruled position, not a new layout | planned; no unit yet |
| `legend` toggles | the host filters the series list before layout (a hidden series is absent, not zero width), so geometry needs no legend state | planned; no unit yet |

Line, area, pie and donut keep their existing units (`LineChartRaster`, `chart_pie.hpp`); the
options object selects them by `type`.

## 3. Rules the units follow

- Deterministic: no clock, locale or random state; same inputs, same output on every host.
- Pure: values in, records out; no rendering, no scene access, no hidden state.
- Gaps: a non-finite value is a missing sample (no bar, no mark, no stack contribution).
- Clipping: bars are clipped to the plot; scatter points outside the domain are omitted, and each
  record keeps its source index so a probe hit maps back to the data.
- Allocation: one vector per call, reserved up front. Not for the per-frame streaming path; a
  streaming chart stays on `ChartSeriesRing` and the line raster.

## 4. Animation options

```tsx
options={{ animations: { enabled: true, speed: 800, delay: 0, gradually: true, dynamic: true } }}
```

| Option | Meaning | `ChartAnimationOptions` |
| --- | --- | --- |
| `enabled` | false shows every state at once | `enabled` |
| `speed` | initial draw duration of one item, ms (default 800) | `speed_ms` |
| `delay` | wait before the initial draw, ms (default 0) | `delay_ms` |
| `gradually` | stagger items on the initial draw by 150 ms each (`gradually_delay_ms`) | `gradually` |
| `dynamic` | tween old to new when `series` changes, 350 ms (`dynamic_speed_ms`) | `dynamic` |

The unit is `ChartTween` ([`chart_tween.hpp`](../../include/tessera/ui/chart/chart_tween.hpp)): it
interpolates layout records (bar rect, scatter centre and radius, point y, sector angles, opacity)
keyed by source index, driven by `advance(dt_ms)`, never the clock. Initial draws are Grow (bars and
marks from the baseline), LineDraw (a dash phase, `line_dash_phase(length)`, so no geometry is
re-encoded) and Sweep (sectors open from the first start angle). Hover emphasis is a 0..1 value per
key the host maps to size or opacity. `prefers-reduced-motion` (`reduced_motion`) and `enabled:
false` show the end state at once. `is_active()` is the idle signal; `tick_chart_tween`
([`chart_tween_bridge.hpp`](../../include/tessera/ui/chart/chart_tween_bridge.hpp)) requests a loop
frame only while it is true. The `easing` option reuses `animation::Easing`.

**Wired into the options chart (bars, scatter, bubble).** `ChartOptions::animations` is a
`ChartAnimationOptions` (`enabled`, `speed_ms`, `delay_ms`, `gradually`, `dynamic`, `easing`, plus the
hover and update times). It is **off by default** in the record (`chart_animations_off()`), unlike the
ApexCharts default: an animating chart must be driven, and a static consumer (a golden, a headless test)
that never advances would otherwise stay on the first, collapsed frame. The author's `enabled` value
sets it when the TSX lowering lands. Validation: `TESSERA_CHART_ANIMATION` (Error) for a time that is
negative, non-finite or over `kMaxChartAnimationMs` (60000). The host's reduced-motion preference is
`ChartSurface::set_reduced_motion(bool)`; `animations.reduced_motion` in the record wins too.

- `OptionsChartRaster` owns a `ChartTween`. The first `update()` starts the initial Grow (bars from the
  zero line, marks from radius 0); `set_spec()` tweens the old records to the new ones, keyed by
  `series * 2^20 + category or point index` (`options_chart_key`), so added items grow and fade in and
  removed ones shrink and fade out. A different `type` restarts the initial draw.
- `ChartSurface::advance(dt_ms)` moves the tween, `animating()` says whether it still has time, and
  `update()` redraws and uploads. `ChartSurfaceHost::tick(dt)` advances every attached surface (and
  reports `ChartHostTick::animating`, `host.animating()`); a surface outside a host uses
  `tick_chart_surface(surface, loop, dt)`, which requests a frame only while the tween changed or runs.
  Use one of the two, not both. A static chart or an idle tween does nothing: no wake, no present.
- While the tween runs the image is drawn from the tweened records (`options_chart_animated_shapes`);
  when it ends, from the final scene itself, so the last frame is bit-identical to a chart that never
  animated. The scene (`scene()`) and the probes always describe the final geometry.
- Hover: `ChartSurface::set_hover_point(x, y)` (raster pixels) probes the final geometry
  (`probe_bar`, `probe_scatter`) and calls `ChartTween::set_hover` with the item's key; the hovered
  bar or mark grows by 2 px and `clear_hover()` (or a miss) fades it out. The line, area and pie
  rasters take their own `animations` in `LineChartConfig` and `PieChartConfig` (opt in) and the
  same `advance`/`animating` pair; a streaming line animates only its first draw.

## 5. Step 1: record, validation, TSX surface, drawing

The closest honest form of `<Chart type options series />` that the current subset allows:

- **Record.** `ChartSpec { type, series, options }` in
  [`chart_options.hpp`](../../include/tessera/ui/chart/chart_options.hpp) is the whole options object:
  `type` is one of `bar | line | area | scatter | bubble | pie | donut`; `series` carries `data` (category
  charts) or `points` (scatter and bubble: x, y, optional size z); `options` has `xaxis`, `yaxis`,
  `bar` (`plotOptions.bar`: `horizontal`, `stacked`, `stack_type`, `column_width`, `group_gap`), `legend`,
  `data_labels`, `tooltip`, `grid`, `theme.mode` and `colors`. It is plain data, so it maps one to one to an
  IR `record` value (ADR-051) once a prop may take an object literal.
- **Validation.** `validate_chart_options` returns diagnostics (`TESSERA_CHART_*` code, record path,
  message, Error or Warning). Errors (no series, a series without the data its type reads, a
  forced axis range that is not min below max, `tick_amount` outside 2..20, a bar width outside its
  range) make `ChartSurface::make_options` throw and `set_spec` refuse (old spec kept); warnings (gaps,
  ignored fields, category count mismatch) do not stop drawing.
- **TSX.** [`Chart.tsx`](../../packages/tessera-ui/Chart.tsx) is `Chart { label, id }`: a `group` holding
  one empty surface `img` box, the same host pattern as `LineChart`. **Why not `type`, `options` and
  `series` props:** the subset accepts an object literal only for a few attributes (a `useState`
  initial, a record prop default, `style`), and no JSX prop may carry one, nor can TSX draw a dynamic
  path. So the spec lives in the developer-owned C++ class (ADR-040): it builds a `ChartSpec`, calls
  `ChartSurface::make_options(device, rasterizer, {w, h, spec}, label)`, registers it with
  `ChartSurfaceHost::attach_by_id(root, id, surface)` and swaps data with `surface.set_spec(next)`.
  **Update (ADR-103):** a JSX prop may now carry a record, so `Chart` declares optional `type`, `options` and `series`
  props (`ChartOptionsRec`, `ChartSeriesRec[]` in `Chart.tsx`) and the shape above is literal TSX. The generated base holds
  the aggregates and `chart_spec_from_records` ([`chart_record.hpp`](../../include/tessera/ui/chart/chart_record.hpp))
  maps them to a `ChartSpec` (omitted members keep the C++ defaults, a bad name or colour is a
  `TESSERA_CHART_RECORD_VALUE` diagnostic). The developer class still creates the surface and attaches it; the
  TSX record covers the groups of section 1 (axes, bar, legend, data labels, tooltip, grid, stroke, markers, fill,
  theme, animations, title, colours), and a group the record lacks stays a C++ option.
- **Drawing.** [`OptionsChartRaster`](../../include/tessera/ui/chart/options_chart.hpp) turns the spec
  into plot geometry (`build_options_chart_scene`, pure: nice scales, `layout_bars`, `layout_scatter`) and
  fills it through the path seam into a retained RGBA8 image (rect and circle subpaths, one shape per
  series; gridlines and axis rules as one-pixel rectangles). It redraws only when the spec changed.
  Bar, scatter, bubble, line and area; pie and donut are refused with `TESSERA_CHART_TYPE_UNSUPPORTED`.
  Line and area draw static (no tween yet).
- **Fill, stroke, pattern.** `options.fill` (solid, stepped gradient, hatch pattern, opacity), `options.stroke`
  (width, curve, dash array, cap), `options.markers`, `plotOptions.bar.border_radius` (application, stacked
  rule) and `options.grid` (`stroke_dash_array`, `row_stripes`) are record fields validated by
  `TESSERA_CHART_FILL`, `_FILL_IGNORED`, `_STROKE`, `_DASH_ARRAY`, `_MARKER` and `_BAR_RADIUS`. Their geometry is
  four pure units (`chart_pattern.hpp`, `chart_gradient.hpp`, `chart_shape.hpp`, `chart_curve.hpp`); the
  tracker with the tests is [`chart-apexcharts-parity.md`](chart-apexcharts-parity.md) section 2.
- **Accessibility.** The surface box is a named `img`; its description lists every series with its
  per-point values ("Revenue: Q1 10, Q2 -5, Q3 20"), at most 200 points then "and N more".
- **Text.** Tick labels, axis titles, the title and subtitle, the legend and data labels are glyph runs composited into this same image when the config names a text backend; see [`chart-text.md`](chart-text.md) for the design (why in the image and not as scene text), the layout rules and the options.
- **Companion records.** The map types and `type: "sankey"` reuse the same `Chart` props but have their own
  converters and rasters: `map_spec_from_records` for `ChartSurface::make_map`, and `sankey_spec_from_records`
  ([`chart_sankey_record.hpp`](../../include/tessera/ui/chart/chart_sankey_record.hpp)) for
  `ChartSurface::make_sankey` (series `nodes` and `links`, `options.sankey`; typed fields in
  [`chart-options-typed.md`](../reference/chart-options-typed.md) section 5.6).
- **Not built here.** Tooltips. Animation of bars and marks is section 4. The
  gallery page `--page chart-options` reserves three boxes; the pixels are the
  `chart_options_golden` goldens in `tests/golden/baseline/chart_options/` (CPU ThorVG bit-exact, plus
  a lavapipe check that hosted surfaces equal the CPU composite), because the gallery driver does
  not run a `ChartSurfaceHost`.

## 6. Open

The full feature list against ApexCharts, with the animation and fill/pattern design, is tracked in
[`chart-apexcharts-parity.md`](chart-apexcharts-parity.md). The animation unit landed and is wired into the bar, scatter and bubble surface (section 4), the line and area reveal, the pie and donut sweep, and hover emphasis through the probes; the TSX `animations` prop for those components is still open.

- Annotation and legend-toggle units; the date formatter for tick labels (the hook exists, see
  [`chart-text.md`](chart-text.md)).
- Line, area, pie and donut through the options record (they keep their own factories today).
- Record members for the groups added after the first slice (annotations, zoom, selection, text formats); the
  record grows by appending members to `ChartOptionsRec` and one line each to the converter.
