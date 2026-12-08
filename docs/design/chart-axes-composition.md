# Chart axes and composition

Design note for the axis and composition half of the options chart (Big Step B2 charts; the status
rows live in [`chart-apexcharts-parity.md`](chart-apexcharts-parity.md)). Another charting library
was a design reference only: no code, text or palette was taken from it. The public vocabulary is in
`include/tessera/ui/chart/chart_axis_options.hpp`, `chart_axis.hpp`, `chart_composed.hpp` and
`chart_sync.hpp`.

## 1. Axes

`ChartAxis` is the value axis of a composed chart: a domain, a scale (`Linear` or `Log` with a
`log_base`), a `reversed` flag and a pixel range. `space(v)` maps a value into axis space (the
value, or its logarithm) and `fraction(v)` gives 0..1 along the axis. The fraction is snapped to a
2^-20 grid so pixels do not depend on the host's libm.

- **Logarithmic.** Ticks come from `chart_log_ticks`: decades, plus the 2 and 5 multiples when the
  domain spans at most two decades. A non-positive value on a log axis is not plottable; it is
  skipped like a gap and reported as `TESSERA_CHART_LOG_NON_POSITIVE`. A log bar baseline is the
  domain minimum.
- **Reversed.** The axis runs the other way (x axis: last category first; y axis: top is the
  minimum). Bars keep growing from the baseline.
- **Opposite.** The axis labels and title go to the other side (a y axis on the right, an x axis on
  top). Text space comes from `ChartTextAxes` reserves (`right_reserve`, `top_reserve`).
- **Multiple y axes.** `ChartOptions::extra_yaxes` holds axes 1 and up; a series picks one with
  `ChartSeriesSpec::y_axis`. Every axis has its own nice domain and ticks. Axes after the first left
  axis are placed on the right. An invalid index is `TESSERA_CHART_Y_AXIS_INDEX`.
- **Tick placement.** `Between` puts category ticks between categories (the bar default); `On`
  puts them on the category centre. `On` applies only to charts without bars, because bars need
  the band.
- **RTL.** The category axis mirrors and the value axis moves to the other side with the direction.

## 2. Composition

A spec is *composed* when it uses a new feature (`chart_is_composed`): a series `type`, a second
axis, a log or reversed or opposite axis, tick placement `On`, stacked areas, per-point colours or a
monochrome theme. Any other spec uses the original builders, so the existing goldens are unchanged.

- Each series has a kind (`ChartSeriesKind`: Bar, Line or Area), taken from `type` or the chart
  type.
- Bar series form groups per axis: stacked when `stacked`, otherwise one group per series so
  columns of different axes sit side by side. Columns of a second axis use that axis' baseline.
- Lines and areas share the category positions of the bars. A line point is also a hover target in
  `scene.marks`; the tooltip probes points before bars.
- Horizontal composed charts use axis 0 only (limitation).
- The describe text leads with "combination chart" and lists each series kind and axis.

## 3. Stacked variants and colours

- `area_stacked` stacks the area series per axis: `series_below` names the series under a given
  one and the fill goes between the two lines.
- `ChartSeriesSpec::point_colors` and `bar.distributed` colour each bar or point separately.
- `ChartFillOptions::colors` and `opacities` give per-series solid fills.
- `ChartMonochromeOptions` replaces the palette with a ramp of one colour (`chart_monochrome_ramp`,
  at most `kMaxMonochromeSteps` steps), in light and dark themes.

## 4. Animation

Every composed chart animates: initial reveal, update tween, hover emphasis and reduced motion.

- **Reveal.** Columns grow from the axis-0 baseline, line points rise from it and areas follow
  their points, all through the existing `ChartTween` records.
- **Update.** The tween interpolates the records by source index. When the domain of a value axis
  changes, `ChartAxisTween` interpolates the domain in axis space (geometrically for log) while the
  target's ticks stay; gridlines outside the current domain are skipped, and the tick label runs move
  with the grid.
- **Snapping.** A disabled animation, reduced motion, `dynamic = false` or a non-comparable axis
  (scale or reversal changed) snaps to the end state at once.
- **Last frame.** Once the tweens end the image is drawn from the final scene, so it is
  bit-identical to a chart that never animated.
- **Hover.** Points and bars grow a little; a miss clears it.
- Data labels are not drawn while an axis tween runs. Idle charts do nothing per frame.

Note on pixel hue: the path rasterizer returns straight alpha while the text pass expects
premultiplied pixels, which tints translucent fills. Composed charts convert before the text pass
(`premultiply_for_next_pass`); the legacy builders keep their goldens and the bug until the
rasterizer is fixed at the root.

## 5. Crosshair

`xaxis.crosshair` and `yaxis.crosshair` draw a hairline through the hovered position (a band on a
bar chart) and optionally a value tag on the axis (`show_label`). The tags are built by
`detail::axis_crosshair_tags` and drawn by the interaction overlay; the tooltip carries the flags.

## 6. Synced charts and the brush chart

`ChartSyncGroup` shares a window (a pair of fractions of the domain) and a cursor between any number
of `ChartInteraction` members. `sync_chart(group, member, role, interaction)` joins a member as a
`Brush` (it publishes its brush window) or a `View` (it follows the window as its zoom window).
The cursor fraction lets a hover on one surface show the crosshair on the others. A brush chart is
an overview (an area with tick placement `On`) as the `Brush` member and a detail chart as the
`View` member; leaving the group drops the member. The group holds no pixels or timers, so it is
deterministic in tests.

## Tests and goldens

Unit tests: `chart_axis`, `chart_composed`, `chart_composed_text`, `chart_composed_anim`, `chart_composed_interact`,
`chart_sync`. Goldens: `chart_axes_golden` writes light and dark sheets (axes, mixed, rtl,
monochrome, crosshair, brush_sync, colors) and two animation sheets to
`tests/golden/baseline/chart_axes/`; regenerate with `chart_axes_golden_tests --update-goldens`.

## Limitations

TSX props are not wired (the ADR-103 record bridge maps the existing members only); hover and selection states, series highlight, annotations and the loading and no-data states are not applied to composed charts; horizontal composed charts use axis 0; one left axis at most; keyboard
navigation and zoom y-domain are approximate for mixed charts; the reveal baseline is axis 0 for
all axes; the data table fallback is not part of this slice.
