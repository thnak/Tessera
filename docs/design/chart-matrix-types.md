# Matrix chart types

Status: implemented (2026-12-08), not yet wired into the options-record `Chart` surface or the TSX element.
Heatmap, treemap, box plot, range bar, range area and timeline of the ApexCharts feature list
([`chart-apexcharts-parity.md`](chart-apexcharts-parity.md) section 1), drawn natively in Tessera's own
code (provenance rules of section 8 of that note: a design reference only, own palettes, own records).
They share one record (`MatrixSpec`), one scene (`MatrixScene`) and one raster (`MatrixChartRaster`),
and each type has a pure layout unit with its own test executable. Candlestick in the options record is
not part of this group (`StockChart` exists, see [`chart-companion-types.md`](chart-companion-types.md)).

The family is a self-contained module like the Sankey and tree charts: it does not edit `ChartType`,
`ChartSpec`, `OptionsChartRaster` or `ChartSurface`, so it lands without touching the options chart
that other work extends. Lowering from the options object to a `MatrixSpec` is a follow-up (section 9).

## 1. Layering

| Layer | Header | Source | Test (ctest name) |
| --- | --- | --- | --- |
| Shared colour and diagnostic helpers | `chart_matrix_common.hpp` | `chart_matrix_common.cpp` | covered by the tests below |
| Heatmap layout | `chart_heatmap.hpp` | `chart_heatmap.cpp` | `chart_heatmap` |
| Treemap layout and drill model | `chart_treemap.hpp` | `chart_treemap.cpp` | `chart_treemap` |
| Box plot layout | `chart_boxplot.hpp` | `chart_boxplot.cpp` | `chart_boxplot` |
| Range bar and timeline layout | `chart_range_bar.hpp` | `chart_range_bar.cpp` | `chart_range_bar` |
| Range area layout | `chart_range_area.hpp` | `chart_range_area.cpp` | `chart_range_area` |
| Record, scene, text, a11y | `chart_matrix.hpp` | `chart_matrix_scene*.cpp`, `chart_matrix_text.cpp` | `chart_matrix` |
| Raster: tween, hover, keyboard, draw | `chart_matrix_raster.hpp` | `chart_matrix_raster.cpp`, `chart_matrix_draw.cpp` | `chart_matrix_raster` |
| Pixels | | `tests/gpu/chart_matrix_golden_tests.cpp` | `chart_matrix_golden` |

The layout units take pixels and values and return rectangles and polygons: no rendering, no text, no
clock, no locale. The scene builder owns the margins (it measures labels through the chart text backend),
the tween keys, the hover family of each item, the keyboard neighbours and the text. The raster draws
items from the tweened records.

## 2. Heatmap

A rows x columns grid, row 0 on top. Colour scales: a **sequential** ramp from `low` to `high` over the
data extent (or a forced min and max), or **ranges** (`from`, `to`, colour, name: the first range that
holds the value wins, a value in no range is no-data). A missing, ragged or non-finite value is a no-data
cell. A flat extent reads as the middle of the ramp. The default ramp is light-to-deep blue on a light
theme and a dark-to-bright blue on a dark one; a ramp the author sets is never changed. The legend is a
24-step bar with the min and max, or one swatch per range. Cells show their value when it fits.
Limits: 250000 cells. Diagnostics: `TESSERA_CHART_MATRIX_DATA`, `TESSERA_CHART_MATRIX_SCALE`.

## 3. Treemap

Squarified layout (rows laid along the shorter side while the worst aspect ratio improves), exact tiling of
the area, sibling areas proportional to their values, biggest first. Groups draw a header band (the name)
and lay their children in the body below it; a group too small for a body, or past `max_depth`, is one
collapsed tile. Node ids are the pre-order index in the full tree (root 0), so tween keys and the
drill-down state survive a data change that keeps the tree shape. **Drill-down** is the model
`TreemapDrill`: `drill(root, id)` makes a descendant group the view root, `up()` goes back, `validate`
drops a stale path; the scene shows the subtree over the whole area with a `root > group` breadcrumb. Enter
on a focused group drills in, Escape with nothing focused goes up, and the zoom is the update tween (tiles
that stay move and resize, new tiles grow in, old ones fade out). Limits: 100000 nodes.

## 4. Box plot

Per group the five-number summary from raw samples (linear-interpolated quartiles, whiskers to the last
sample inside 1.5 x IQR, the rest outliers) or a given summary (validated: finite and ordered), laid out
on a nice (or forced) value axis, vertical or horizontal. A glyph is six items plus one per outlier: two whisker
lines, two caps, the box, the median line (with its value as a label) and the outlier circles; every part
hovers through the box, so the whole glyph grows and the rest dim.

## 5. Range bar and timeline

Items `{category, start, end}` per series. **Grouped** puts the series of a category side by side,
**Overlap** shares the slot, **Lanes** (the timeline) packs every item of a category into the first
sub-lane where it does not overlap, so one row holds many bars (a simple Gantt without dependencies; the
full model is [`chart-companion-types.md`](chart-companion-types.md) section 4). The axis is numeric or
**time**: values are epoch microseconds, the ticks come from the zone-aware generator
(`chart_zoned_time_ticks`, DST-correct) and the labels from `chart_time_label`; the domain is repaired by
`chart_time_view_from_micros` (swapped, widened when empty, clamped), a non-finite or wholly outside item
is skipped with a diagnostic, and a partly outside item is clipped (`clipped_start`, `clipped_end`). A
zero-length item keeps a minimum length. Diagnostics: `TESSERA_CHART_MATRIX_RANGE`, `_TIME`, `_DATA`.

## 6. Range area

Per series a low and a high value per category; bands are closed polygons over runs of consecutive valid
points (a gap splits the band), with straight, smooth or monotone edges (`ChartCurve`) and an optional
midline. Hover and the legend work per series.

## 7. Animation (required for every type)

| Feature | Behaviour | Test |
| --- | --- | --- |
| Initial reveal | heatmap cells, tiles, box glyphs and bands pop in from their centres with a fade; range bars and timeline bars grow from the axis with the `gradually` stagger (capped so a long list finishes in about `speed`), mirrored in RTL | `chart_matrix_raster` (`test_reveal`, `test_stagger_and_rtl`) |
| Final frame | bit-identical to a never-animated chart | `test_reveal` (fingerprint compare) |
| Update tween | by stable key; added items grow in, removed ones fade (kept as ghosts until the tween ends); `dynamic: false` snaps | `test_update_tween`, `test_leaving_and_entering` |
| Drill-down | the treemap zoom is the update tween | `test_drill_and_keyboard` |
| Hover emphasis | the hovered glyph grows (bars, outliers), gets a contrast outline (cells, tiles) or brightens (bands); the other items dim; leaving restores the static scene | `test_hover_and_tooltip` |
| Reduced motion | the record flag or `set_reduced_motion`: end state at once, also mid-flight | `test_reduced_and_idle` |
| Idle | `advance` and `update` do nothing and `animating()` is false, so no wake | `test_basics`, `test_reduced_and_idle` |

Time is an explicit input (`advance(dt_ms)`, fixed step), never a clock. The tween is `ChartTween`
([`chart-apexcharts-parity.md`](chart-apexcharts-parity.md) section 3). Redraws reuse a pooled shape list;
text compositing, the tooltip and a curved range area's flattening still allocate, as the other chart
rasters do.

## 8. Interaction, text and accessibility

- **Tooltip hit model**: `matrix_hit_test` (a circle by distance, a band by its horizontal span and its
  y extent, a rect by containment, topmost wins); `matrix_tooltip_lines` gives the title and value; the
  raster draws the box with `layout_companion_tooltip` when a text backend exists.
- **Keyboard**: every item carries left, right, up and down neighbours (grid for the heatmap; siblings,
  parent and first child for the treemap; along a category by start and across categories for the bars;
  along a series and across series for the bands). Home and End, Enter (drill or activate), Escape. The
  roving focus draws a ring; `live_text()` is the live-region text. In RTL the left and right links swap.
- **Text**: tick labels, category names, title, legend, in-item labels (cut with an ellipsis to the item,
  dropped when nothing fits) are glyph runs; none without a backend, and the data stay in the a11y text.
- **Accessibility**: `describe_matrix` (every point, capped at 200, then "and more") and
  `matrix_data_table` (a header and up to 500 rows per kind, the data-table fallback).
- **Theme and direction**: light and dark palettes and colours of our own; `options.rtl` mirrors the whole
  picture (geometry, labels, anchors, legend, keyboard links, the grow origin).

## 9. Not done, and integration notes

- Not yet lowered from the `Chart` options object or reachable from TSX; `ChartType` has no entries for
  these kinds. The follow-up maps `type: "heatmap" | "treemap" | "boxPlot" | "rangeBar" | "rangeArea"` and a
  timeline option to `MatrixSpec` and hosts the raster in a `ChartSurface` factory.
- The legend does not toggle series or ranges yet (the range index helper `heatmap_cells_in_range` is
  there for it); zoom, brush and annotations are not applied to this group.
- Child nodes in the accessibility tree are not emitted; the data table and live text are the interface.
- Goldens were generated on the Linux reference host; light and dark sheets, the reveal instants and the
  state sheet (hover, focus, drill-down, range scale, RTL) are in `tests/golden/baseline/chart_matrix/`.
