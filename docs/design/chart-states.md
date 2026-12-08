# Chart states: hover, selection, empty and loading

Status: implemented for the options chart (bar, scatter, bubble, line, area). Source of the rows in
[`chart-apexcharts-parity.md`](chart-apexcharts-parity.md) sections 3, 5 and 6. ApexCharts is a design
reference only ([section 8 there](chart-apexcharts-parity.md#8-licensing-and-provenance)).

## 1. options.states

`ChartStatesOptions` (`chart_states.hpp`) has two states, hover and active, each a `ChartStateStyle`:
a `filter` (None, Lighten, Darken), a `value` (0..1, how far the colour moves towards white or black)
and `dim_others` (the opacity factor, 0..1, of every item that is not in the state; 1 is off).
`allow_multiple_selection` keeps earlier selections on a click. Validation: `TESSERA_CHART_STATES`.

The defaults are no filter and no dim, so a chart that sets nothing looks as it did: the hovered item
only grows (2 px). Setting them is opt-in per chart.

- **Hover** is the existing emphasis tween (0..1 over `animations.hover_ms`, eased, instant under reduced
  motion). The tint is `value * emphasis`; every other item takes `dim_others` by how far the hovered one
  has come, so the others fade in step with the grow. Bars and scatter marks are the items; for a line or
  area chart the items are the points, and the dim applies to the other **series** (a hovered point keeps
  its series strong), with a ring-and-dot marker on the point that grows from the series marker size
  (3 px minimum) by 3 px.
- **Active** is a held state: `OptionsChartRaster::toggle_select_point`, `set_selected_keys` and
  `clear_selection`. Selected items take the active filter, the rest `active.dim_others`, at once (no
  tween). Keys are tween keys (`options_chart_key(series id, index)`), so a selection survives a data
  update and a hidden series. Selection and hover compose (tints add, dims multiply).
- **Series highlight** (legend hover): `set_series_highlight(slot)` eases every other series to 35%
  over `hover_ms`; `nullopt` eases back. It is the raster half of `legend.onItemHover`. The
  `ChartInteraction` controller still dims through the spec's series colours (`apply_legend`), which
  snaps; a host that wants the eased form calls the raster method from the same legend hover.

All three draw through `options_chart_animated_shapes` (records in, shapes out), so a chart with no hover,
selection or highlight draws the static scene and a finished state is bit-identical to a clean redraw.

## 2. Spring easing and line animation

`animations.spring` (with `spring_damping`, 0.1..1, default 0.55) replaces the easing of the item tweens
with the step response of a damped spring, `chart_spring_ease`: exactly 0 at the start and 1 at the end,
overshoot below damping 1, critically damped at 1. The tween interpolates without clamping at 1 (sizes
and opacity are clamped) and returns the exact target when the raw progress reaches 1. The hover
emphasis keeps the bezier easing.

The options line and area animate: the first draw is a left-to-right reveal (the line, its markers and the
area fill cut at the tween's `line_progress`, the cut point interpolated between points), and a data
update tweens each point's y by key (added points grow from the baseline, removed ones are dropped). The
frame and the static scene share `append_line_series`, so the finished chart equals the static one.

## 3. No data and loading

`options.no_data` (`enabled`, `text`, `font_size`) draws the message centred, with the axis rules, when no
series holds a finite value; the NO_SERIES and SERIES_DATA errors become warnings while it or
`options.loading` is enabled. `options.loading` draws a skeleton of the chart's kind (bars, a smooth line,
dots) pulsing between two opacities with the message on a plate. The pulse is a triangle wave over
`period_ms` (200..10000) advanced by `advance(dt)` like every tween, held still under reduced motion or
`animations.enabled = false`. Data arriving ends the state and starts the initial draw. The text
alternative says "no data" or the loading text.

## 4. Rasterizer note

The ThorVG target is straight alpha. A second `rasterize` call over pixels the first call left translucent
(an area fill, a band) un-premultiplies them again and corrupts the colour. Charts with translucent vector
content (area, or any annotation) therefore draw marks, annotation rules and legend swatches in one call;
other charts keep the legend swatches in their own pass so their pixels are unchanged. The interaction
overlay still draws in a second call after the text, which has the same limit over an area fill.

## 5. Tests

`chart_states` (unit, tint, dim, selection, hover filter and dim, active, line marker, series highlight,
validation), `chart_spring_line` (spring, line reveal, update tween, reduced motion), `chart_update`
(no data, loading), pixels in `chart_states_golden` (`states_*`, `empty_*`, `anim_line_light`,
`anim_spring_bar_light`).
