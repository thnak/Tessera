# Chart options API

Status: foundation landed (pure C++ units, no TSX surface yet). Owner decision 2026-12-08: charts
are authored as an ApexCharts-style options object, `<Chart type options series />`, over the C++
`ChartSurface`, because TSX cannot draw dynamic paths. This note maps each option group to the C++
unit that computes it. Existing chart behavior and goldens are unchanged; the units below sit beside
[`chart-line-v1.md`](../specs/chart-line-v1.md), [`chart-series-v1.md`](../specs/chart-series-v1.md),
[`chart-node-v1.md`](../specs/chart-node-v1.md) and [`chart-components-v1.md`](../specs/chart-components-v1.md).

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

## 5. Open

The full feature list against ApexCharts, with the animation and fill/pattern design, is tracked in
[`chart-apexcharts-parity.md`](chart-apexcharts-parity.md). The animation unit landed (section 4); wiring it into the Chart surface is open.

- The TSX `Chart` component, the options record schema and its validation diagnostics.
- Annotation and legend-toggle units; label formatting (number and date formats).
- Drawing the bar and scatter layouts through the path seam (and goldens for them).
