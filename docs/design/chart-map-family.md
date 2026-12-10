# Map chart family (#1536)

Design note for the map chart family: choropleth, bubble, hex tile maps, arcs and routes, and drilldown. The feature
tracker is [`chart-apexmaps-parity.md`](chart-apexmaps-parity.md); the raster map it builds beside is
[`map-component.md`](map-component.md) ([ADR-101](../../decisions/ADR-101-raster-map-component.md)). Sections 2 to 8 are
pure, deterministic geometry units in `tessera_chart` (no clock, no locale, no GPU); the scene, raster, surface and TSX
integration (sections 9 to 11) consume them the way the matrix charts consume `chart_heatmap`.

## 1. Units

| Unit | Header | Source | Test |
|---|---|---|---|
| Projections and fit transform | `chart_map_projection.hpp` | `chart_map_projection.cpp` | `chart_map_projection` |
| Geometry registry, join, diagnostics | `chart_map_geo.hpp` | `chart_map_geo.cpp` | `chart_map_geo` |
| Choropleth, bubbles, hit test, keyboard, data table | `chart_map_choropleth.hpp` | `chart_map_choropleth.cpp` | `chart_map_choropleth` |
| Hex and square tile maps, layout registry, morph | `chart_map_hex.hpp` | `chart_map_hex.cpp` | `chart_map_hex` |
| Great-circle arcs, routes, antimeridian cut, flow beads | `chart_map_arc.hpp` | `chart_map_arc.cpp` | `chart_map_arc` |
| Drilldown state and zoom tween | `chart_map_drill.hpp` | `chart_map_drill.cpp` | `chart_map_geo` |
| Point clustering and hexbin | `chart_map_cluster.hpp` | `chart_map_cluster.cpp` | `chart_map_cluster` |
| SVG, CSV and PNG export | `chart_map_export.hpp`, `chart_export_png.hpp` | `chart_map_export.cpp`, `chart_export_png.cpp` | `chart_map_export` |

## 2. Projections

Longitude and latitude in degrees go in; unit-sphere planar coordinates come out with y growing downwards. Mercator
(clamped at 85.0511 degrees), equirectangular, equal-area (Lambert cylindrical), Albers (equal-area conic, two
standard parallels) and orthographic. `center_lon` is the central meridian; for the globe `center_lon` and
`center_lat` are the rotation (the camera), so a spinning globe is a sequence of specs. A point that cannot be placed
(the far side of the globe, outside an Albers cone, non-finite input) projects to `nullopt`: consumers drop it instead
of drawing it in the wrong place. `map_unproject` is the inverse inside the domain and is round-trip tested for every
kind. `map_fit` computes the uniform scale and offset that centre a point set in an area, which is also how a
drilldown extent is found.

## 3. Geometry packs, registry, join

A geometry is regions keyed by a stable code (ISO-3, state abbreviation, ISO-3166-2). A region is polygons of rings
(ring 0 outer, later rings holes) plus an optional `child_geometry` id for drilldown. Packs are built into the
application, never downloaded at runtime. The registry refuses a pack without `attribution` (provenance is a
registration requirement), with empty or duplicate region keys, or with polygons of fewer than three finite points; each
refusal is a `TESSERA_CHART_MAP_GEOMETRY` diagnostic.

`map_join` matches data to regions by key. Diagnostics never gate the result: `TESSERA_CHART_MAP_JOIN_UNMATCHED`,
`TESSERA_CHART_MAP_JOIN_DUPLICATE` (first wins), `TESSERA_CHART_MAP_VALUE` (non-finite value). With
`fuzzy = true` a datum also matches on key case, then on the display name with punctuation and spaces removed, and every
fuzzy match emits `TESSERA_CHART_MAP_JOIN_FUZZY` so it is never silent. The tile map joins through the same function,
so one dataset serves the boundary and the hex view.

## 4. Choropleth and bubbles

`layout_choropleth` projects every region (a ring with a hidden vertex is dropped whole), fits the extent, and fills each
region from the heatmap colour scale (sequential or ranges, forced min and max, no-data colour), so legends share one
implementation. It returns projected polygons, bounds and the centroid of the largest visible polygon.
`choropleth_region_at` does point-in-polygon with holes. `choropleth_navigate` is the keyboard model: arrows move to the
nearest centroid in that direction (straight line favoured), Next and Previous walk reading order, hidden regions are
skipped. `choropleth_table` is the data-table fallback (sorted by name, locale-free numbers).
`layout_map_bubbles` sizes by area: radius is `max_radius * sqrt(v / vmax)`, floored at `min_radius`, largest first
so small bubbles draw on top; non-positive values draw nothing.

## 5. Arcs and routes

`map_arc` resamples the great circle by slerp at a maximum angular step (default 2 degrees, capped per arc), or a
straight longitude/latitude interpolation when `straight` is set; the short way round is always taken. Antipodal and
zero-length arcs degrade to the straight form. The result is cut at the antimeridian: each piece ends on +-180 and the next
starts on the other side at the interpolated latitude. `map_route` joins legs and cuts once. `map_project_polylines`
splits a piece where a point is hidden. Flow beads (`map_flow_beads`) sit at slot centres along the projected line and
shift with a phase supplied by the chart tween loop; under reduced motion the phase is ignored, so a static map needs no
animation loop and idles with zero wakes.

## 6. Hex and pixel tile maps

A `MapTileLayout` is a table of cells (key, column, row) with shape Hex (pointy-top, odd rows shifted half a cell right)
or Square (pixel map). `register_layout` validates keys and coordinates. `layout_tile_map` fits the table, joins and
colours cells, and shrinks the drawn polygon by half the gap so the lattice stays regular. The morph tween
(`map_morph_ring`) resamples both outlines to the same point count by arc length and rotates the target's start index to
minimise the summed distance, so a boundary and its cell morph without twisting. The seven shipped cell tables named in
the tracker are data work and remain (section 9).

## 7. Drilldown

`MapDrillState` holds the breadcrumb. `drill` opens a region's child geometry when it is registered (otherwise a
`TESSERA_CHART_MAP_DRILL` diagnostic and unchanged state); `up`, `to_crumb`, and the keys Escape, Backspace and Home
navigate back. `map_zoom_rect` eases the camera extent between two rectangles; `map_zoom_progress` returns 1 for a
non-positive duration, which is how reduced motion completes the zoom at once.

## 8. Accessibility

Every type has a non-pointer route: keyboard region navigation, the data-table fallback, breadcrumb keys, the live text of the focused item and the focus ring (section 9).

## 9. Scene, raster and surface

`build_map_scene` (`chart_map.hpp`) turns a `MapSpec`, a `MapPack` and the `MapDrillState` into a `MapScene` of items
in raster pixels: region polygons (and, with a tile layout, the cell of each region), bubbles, arcs with their projected
pieces, endpoint markers, the legend, the breadcrumb and the static text. It reuses the units of sections 2 to 7, so the
drawn marks, the hit test, the tooltip and the keyboard order agree by construction. `MapChartRaster`
(`chart_map_raster.hpp`) draws it into a retained RGBA8 image through the path seam, and `ChartSurface::make_map` hosts it
like every other chart kind (ticking, damage, accessibility text, the wake rule).

| Unit | Source | Test |
|---|---|---|
| Sample pack (an invented archipelago, one child geometry, two tile tables, six harbours) | `chart_map_pack.cpp` | `chart_map_scene` |
| Scene: regions, tiles, bubbles, hit test, keyboard links, RTL mirror | `chart_map_build.cpp`, `chart_map_scene.cpp` | `chart_map_scene` |
| Arcs, routes and markers | `chart_map_scene_flow.cpp` | `chart_map_scene` |
| Title, breadcrumb, legend | `chart_map_scene_chrome.cpp` | `chart_map_scene` |
| Tooltip lines, live text, description, data table | `chart_map_text.cpp` | `chart_map_scene`, `gallery_chart_maps_runtime` |
| Raster state, clocks, input; drawing | `chart_map_raster.cpp`, `chart_map_draw.cpp` | `chart_map_raster`, `chart_map_golden` |
| Surface factory | `chart_map_surface.cpp` | `gallery_chart_maps_runtime` |

**Layouts.** `options.layout` is Boundary, Hex or Pixel; Hex and Pixel resolve the cell table `<geometry>-hex` or
`<geometry>-pixel` (or `tile_layout`) in the pack and fall back to the boundary map when it is missing (a child geometry
has none). The scene always carries both shapes of a region, so the layout can change without a rebuild of the join.

**Legends.** A choropleth gets a gradient bar (eight samples of the scale, the extent as text) or one chip per range with
its name; a bubble map gets three circles (the largest, half and a tenth of it) scaled to fit the legend row; arcs get a
line swatch and `flow_label`. Without a text backend the scene has no legend and reserves no room for it.

**Tooltip and states.** The tooltip is the shared companion readout: name, value (or "No data"), and "Click to open" on a
region with a child map; an arc reads "A to B" and its volume. Loading draws the geometry as a pulsing neutral skeleton with
the text in a pill and hides the data; an empty join (no value, no bubble, no arc) draws the muted map with the no-data
pill, unless `no_data_enabled` is false.

**Animation (required for every type).** All times come from the caller's `advance(dt)`; nothing reads a clock.

| What | Behaviour | Reduced motion |
|---|---|---|
| First reveal | regions and bubbles pop from their centres with a fade; arcs draw along their length, markers after | end state at once |
| Data update | fills blend, bubbles tween size (stable key per region) | at once |
| Layout change | each boundary outline morphs into its cell (`map_morph_ring`) on the dynamic speed, labels return at the end | at once |
| Drilldown | the opened region zooms to fill the plot while the child map grows out of it; up is the reverse | at once |
| Camera | `zoom_by` and `pan_by` ease over 200 ms and keep the point under the anchor fixed | at once |
| Hover | the region under the pointer lightens (the shared tween emphasis) | instant |
| Flow beads | travel along each arc, `flow_period_ms` per cycle; the only perpetual animation | rest positions |
| Loading | the skeleton pulses | still |

`animating()` is true only while one of these runs, so a static map, a map with animations off and any map under reduced
motion schedules no wake and presents nothing (`gallery_chart_maps_runtime` checks the host's `animating()` for the arcs
before and after reduced motion). The last frame of any tween is bit-identical to a never-animated map.

**Camera and clipping.** The path seam has no clip, so while the picture is zoomed or in a drill transition the margins are
painted over with the theme background before the title, breadcrumb, legend and text are drawn; on a transparent surface
the margins therefore become opaque while the camera is away from rest.

**Selection and events.** `click()` returns what it did (`Select`, `Deselect`, `Drill`, `Crumb`); `selection()` lists
the selected keys, which draw with an accent outline. `link.group` (shared selection across charts) is later.

## 10. TSX records

`packages/tessera-ui/Chart.tsx` carries the map keys beside the cartesian ones: the `type` values `choropleth`,
`bubbleMap`, `arcs` and `routes`; `series[].regions` (`{ key, value }`) and `series[].flows` (`{ from, to, value, name,
straight, via }`); and `options.geo` (`geometry`, `label`, `projection`, `centerLon`, `centerLat`, `layout`, `tileLayout`,
`fuzzyJoin`, `drilldown`, `zoom`, `maxZoom`, the scale colours `low`, `high`, `noDataColor`, `min`, `max`, `reverse`, `ranges`,
`maxRadius`, `minRadius`, `straight`, `beads`, `flowBeads`, `flowPeriod`, `flowLabel`, `loading`, `loadingText`,
`noDataText`, `noData`). The common groups `title`, `theme.mode`, `legend.show`, `tooltip.enabled`, `dataLabels.enabled`,
`animations` and `colors` are read too. `map_spec_from_records` (`chart_map_record.hpp`) maps them; the cartesian
`chart_spec_from_records` ignores the new members. The type is `bubbleMap`, not `bubble`, because `bubble` is the cartesian
bubble chart. A name or colour that does not parse is a `TESSERA_CHART_RECORD_VALUE` diagnostic that keeps the default; an
unknown map type is an Error. The gallery page `ChartMapsPage.tsx` (`--page chart-maps`) writes all six forms, and
`gallery_chart_maps_runtime` builds the generated page under `TestApp`, maps the records, attaches real map surfaces by id
and drives the animation with the deterministic clock.

## 11. Goldens

`tests/golden/baseline/chart_map/` (ThorVG and the real chart font, bit-exact, regenerate with
`chart_map_golden_tests --update-goldens` and look at every image): `map_types_light` and `map_types_dark` (choropleth with
labels, bubble, hex, pixel with ranges, arcs with beads at rest, the drilled child) and `map_states_light` (hover tooltip,
zoom, loading, no data, right-to-left, the morph at its half, a drill transition at its half, the arc reveal at its half).

## 12. Clustering and export

**Clustering (bubble maps).** `options.cluster` (TSX `geo.cluster`, `clusterSize`, `clusterShape`, `clusterMin`) bins the
bubble anchors (named places and region centroids) in pixel space. `map_cluster_points` is pure: a square grid or a
pointy-top hexagon lattice of cells `cell` pixels wide, bins ordered by (row, column), members in input order, the centre
the mean of the members and the value their sum. A bin with fewer than `min_points` members is not merged, each member
stays an ordinary bubble. A merged bubble is a `MapItem` of kind Bubble with `count` and `members`, id
`cluster:<col>,<row>`, title "N places", the sum as its value (area-proportional with the rest) and the count written on
it. The raster keeps `cluster.zoom` equal to the camera's target zoom and rebuilds when it changes, dividing the cell by it,
so `click()` or Enter on a cluster calls `zoom_by(center, 2)` (`MapClick::Kind::Expand`) and the same places bin finer;
reset returns to the coarse bins; at max zoom the click selects as before. Animation is the ordinary data-update tween
(stable keys), so reduced motion applies it at once and a static clustered map idles with zero wakes.

**Export.** `map_to_svg` builds the same scene as the raster and writes the final picture: region or tile-cell paths
(even-odd, with a `<title>` each), bubbles and markers as circles, arcs as stroked polylines, legend swatches, then the
scene text (title, breadcrumb, legend text, cluster counts) when a text backend is given; it never exports an animation
frame, flow beads, hover or selection. Data labels and the tooltip are drawn by the raster only. `map_to_csv` writes the
data table (regions, places or flows) with RFC 4180 quoting; name and key cells that start with `= + - @` get a leading
apostrophe, the value column is a number and is not guarded. `map_export_png` (library `tessera_chart_export_png`) encodes
the retained raster, optionally composited over an opaque background.

## 13. What remains

Real boundary and tile packs with their provenance (only the invented sample is bundled), hexbin density drawn as filled
cells, `link.group`, annotations, pattern and image fills, pinch and box selection and the host's wheel and drag routing to
the camera, interactive legend toggles, story mode and time playback, and map-to-chart morphing.
See the tracker, [`chart-apexmaps-parity.md`](chart-apexmaps-parity.md). Decisions: [ADR-117](../../decisions/ADR-117-map-chart-family-surface.md).
