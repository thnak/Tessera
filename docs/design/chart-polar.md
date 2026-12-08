# Polar charts: radialBar, gauge, polarArea, radar, funnel, pyramid

Status: implemented (2026-12-08), tracked in [`chart-apexcharts-parity.md`](chart-apexcharts-parity.md)
section 1. These six types share one layout vocabulary (marks on a centre or a centre line), one
drawing unit and one raster, `PolarChartRaster`. ApexCharts is a design reference only
([section 8 of the parity note](chart-apexcharts-parity.md#8-licensing-and-provenance)).

## 1. Why a sibling raster

`OptionsChartRaster` is a cartesian raster: its scene, tween records, tooltip, key navigation and
overlay all read bars, scatter marks or line points on two axes. The polar types have no axes, so
they take the same route as pie and donut: their own raster over the same seams. What is shared
and reused as is: `ChartSpec` and `validate_chart_options`, the path seam (`PathRasterizer`),
`ChartTween`, `chart_pattern` and `chart_gradient` fills, `chart_text` (layout, font backend), the
overlay tooltip box (`build_chart_overlay`), `ChartKey`, and `ChartSurface` through
`ChartSurface::make_polar`. The type is selected by `ChartSpec::type` (`ChartType::RadialBar`,
`Gauge`, `PolarArea`, `Radar`, `Funnel`, `Pyramid`; names `radialBar`, `gauge`, `polarArea`,
`radar`, `funnel`, `pyramid`); the options live in `options.polar` (`chart_polar_options.hpp`).

## 2. Data and layout

`layout_polar(spec, params)` (`chart_polar.hpp`) is pure: values and a plot rectangle in, marks out.
One mark is one data item, so the drawn shape, the hit test, the tween record, the label and the
tooltip agree by construction.

| Type | Reads | Mark | Geometry |
| --- | --- | --- | --- |
| radialBar | `series[0].data`, `xaxis.categories` | Ring per value | concentric rings, outermost first; the arc sweeps `(v - min) / (max - min)` of the dial (default 0..100, full circle) over a faint track; `hollow_ratio`, `ring_gap`, `rounded_caps` |
| gauge | `series[0].data[0]` | Arc | a dial (default 240 degrees) fitted to its bounding box, so a semicircle sits low in its plot; `thresholds` tile the track in zone colours and colour the value arc; value and name in the centre, min and max under the ends |
| polarArea | `series[0].data` | Wedge per value | equal angles, radius follows the value on a nice scale; ring grid at the ticks |
| radar | every series, `xaxis.categories` | Vertex per series and spoke | spokes evenly spaced from 12 o'clock; polygon or circular grid from the nice scale (`yaxis.min`/`max` force it); filled or lines only; markers |
| funnel | `series[0].data` | Segment per value | centred trapezoids, widths follow the values, equal heights; `Bars` or `Trapezoids` (each segment ends where the next begins, the last narrows by `neck_ratio`) |
| pyramid | `series[0].data` | Segment per value | a triangle cut into segments whose heights follow the values |

Angles are screen radians (y down, clockwise positive, 12 o'clock is -pi/2), the convention of
`chart_pie.hpp`. Hidden items (legend toggles) keep their mark at zero extent so a toggle tweens by
identity. At most `kMaxPolarItems` (64) items are drawn.

## 3. Drawing

`build_polar_shapes` (`chart_polar_draw.hpp`) turns marks into `PathShape`s: tracks, grid, marks,
then the focus outline. Arcs are cubic quarter segments (`append_arc`); a ring segment is one closed
sub-path, an even-odd ring for a full turn, with optional half-circle caps whose tips sit on the
logical angles (`append_ring_segment`, area-checked against the analytic value). Fills follow
`options.fill`: Solid (`fill.opacity` default 1; 0.85 polar area; 0.25 radar), Gradient (stepped
bands of the flattened shape, `chart_gradient.hpp`) and Pattern (`hatch_sector` for rings, arcs and
wedges, `hatch_convex` for segments; a radar polygon is not convex, so it is drawn solid with the
warning `TESSERA_CHART_POLAR_IGNORED`). `PolarShapes` keeps shapes and their segment storage between
frames: a solid chart redraws without allocating once the pool has grown. Gradient and pattern fills
build temporary geometry per redraw.

## 4. Animation (every type)

| Phase | Behaviour | Test |
| --- | --- | --- |
| Initial grow | rings and the gauge arc sweep open, wedges fan open, radar vertices travel out from the centre, segments unfold from the centre line; per-item stagger with `animations.gradually` | `chart_polar_anim` (`grow_instants`, `grow_values`) |
| Final frame | bit-identical to the never-animated chart | `grow_instants`; `chart_polar_golden` |
| Update | `set_spec` and legend toggles tween by identity (`options_chart_key(series, index)`); `dynamic: false` snaps | `update_tween`, `legend_toggle` |
| Hover and focus | emphasis tween: a ring or arc thickens, a wedge grows, a segment widens, a radar series thickens its line and shows its marker; the others dim by 40 percent; leaving restores the static frame bit for bit | `hover_emphasis` |
| Reduced motion | end state at once, from the host (`set_reduced_motion`) or the record; a mid-flight flip finishes the tween | `reduced_motion` |
| Idle | no tween means no wake and no redraw | `idle` |

The tween records reuse `ChartTweenRecord`: angles for rings, arcs and wedges, `radius` for a wedge's
reach, a radar vertex's distance and a segment's bottom half width, `rect` for segment tops. Data
labels and the radar axis labels are drawn once the grow has settled. A removed item (a shorter data
array) disappears at once; added items grow.

## 5. Interaction and accessibility

- Hit model: `polar_hit` (a ring or arc is hit on its whole track, a wedge on its sector, a segment
  inside its trapezoid, a radar vertex within a reach, the nearest wins); `PolarChartRaster::mark_at`.
- Tooltip: `polar_tooltip` builds a `ChartTooltip` (a radar lists every shown series at the spoke) drawn
  by the shared overlay in light and dark; `options.tooltip.enabled` switches it off. Hover wins over
  keyboard focus.
- Keyboard: `key(ChartKey)`; arrows walk the marks (radar: left and right along a series' spokes, up
  and down between series), Home and End, Enter and Space report `activated`, Escape clears; hidden
  marks are skipped; `live_text()` is the live-region label and `children()` the accessibility children
  (label and bounds). The focused mark is outlined and emphasised.
- Per-point text: `describe_polar_chart` (the `aria-label` value, title first, at most 200 values) and
  `polar_data_table` (the data table fallback: header and one row per item or spoke). `ChartSurface`
  reports the description as its accessibility value.
- Legend: one entry per point (per series for a radar), swatch and name through `chart_text`;
  `legend_hit` and `toggle_hidden` hide and show an item with a tween. A gauge has no legend.

## 6. Text, themes and RTL

Titles and the legend come from `layout_chart_text` (axes off); the plot it leaves is the polar plot.
Data labels: centred in a ring, wedge or segment when they fit (dark or white ink by fill
luminance), above a radar vertex, in the middle of a gauge. Light and dark follow
`options.theme.mode`; the tooltip and the focus outline follow it too. `options.polar.rtl` mirrors
the chart: dials, wedge order and radar spokes turn counter-clockwise (negative sweeps), the legend
and the title swap edges; funnel and pyramid are symmetric.

## 7. Validation

Codes `TESSERA_CHART_POLAR_ANGLE`, `_RATIO`, `_DOMAIN`, `_SPOKES`, `_ITEMS`, `_NEGATIVE`, `_IGNORED`,
`_RINGS` (documented in `chart_polar.hpp`); `validate_chart_options` runs them. Zoom and selection on
a polar type warn `TESSERA_CHART_ZOOM_IGNORED`. Test: `chart_polar` (`validation`).

## 8. Tests and goldens

| Executable | Covers |
| --- | --- |
| `chart_polar` | layout of all six, hit model, records, arc geometry, shapes and fills, validation, names, text alternative, data table, tooltips |
| `chart_polar_anim` | grow, update, hover, reduced motion, idle, legend toggle, keyboard, text and tooltip pixels, RTL, `ChartSurface` and host, refusals |
| `chart_polar_golden` | ThorVG goldens with the real font in `tests/golden/baseline/chart_polar/`: `polar_radial`, `polar_area_radar`, `polar_stack` (light and dark), `polar_fills_light`, `polar_rtl_light`, `polar_anim_light` (6 types at 0, 300, 600 ms and finished), `polar_hover_light`, `polar_hover_dark`; analytic ink checks; determinism; finished animation equals static |

## 9. Not done

- Not routed through `OptionsChartRaster` (it refuses these types, like pie and donut): a spec of a
  polar type needs `PolarChartRaster` or `ChartSurface::make_polar`. The TSX `Chart` element does not
  create it yet.
- `ChartInteraction` (legend click events, zoom controller) reads cartesian scenes and is not used;
  the raster exposes `legend_hit`, `toggle_hidden`, `key` and `set_hover_point` directly.
- Multi-stop and radial gradients, `dropShadow` and the value-axis dash of the grid are not drawn.
- A gauge needle, nested gauges and a stacked radialBar (several series on one ring) are not drawn.
