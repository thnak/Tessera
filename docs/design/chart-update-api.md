# Dynamic updates of an options chart

Status: implemented. `updateSeries`, `updateOptions` and `appendData` on the options record, in
`chart_update.hpp` (pure) and as `OptionsChartRaster` methods. The record is the state; a change is a new
spec, and the existing tween (`ChartTween::update`, matched by stable key) animates it.

## 1. Semantics

| Call | Effect | Drawn |
| --- | --- | --- |
| `update_series(series, animate)` | replaces every series, keeps the options | items match by source index (series * stride + category); new items grow from the baseline, removed ones shrink away |
| `update_options(options, animate)` | replaces the options, keeps the series | a changed range, stacking, fill or palette tweens or redraws |
| `append_data({series, values or points, categories, max_points}, animate)` | appends to one series | new positions enter; with `max_points` the axis slides (see below) |

Each validates like `set_spec`: false with the old spec kept and the diagnostics filled
(`TESSERA_CHART_APPEND` for a missing series or an empty append). `animate = false` snaps (the tween
finishes at the next `update()`); `animations.dynamic = false` and reduced motion do the same. A hover
and a selection survive. The calls work from the spec as authored, so responsive rules stay.

## 2. Sliding window

With `max_points`, the shared axis slides by however far the longest series is over the window; every
series and the category names drop that many from the left, so positions stay aligned (a series shorter
than the longest is left with a gap at the right). A scatter window keeps the newest points of the target
series. Items are matched by index, so a slide morphs each bar to its left neighbour's value instead of
scrolling; a continuous scroll is the streaming `LineChart` over `ChartSeriesRing`.

## 3. Surfaces

A `ChartSurface` owner calls the pure functions on its own spec and passes the result to
`ChartSurface::set_spec` (the controller owns the base spec); the raster methods are for code that holds
the raster. Empty data with `options.no_data.enabled` is the no-data state, and data arriving from it
starts the initial draw ([`chart-states.md`](chart-states.md)).

## 4. Tests

`chart_update` (`pure_update_functions`, `raster_updates`, `empty_states`).
