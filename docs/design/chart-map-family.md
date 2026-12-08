# Map chart family (#1536)

Design note for the map chart family: choropleth, bubble, hex tile maps, arcs and routes, and drilldown. The feature
tracker is [`chart-apexmaps-parity.md`](chart-apexmaps-parity.md); the raster map it builds beside is
[`map-component.md`](map-component.md) ([ADR-101](../../decisions/ADR-101-raster-map-component.md)). Everything here is
a pure, deterministic geometry unit in `tessera_chart` (no clock, no locale, no GPU): the scene and raster integration
(section 9) consumes these units the way the matrix charts consume `chart_heatmap`.

## 1. Units

| Unit | Header | Source | Test |
|---|---|---|---|
| Projections and fit transform | `chart_map_projection.hpp` | `chart_map_projection.cpp` | `chart_map_projection` |
| Geometry registry, join, diagnostics | `chart_map_geo.hpp` | `chart_map_geo.cpp` | `chart_map_geo` |
| Choropleth, bubbles, hit test, keyboard, data table | `chart_map_choropleth.hpp` | `chart_map_choropleth.cpp` | `chart_map_choropleth` |
| Hex and square tile maps, layout registry, morph | `chart_map_hex.hpp` | `chart_map_hex.cpp` | `chart_map_hex` |
| Great-circle arcs, routes, antimeridian cut, flow beads | `chart_map_arc.hpp` | `chart_map_arc.cpp` | `chart_map_arc` |
| Drilldown state and zoom tween | `chart_map_drill.hpp` | `chart_map_drill.cpp` | `chart_map_geo` |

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

Every type has a non-pointer route: keyboard region navigation, the data-table fallback, breadcrumb keys. The live
announcement strings and the focus ring belong to the scene integration (section 9).

## 9. What remains

Tracked in the parity table: scene and raster integration (`ChartNode` wiring, legend and tooltip drawing, hover and
selection states, live announcements), the geometry and tile packs with their provenance, point clustering and hexbin,
`link.group`, annotations, pattern and image fills, the camera (pan, zoom, pinch, box selection), story mode, PNG and SVG
export, and the options-object API with record-typed props.
