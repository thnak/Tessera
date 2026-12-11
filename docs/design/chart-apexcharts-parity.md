# ApexCharts feature parity

Status: plan and tracker (2026-12-08). Owner requirement: Tessera charts offer the whole feature set
of ApexCharts, through the options-object API of [`chart-options-api.md`](chart-options-api.md), drawn
natively (no JS, no web view). This note lists every ApexCharts feature group, what the repository has
today, and the work still open, so no group is forgotten. Status words: **done** (merged and tested),
**unit** (a pure C++ unit exists, nothing draws it yet), **engine** (the engine already has the
primitive, the chart layer must use it), **planned** (no code), **blocked** (an engine gap, issue named).
Nothing below is called done unless a test exists for it. For counts at the level of single option keys (C++ and TSX), the source of truth is the CSV matrix described in [`chart-api-coverage.md`](chart-api-coverage.md); where this tracker and the CSV disagree about a count, the CSV wins.

## 1. Chart types

| ApexCharts type | Status | Notes |
| --- | --- | --- |
| line, area, sparkline | done | `ChartSurface` line/area rasters, `Sparkline`, `LineChart`, `AreaChart` |
| pie, donut | done | `chart_pie.hpp`; on-chart labels are #1128 |
| bar and column: grouped, stacked, 100% stacked, horizontal, negatives | done | `OptionsChartRaster` draws `layout_bars` through the path seam; tests `chart_options` (grouped_and_negative, stacked_and_full, horizontal), `chart_options_golden` (bar_light, bar_dark, bar_variants_light) |
| line and area through the options record | done | `OptionsChartRaster` draws one point per category with curve, stroke, dash, markers and area fill; animated: initial reveal, point update tween, hover marker (section 3); tests `chart_options_fill` (`line_and_area`, `raster`), `chart_options_fill_golden` (`dashed_lines_light`, `markers_light`, `gradient_light`), `chart_spring_line`, `chart_states_golden` (`anim_line_light`) |
| scatter, bubble | done | `layout_scatter` drawn as circles; tests `chart_options` (scatter_and_bubble), `chart_options_golden` (scatter_light, scatter_dark, bubble_light) |
| options record, validation diagnostics, TSX `Chart` surface | done | `chart_options.hpp` (`ChartSpec`, `validate_chart_options`); `Chart.tsx`; tests `chart_options` (validation, surface_flow), `gallery_chart_options_runtime` |
| radialBar, gauge | done (C++) | Own raster, [`chart-polar.md`](chart-polar.md): `PolarChartRaster` / `ChartSurface::make_polar` (not routed through `OptionsChartRaster`, which refuses them like pie). Pure layout, path drawing with solid, gradient and pattern fills, grow / update / hover / reduced-motion animation, data labels, legend toggle, tooltip, keyboard focus, per-point text and data table, light, dark and RTL. Rings with round caps, custom dial, gauge thresholds. Tests `chart_polar` (`radial_bar_layout`, `gauge_layout`, `arcs`, `shapes`), `chart_polar_anim`, `chart_polar_golden` (`polar_radial_light`, `polar_radial_dark`). The TSX `Gauge` is still a bar and `Chart` does not create the raster yet |
| polarArea, radar | done (C++) | Own raster, [`chart-polar.md`](chart-polar.md): `PolarChartRaster` / `ChartSurface::make_polar` (not routed through `OptionsChartRaster`, which refuses them like pie). Pure layout, path drawing with solid, gradient and pattern fills, grow / update / hover / reduced-motion animation, data labels, legend toggle, tooltip, keyboard focus, per-point text and data table, light, dark and RTL. Radar: multi-series, filled or lines, polygon or circular grid, markers, dashes. Tests `chart_polar` (`polar_area_layout`, `radar_layout`), `chart_polar_anim`, `chart_polar_golden` (`polar_area_radar_light`, `polar_area_radar_dark`) |
| heatmap | partial | `layout_heatmap` (sequential and range scales, no-data cells), scene, reveal and update tween, hover, keyboard, tooltip, labels, legend, RTL, dark; not yet an options-record type or TSX element; [`chart-matrix-types.md`](chart-matrix-types.md); tests `chart_heatmap`, `chart_matrix`, `chart_matrix_raster`, `chart_matrix_golden` |
| treemap | partial | `squarify`, nested groups, `TreemapDrill` drill-down with a zoom tween and breadcrumb; same coverage as heatmap; tests `chart_treemap`, `chart_matrix`, `chart_matrix_raster` (`test_drill_and_keyboard`), `chart_matrix_golden` |
| typed `options`, `series`, `type` props on TSX `Chart` (record-typed component props, ADR-103) | done | `Chart.tsx` (`ChartOptionsRec`, `ChartSeriesRec`); `chart_spec_from_records` (`chart_record.hpp`: axes, bar, legend, data labels, tooltip, grid, stroke, markers, fill, theme, animations, title, colours; bad names are `TESSERA_CHART_RECORD_VALUE` diagnostics); tests `lowering_record_prop`, `codegen_record_prop_runtime`, `codegen_chart_record_runtime`, goldens `codegen_record_prop_golden`, `codegen_chart_record_golden`. Zoom, selection, annotations and text formats are not in the record yet; the Sankey records and frame landed (#1614, `chart_sankey_record.hpp`, `codegen_chart_sankey_runtime`); Stock, Gantt and Tree frames are planned |
| radialBar, gauge | planned | arcs through the path seam; `Gauge` TSX is a bar today |
| polarArea, radar | planned | polar layout unit, then path drawing |
| heatmap | planned | cell grid layout with a color scale (sequential, ranges) |
| treemap | planned | squarified layout unit |
| candlestick (and OHLC) | done (own raster) | `StockChartRaster` ([`chart-companion-types.md`](chart-companion-types.md) section 2): `layout_candles` records, hollow-up cue, volume pane, indicators, last-price marker; no text and not yet a `ChartSurface` factory or TSX element; tests `stock_candles` (`test_candlestick_layout`, `test_hollow_cue_and_ohlc`), `stock_chart` (`test_cues_and_marker`), `stock_chart_golden` (`stock_candles_light`, `stock_log_dark`) |
| boxPlot | partial | `summarize_boxplot`, `layout_boxplot` (vertical and horizontal, outliers, given summaries); same coverage as heatmap; tests `chart_boxplot`, `chart_matrix`, `chart_matrix_raster`, `chart_matrix_golden` |
| rangeBar, rangeArea, timeline (Gantt-like) | partial | `layout_range_bars` (grouped, overlap, lanes; numeric and zone-aware time axis), `layout_range_area` (gaps, curves, midline); same coverage as heatmap; tests `chart_range_bar`, `chart_range_area`, `chart_matrix`, `chart_matrix_raster`, `chart_matrix_golden` |
| Gantt foundation (tasks, dependencies, critical path, calendar, timeline, routing, edit rules, path-drawn raster) | unit | [`chart-companion-types.md`](chart-companion-types.md) section 4.1; tests `gantt_model`, `gantt_graph`, `gantt_calendar`, `gantt_edit`, `gantt_layout`, `gantt_draw`, `gantt_golden`; UI wiring and text are planned |
| funnel, pyramid | done (C++) | Own raster, [`chart-polar.md`](chart-polar.md): `PolarChartRaster` / `ChartSurface::make_polar` (not routed through `OptionsChartRaster`, which refuses them like pie). Pure layout, path drawing with solid, gradient and pattern fills, grow / update / hover / reduced-motion animation, data labels, legend toggle, tooltip, keyboard focus, per-point text and data table, light, dark and RTL. Funnel bars or trapezoids with a neck, pyramid by segment height. Tests `chart_polar` (`stack_layout`), `chart_polar_anim`, `chart_polar_golden` (`polar_stack_light`, `polar_stack_dark`, `polar_fills_light`) |
| mixed (line + column + area), multi-axis | done | per-series `type`, `y_axis`, `extra_yaxes`, stacked columns and areas, hover and tooltip across kinds ([`chart-axes-composition.md`](chart-axes-composition.md) sections 2 and 3); tests `chart_composed`, `chart_composed_interact`, golden `chart_axes_golden` (`mixed_*`); horizontal composed charts use axis 0 |
| synced charts, brush (range selector chart) | done | `ChartSyncGroup`, `sync_chart` ([`chart-axes-composition.md`](chart-axes-composition.md) section 6); tests `chart_sync`, golden `brush_sync_*` |

## 2. Fill, stroke and pattern (rendering features)

The question "can a bar take a pattern: dashed lines, stripes, a background image" is answered by what
the engine has. `fill.type` is solid, gradient, image or pattern; `stroke` has width, curve,
`dashArray`, `lineCap`. The options chart draws through the CPU path seam (`path_model.hpp`: solid fills
and basic strokes, no gradient and no dash), so the chart layer generates the geometry itself in pure
units, each with its own test executable: `chart_pattern.hpp` (hatch), `chart_gradient.hpp` (stepped
bands), `chart_shape.hpp` (rounded bars, markers), `chart_curve.hpp` (curves, dashes, the GPU stroke
hook). `OptionsChartRaster` composes them; the record fields are `options.fill`, `options.stroke`,
`options.markers`, `plotOptions.bar.border_radius*` and `options.grid.stroke_dash_array` with validation
codes `TESSERA_CHART_FILL`, `_FILL_IGNORED`, `_STROKE`, `_DASH_ARRAY`, `_MARKER`, `_BAR_RADIUS`
(test `chart_options_fill`, `validation`). Pixels: `chart_options_fill_golden` (CPU ThorVG bit-exact, plus a
lavapipe check that hosted surfaces equal the CPU composite) in `tests/golden/baseline/chart_options_fill/`.

| Feature | Status | How, and the test beside it |
| --- | --- | --- |
| Solid fill, per-point colors, series palettes, monochrome theme | done | `point_colors`, `bar.distributed`, `fill.colors`/`opacities`, `theme.monochrome` ([`chart-axes-composition.md`](chart-axes-composition.md) section 3); tests `chart_composed`, goldens `colors_*`, `monochrome_*` |
| Opacity (`fill.opacity`), gradient to transparent for area | done | `fill.opacity` scales a solid bar, a scatter mark or an area (unset keeps 1 for bars, 0.8 for bubbles, 0.35 for area); tests `chart_options_fill` (`solid_opacity_and_stripes_and_dash`, `markers`, `line_and_area`) |
| Gradient fill (linear, vertical or horizontal, two stops with opacity) | done | no gradient paint exists in the path seam and the stylesheet gradients paint boxes, so the shape outline is cut into stepped bands (about one per 2 px, at most 48), interior edges snapped to whole pixels so there is no seam; works for bars (rounded too) and area. Tests `chart_gradient` (`tiling`, `horizontal_and_limits`, `concave`), `chart_options_fill` (`gradient_bars`, `line_and_area`), `chart_options_fill_golden` (`gradient_light`). Multi-stop gradients and radial gradients are planned |
| Stroke width, `lineCap`, line join | done | `stroke.width` and `cap` on line and area (join is round); tests `chart_options_fill` (`line_and_area`) |
| Dashed and dotted lines (`stroke.dashArray`) | done | the CPU seam has no dash style, so the polyline is cut into its on pieces analytically; `chart_gpu_stroke` builds the GPU path scene shape with the same pattern (up to 8 entries, odd repeats), but no GPU chart route draws it yet. Tests `chart_curve` (`dashes`, `polyline_dashes`, `patterns_and_gpu`), `chart_options_fill` (`line_and_area`), `chart_options_fill_golden` (`dashed_lines_light`). Forecast dashes (a dash style per segment range) are planned |
| Curves: smooth, straight, stepline, monotone | done | `ChartCurve`: Catmull-Rom, monotone cubic (no overshoot), step, straight, with gaps splitting runs; tests `chart_curve` (`straight_and_gaps`, `smooth`, `monotone`, `stepline_and_area`, `flatten`), `chart_options_fill` (`line_and_area`) |
| Pattern fills: verticalLines, horizontalLines, slantedLines, squares, circles | done for bars; unit for pie and donut sectors | `chart_pattern`: lines clipped exactly to a rectangle, a rounded outline or a sector; squares and circles clipped to a rectangle or outline, whole-element rule in a sector. Anchored at the plot origin so bars line up and an animated bar reveals a fixed pattern. Tests `chart_pattern` (all functions), `chart_options_fill` (`pattern_bars`, `animated_frames_match_final`), `chart_options_fill_golden` (`pattern_lines_light`, `pattern_dots_light`, `pattern_dark`). Drawing a pattern on a pie sector waits for pie and donut in the options record; pattern on an area is planned (warning `TESSERA_CHART_FILL_IGNORED`) |
| Image fill (`fill.image`) | blocked | `url()` in `background-image` is not supported (#1309) |
| Drop shadow on series (`dropShadow`) | engine | `filter: drop-shadow()` and `box-shadow` are applied; per-path shadows need a layer per series |
| Markers (shape, size) | done | circle, square, diamond, triangle, cross as path shapes, on line and area (`markers.size` above 0) and scatter and bubble (`markers.shape`); tests `chart_shape` (`markers`), `chart_options_fill` (`markers`, `line_and_area`), `chart_options_fill_golden` (`markers_light`, `scatter_diamond_light`). Hover size and per-point markers are planned |
| Rounded bars (`borderRadius`, `borderRadiusApplication`) | done | `border_radius`, application end or around, and in a stack the last segment only or all; tests `chart_shape` (`radii`, `outline`), `chart_options_fill` (`rounded_bars`), `chart_options_fill_golden` (`rounded_bars_light`) |
| Grid: dashed, alternating row stripes | done | `grid.stroke_dash_array`, `grid.row_stripes`; tests `chart_options_fill` (`solid_opacity_and_stripes_and_dash`), `chart_options_fill_golden` (`dashed_lines_light`). Column stripes and grid padding are planned |

## 3. Animation (required; unit done, wired into every chart surface kind)

ApexCharts animates in three ways: the initial draw (bars grow, lines draw, pie sectors sweep), dynamic
updates (tween from old to new data), and hover or selection emphasis. Options: `animations.enabled`,
`speed`, `delay`, `animateGradually`, `dynamicAnimation`, `easing`. The engine has the animation runtime, easing curves, a spring integrator, reduced-motion
clamping and the runtime-loop wake bridge, and the GPU path scene already supports an animated dash
phase (a line-draw effect without re-encoding geometry).

Design (decided here; the unit is implemented in `chart_tween.hpp` and wired into the options chart surface for bars, scatter and bubble, into the line and area rasters (reveal) and into the pie and donut raster (sweep, update tween, hover)):

- A `ChartTween` unit in C++ interpolates the **data and the layout records** (bar height, point y,
  sector angle, path length), not CSS properties. CSS cannot reach them: SVG property animation is #1322
  and layout animation is #1320.
- Time source: the fixed-step clock and `ManualClock`, so unit tests and goldens are deterministic;
  never the wall clock.
- Initial draw: bars grow from the baseline (per bar delay when `animateGradually`), lines draw with the
  dash phase, sectors sweep.
- Dynamic update: when `series` changes, tween old records to new by source index; added and removed
  items fade or grow.
- Hover emphasis: a short tween of opacity and size, driven by the probe units.
- Reduced motion: show the end state at once. Idle chart: no tween running means no wake, zero presents.
- Options: `animations: { enabled, speed, delay, gradually, dynamic }` in the options record.
- Line and area: the raster is a retained RGBA8 column ring, not a path scene, so the initial draw is a
  left-to-right reveal that clips the texture quads over the columns that hold data (an area also fades
  in through `ChartSurface::opacity()`); no pixel is redrawn, only the quads and the tint change. The
  dash-phase form of `ChartTween` (`line_draw_dash_phase`) stays for a path-scene line. Only the
  first draw animates: the streaming line over `ChartSeriesRing` shows every appended sample at once
  and never tweens per sample. Opt in with `LineChartConfig::animations` (off by default, so existing
  charts and goldens are unchanged).
- Pie and donut: `PieChartConfig::animations` (opt in). The first update sweeps the sectors open from
  the start angle; a later change of the values tweens the sector angles (`dynamic`). The drawn image
  comes from tweened angles while a tween runs and from the final slices otherwise.
- Hover: `ChartSurface::set_hover_point(x, y)` / `clear_hover()` (raster pixels) run the probe units
  (`probe_bar`, `probe_scatter`, `pie_slice_at`) and `ChartTween::set_hover`. A hovered bar grows by
  2 px per side and a mark's radius by 2 px; a pie sector grows into the one pixel of margin while the
  other sectors dim by 40 percent. A held hover is drawn though the tween is idle (`has_emphasis()`),
  works with animations off (then instantly), and leaving restores the static scene bit for bit. Line,
  area and sparkline surfaces have no hover; the crosshair is the tooltip overlay's job (section 5).
- Evidence: contact-sheet goldens `anim_bar_light` and `anim_scatter_light` (instants 0, 300, 600 ms and finished; `tests/golden/baseline/chart_options/`, test `chart_options_golden`), and `anim_pie_light`, `anim_line_light`, `anim_area_light` (`tests/golden/baseline/chart_anim/`, test `chart_anim_golden`).

Status by feature (all tests in `tests/unit/chart_tween_tests.cpp`, ctest `chart_tween`):

| Feature | Status | Test function |
| --- | --- | --- |
| Initial draw: bars and marks grow from the baseline | done | `initial_grow_from_baseline` |
| `animations.gradually` per-item delay, `delay` | done | `gradually_per_item_delay` |
| `animations.speed`, `easing` (reuses `animation::ease`) | done | `speed_option`, `easing_reused` |
| Line draw by dash phase | done | `line_draw_dash_phase` |
| Pie and donut sweep | done | `sweep_sectors` |
| Update tween matched by source index; added and removed items | done | `update_tween_matched_by_key`, `update_added_and_removed`, `update_interrupts_midflight` |
| `animations.dynamic: false` | done | `dynamic_off_snaps` |
| Hover emphasis tween (kept across updates) | done | `hover_emphasis`, `hover_survives_update` |
| Reduced motion and `enabled: false` | done | `reduced_motion_and_disabled` |
| Deterministic, fixed-step invariant | done | `determinism_and_step_invariance` |
| Idle chart: no work, no wake | done | `idle_does_nothing`, `bridge_requests_frames_only_while_active` |
| Runtime-loop bridge (`tick_chart_tween`) | done | `bridge_requests_frames_only_while_active` |
| `options.animations` record (enabled, speed, delay, gradually, dynamic, easing) with validation (`TESSERA_CHART_ANIMATION`: times 0..60000 ms, finite) | done | `chart_options_animation` (`validation`) |
| Surface wiring: initial Grow of bars and scatter/bubble marks from the first `update()`; instants t=0, 25%, 50%, end | done | `chart_options_animation` (`bar_grow_instants`, `scatter_grow_instants`, `gradually_stagger`) |
| Drawn scene comes from tweened records; final frame bit-identical to the non-animated scene | done | `chart_options_animation` (`records_equal_final_scene`, `bar_grow_instants`); `chart_options_golden` (final cell equals the static render) |
| `set_spec` tweens old to new by source index; added and removed bars/marks; `dynamic: false` snaps | done | `chart_options_animation` (`set_spec_tween`) |
| Reduced motion from the host (`ChartSurface::set_reduced_motion`) or the record; mid-flight flip | done | `chart_options_animation` (`reduced_motion_end_state`) |
| `ChartSurface::advance(dt_ms)` / `animating()`; `ChartSurfaceHost::tick` advances attached surfaces; `tick_chart_surface` wakes the loop only while animating; a static chart schedules nothing | done | `chart_options_animation` (`idle_wakes_nothing`, `host_drives_the_tween`) |
| Contact-sheet goldens of bar and scatter at fixed instants (light) | done | `chart_options_golden` (`anim_bar_light`, `anim_scatter_light`) |
| Line and area initial reveal through `ChartSurface` (opt in; area fades in); instants 0, 25, 50, 75 percent and end | done | `chart_line_anim` (`line_reveal_instants`, `area_fade`) |
| Line and area final frame equals the non-animated chart; streaming samples never tween | done | `chart_line_anim` (`line_final_equals_static`, `streaming_never_animates`); `chart_anim_golden` (finished cell equals the static render) |
| Line and area reduced motion, idle zero-wake, host damage only while revealing | done | `chart_line_anim` (`reduced_motion`, `surface_idle_and_loop`, `host_damages_while_revealing`) |
| Pie and donut sweep at instants; final frame equals the static pie | done | `chart_pie_anim` (`sweep_sectors_at_instants`, `final_equals_static`) |
| Pie and donut value-update tween, `dynamic: false`, reduced motion, idle pie | done | `chart_pie_anim` (`update_tween`, `reduced_motion`, `idle_pie_does_nothing`) |
| Hover emphasis of options bars, scatter marks and bubbles via the probes; held hover; leave restores static | done | `chart_hover` (`bar_hover`, `scatter_hover`, `hover_with_animation_off`) |
| Composed charts: mixed-series reveal, axis rescale tween (domain interpolated in axis space, ticks of the target), hover on line points, reduced motion | done | [`chart-axes-composition.md`](chart-axes-composition.md) section 4; tests `chart_composed_anim`; goldens `chart_axes_golden` (`anim_reveal_light`, `anim_rescale_light`) |
| Hover emphasis of pie and donut sectors (grow, dim others) | done | `chart_pie_anim` (`hover_emphasis`) |
| `ChartSurface::set_hover_point` / `clear_hover` / `opacity`; host damages only while a hover runs | done | `chart_hover` (`surface_entry_points`, `host_damages_only_while_hover_runs`) |
| Contact-sheet goldens of pie, line and area at fixed instants (light) | done | `chart_anim_golden` (`anim_pie_light`, `anim_line_light`, `anim_area_light`) |
| Polar types (radialBar, gauge, polarArea, radar, funnel, pyramid): initial grow, update and legend-toggle tween, hover and focus emphasis, reduced motion, idle zero-wake | done | `chart_polar_anim` (`grow_instants`, `update_tween`, `hover_emphasis`, `reduced_motion`, `idle`, `legend_toggle`); `chart_polar_golden` (`polar_anim_light`, `polar_hover_light`) |
| Spring easing option (`animations.spring`, `spring_damping`): overshoot, exact end, sizes never negative | done | `chart_spring_line` (`spring_unit`, `spring_on_the_tween`); `chart_states_golden` (`anim_spring_bar_light`); [`chart-states.md`](chart-states.md) section 2 |
| Options line and area: initial left-to-right reveal (area fill with it), point update tween by key (entering and leaving points), final frame equals the static chart, reduced motion, idle | done | `chart_spring_line` (`line_reveal`, `line_update_tween`, `line_reduced_motion`); `chart_states_golden` (`anim_line_light`) |
| Hover marker on line and area points (ring and dot growing with the emphasis, held, eased out); hover filter and dim of the other series | done | `chart_states` (`line_hover_marker`); `chart_states_golden` (`states_light`, `states_dark`) |
| Tweened series highlight (legend hover): the other series ease to 35% | done (raster method) | `chart_states` (`series_highlight`); the `ChartInteraction` legend hover still dims through the spec colours, instantly |
| Loading skeleton pulse (a triangle wave, still under reduced motion), data arriving starts the initial draw | done | `chart_update` (`loading_state`, `empty_states`); `chart_states_golden` (`empty_light`, `empty_dark`) |
| TSX `animations` prop on LineChart, AreaChart, PieChart, DonutChart | planned | the TSX agent's work; the TSX components do not pass the record yet |

## 4. Axes, labels and scales

| Feature | Status | Notes |
| --- | --- | --- |
| Nice numeric scale, tick amount, forced min/max | unit | `chart_nice_scale`, `chart_nice_ticks` |
| Datetime axis | unit | `chart_time_ticks` (UTC); zone-aware ticks in `chart_zoned_time_ticks`; the business-time axis (sessions, holidays, zone, inverse, ticks) is `StockBusinessScale`, test `stock_calendar`; locales are planned (needs i18n date formats, #1084) |
| Category axis | unit | `chart_category_band` |
| Logarithmic axis, reversed axis, opposite axis, multiple y axes | done | `ChartAxis`, `ChartAxisTween` ([`chart-axes-composition.md`](chart-axes-composition.md) section 1); tests `chart_axis`, `chart_composed`, goldens `axes_*`, `rtl_*`; the stock chart keeps its own log map; a log price axis exists for the stock chart only (`StockPriceMap`, tests `stock_candles` `test_log_map_and_band`, `stock_chart` `test_log_axis`) |
| Tick labels on both axes (numeric ticks from `chart_nice_ticks`, category labels, horizontal bar swap) | done | glyph runs composited into the chart image ([`chart-text.md`](chart-text.md)); tests `chart_options_text` (`plot_and_ticks`, `axes_by_type`), `chart_text` (`margins_and_ticks`), `chart_text_golden` (`labels_light`, `labels_dark`) |
| Axis titles (x and y, the y title rotated) | done | tests `chart_text` (`axis_titles`), `chart_options_text` (`titles_legend_describe`), `chart_text_golden` (`labels_light`) |
| Label rotation, trimming (`max_length`, band ellipsis), hide overlapping by a uniform stride | done | tests `chart_text` (`rotation_trim_skip`), `chart_text_draw` (`quarter_turns`, `free_rotation`), `chart_text_golden` (`axis_labels_light`) |
| Tick placement options, crosshair on axis | done | the crosshair (a line, a category band on bar charts) and the hover markers are drawn by the interaction overlay (`chart_overlay.hpp`; [`chart-interaction.md`](chart-interaction.md) section 8); tick placement `On` and the axis crosshair tags are done for composed charts ([`chart-axes-composition.md`](chart-axes-composition.md) sections 1 and 5; golden `crosshair_*`) |
| Formatters: number (decimals, thousands, compact K/M/B/T, prefix, suffix, separators) | done | locale-free; tests `chart_text` (`number_format`, `label_hook_and_ticks`), `chart_options_text` (`formats`), `chart_text_golden` (`labels_light`: `$2K` ticks, `data_labels_light`: `1,715`) |
| Formatters: date | unit | the hook `ChartLabelFormat::hook` is in place and tested (`chart_text`, `label_hook_and_ticks`); the datetime formatter is the time model's work |
| Data labels (position End, Center, Base; offset; number format; bar, line, area, scatter, bubble) | done | headroom reserved so the tallest label is not cut; inside labels that do not fit are dropped; drawn once the initial tween ends; tests `chart_options_text` (`data_labels`, `raster_pixels`), `chart_text` (`reserves`), `chart_text_golden` (`data_labels_light`). Label background and per-series options are planned |
| Text options validation (font size, number format, rotation, trim, legend marker, data label offset) | done | `TESSERA_CHART_FONT_SIZE`, `_NUMBER_FORMAT`, `_LABEL_ROTATE`, `_LABEL_TRIM`, `_LEGEND`, `_DATA_LABELS`, `_TEXT_IGNORED`; test `chart_options_text` (`validation`) |
| Text at device resolution (`ChartTextContext::scale`) and determinism | done | integer compositing, bit-exact; tests `chart_text` (`scale_limits_and_determinism`), `chart_text_draw` (`clipping_and_determinism`), `chart_options_text` (`raster_pixels`), `chart_text_golden` (`scaled_2x_light`) |
| Axis lines and gridlines at nice ticks | done | gridlines at `chart_nice_ticks`, zero baseline; tests `chart_options_golden` (bar_light, scatter_light) |

## 5. Interaction

| Feature | Status | Notes |
| --- | --- | --- |
| Tooltip (shared, follow cursor, fixed position, custom content) | unit | content records, crosshair lines and overlay anchor (`chart_tooltip.hpp`, `ChartSurfaceHost::tooltip_overlay`); the tests are `chart_tooltip` (`bar_tooltips`, `line_tooltips`, `scatter_tooltips`) and `chart_interaction` (`host_wiring`); the tooltip box (title, a swatch, name and value line per series, light and dark, flipped and clamped inside the chart) is drawn into the chart image by the overlay; tests `chart_overlay` (`overlay_tooltip_and_theme`, `markers_and_crosshair`), golden `chart_overlay_golden` (`tooltips_light`, `tooltips_dark`). The Tooltip-layer route (`tooltip_overlay`) stays for owners that want a surface of their own |
| Hover and selection states (`states.hover/active`, `filter`: lighten, darken, none; `dim_others`; multiple selection) | done (C++) | `chart_states` (`hover_filter_and_dim`, `selection_state`, `tint_and_dim_unit`, `validation`); `chart_states_golden` (`states_light`, `states_dark`); [`chart-states.md`](chart-states.md). The TSX props and the `dataPointSelection` event wiring of the click are planned |
| Legend drawing (position top, bottom, left, right; swatch and name per series; wrap; `show`) | done | tests `chart_text` (`legend`), `chart_options_text` (`titles_legend_describe`), `chart_text_golden` (`legend_positions_light`, `labels_light`) |
| Legend (position, markers, click to toggle, hover to highlight) | unit | toggle model, series filtering before layout, colours pinned, hover dim, items as data (`chart_legend.hpp`); tests `chart_tooltip` (`legend_model`), `chart_interaction` (`legend_flow`, `surface_wiring`); the legend is clickable: hidden series stay in it as ghost entries with a struck-through name, hovering an entry dims the other series, and a toggle tweens the remaining series by stable identity (`ChartSeriesSpec::key`) and snaps under reduced motion; tests `chart_overlay` (`legend_layout_and_keys`, `legend_routing`, `legend_toggle_tween`), golden `chart_overlay_golden` (`legend_light`, `legend_dark`) |
| Zoom, pan, selection zoom (wheel, drag, pinch, reset, min/max clamps, tween, reduced motion) | done | `ChartViewport`, `apply_chart_window`, `ChartInteraction`; tests `chart_viewport` (`zoom_keeps_the_anchor`, `clamps`, `pan_follows_the_drag`, `pinch_from_the_start_window`, `tween_instants`, `reduced_motion_and_disabled`, `windowing`), `chart_interaction` (`zoom_flow`, `zoom_animation`, `pan_and_brush`, `gestures`). A "Reset zoom" button is drawn in the plot while zoomed (hot state on hover, click resets; golden `tooltips_*`); the toolbar with zoom in and out buttons is planned |
| Brush selection model (handles, body, new window, keyboard) | done | `ChartBrush`; tests `chart_viewport` (`brush_model`, `brush_keyboard`), `chart_interaction` (`pan_and_brush`, `keyboard_flow`). The selection rectangle (wash, edges, grips) is drawn over the plot (golden `brush_light`, `brush_dark`; test `chart_overlay` `zoom_reset_and_brush`); a brush chart and synced charts are in [`chart-axes-composition.md`](chart-axes-composition.md) section 6 |
| Events (`click`, `mouseMove`, `legendClick`, `dataPointSelection`, `zoomed`, `selection`) | done (C++) | scalar-payload records and handlers (`chart_events.hpp`); tests `chart_interaction` (`events_and_selection`, `legend_flow`, `zoom_flow`, `keyboard_flow`). The TSX props are planned |
| Export (SVG, PNG, CSV) | done | `chart_to_csv`, `chart_to_svg`, `chart_export_png` (own library, harness encoder); tests `chart_export` (`csv`, `svg`, `png`); [`chart-export.md`](chart-export.md). A toolbar button is planned |
| Keyboard navigation of data points | done (model) | `ChartKeyNav`, live text through `aria-live`, children data with bounds; tests `chart_tooltip` (`keyboard_navigation`, `keynav_children`), `chart_interaction` (`keyboard_flow`, `surface_wiring`). Child nodes in the accessibility tree are planned |
| Interaction options (`zoom`, `selection`, `tooltip`, `legend`) and validation | done | `chart_options.hpp`; test `chart_tooltip` (`option_validation`); design: [`chart-interaction.md`](chart-interaction.md) |

## 6. Annotations, titles and states

| Feature | Status | Notes |
| --- | --- | --- |
| Annotations: y line, x line, range band, point, text, image | done | value-to-pixel on the chart's own scale (vertical and horizontal bars, line, area, scatter), dashed rules, label plates, images through an RGBA8 compositor; tests `chart_annotations`; `chart_states_golden` (`annotations_light`, `annotations_dark`); [`chart-annotations.md`](chart-annotations.md) |
| Title and subtitle (left, centre, right; sizes) | done | tests `chart_text` (`titles`), `chart_options_text` (`titles_legend_describe`), `chart_text_golden` (`labels_light`) |
| No-data message, loading state | done | `options.no_data`, `options.loading` (skeleton of the chart kind, pulse); tests `chart_update` (`empty_states`, `loading_state`); `chart_states_golden` (`empty_*`); [`chart-states.md`](chart-states.md) section 3 |
| Responsive breakpoints (`responsive`) | done (C++) | rules on `max_width` or a `SizeClass`, overrides of the few options a small chart changes, resolved once per build; tests `chart_update` (`responsive_rules`); `chart_states_golden` (`responsive_*`); the `@media` and `@container` mapping is in [`chart-responsive.md`](chart-responsive.md) |
| Theme (light, dark, palette, monochrome), RTL, locales | planned | theme tokens, `direction` inheritance |
| Dynamic update API (`updateSeries`, `updateOptions`, `appendData`) | done | `chart_update.hpp` and `OptionsChartRaster::update_series`, `update_options`, `append_data` (tween or snap, sliding window); tests `chart_update` (`pure_update_functions`, `raster_updates`); [`chart-update-api.md`](chart-update-api.md). Streaming stays on `ChartSeriesRing`; the stock chart has its own tick append, `StockChartRaster::append` (tests `stock_candles` `test_append`, `stock_chart` `test_raster_and_streaming`, `stock_chart_golden` streamed-equals-final) |
| Accessibility: named `img` with per-point text | done | `describe_options_chart` (every series and point, capped at 200; with text it also leads with the title and subtitle and ends with the axis titles); tests `chart_options_text` (`titles_legend_describe`) and `chart_options` (surface_flow, describe_limits), `gallery_chart_options_runtime` |
| Accessibility: data table fallback | done | `chart_data_table`, `chart_data_table_text`, `ChartSurfaceAccessibility::data_table`; tests `chart_export` (`data_table`); [`chart-export.md`](chart-export.md) section 2 |
| Accessibility: per-point focus children | planned | extends the chart node accessibility of #1086 |

## 7. Order of work

1. Options record schema, TSX `Chart`, drawing of bar and scatter through the path seam, goldens (landed;
   see [`chart-options-api.md`](chart-options-api.md) section 5 for the honest form).
2. `ChartTween` (section 3), because every later type should be born animated.
3. Pattern and gradient fill units (section 2), `borderRadius`, markers, curves, dashed grid (landed; the
   pattern on a pie sector is a unit until pie and donut come through the options record).
4. Legend toggles, tooltip surface, annotations, axis variants and formatters.
5. New types in this order: radialBar, heatmap, candlestick, radar, polarArea, treemap, rangeBar,
   boxPlot, funnel, mixed and multi-axis.
6. Zoom, pan, brush, sync, toolbar, export.

Each step lands with tests, a goldens page and an update of this table; a row moves to **done** only
with a test name beside it.

## 8. Licensing and provenance

ApexCharts is a design reference only, like Astryx in [ADR-064](../../decisions/ADR-064-astryx-style-component-system.md):
no ApexCharts code, documentation text, examples, default palettes or assets are copied or linked, and
no ApexCharts package is a dependency. Tessera implements the same kind of options object from the
public feature list in its own code. The **typed public surface** derived from the reference — which
group is a Tessera record, which values are closed unions, and which keys are `na` — is
[`chart-options-typed.md`](../reference/chart-options-typed.md); the reference commit is recorded in
[`dependencies.md`](../specs/dependencies.md). Rules for contributors and agents: do not read the ApexCharts
source to translate it; do not use the name "ApexCharts" in component, package or product names (it
appears in design notes as a reference only); record any new reference in an ADR. Their license (a paid commercial license above a revenue
threshold, restrictions on embedding and competing products) binds users of their code, not an
independent implementation; confirm with counsel before a wide public release.

## 9. Companion types

Sankey, gantt, tree and stock charts (the ApexCharts family's separate products) are planned in
[`chart-companion-types.md`](chart-companion-types.md), with the same provenance rules as section 8.
