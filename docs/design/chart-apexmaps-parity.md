# ApexMaps parity (map chart family)

Design reference only (nothing copied): the public ApexMaps feature list at apexcharts.com/apexmaps. Tessera builds its own
versions, including the ones ApexMaps sells as Premium. Status words follow
[`chart-apexcharts-parity.md`](chart-apexcharts-parity.md): nothing is "done" without a test. Foundation:
the raster map ([`map-component.md`](map-component.md), [ADR-101](../../decisions/ADR-101-raster-map-component.md)).
The geometry units, the surface and the TSX record are in and tested (ADR-117); design and the list of what remains:
[`chart-map-family.md`](chart-map-family.md) (#1536). No "Apex" in identifiers.

| Feature | Status | Notes |
|---|---|---|
| choropleth (region fill by value, join by key, sequential and range scales, legend, tooltip, keyboard) | done: surface, animated, TSX `type="choropleth"`, tested, golden | `MapChartRaster` through `ChartSurface::make_map`: reveal pop, fill blend on update, hover, tooltip, gradient or range legend, keyboard, zoom and pan; the pack is the invented sample archipelago, real boundary packs are data work |
| bubble map (area-proportional, sqrt scale) and marker series | done: surface, animated, TSX `type="bubbleMap"`, tested, golden | bubbles at region centroids or at named places, size legend (circles scaled to fit the row), hover and tooltip; `bubbleMap` because `bubble` is the cartesian chart |
| projections (Mercator, equal-area, conic, orthographic globe with rotation) | done: math unit and `geo.projection`, tested | pure math unit with tests per projection; the globe rotation is `centerLon` and `centerLat` of the spec, a camera that spins it is later |
| geometry registry (world, countries, US states, EU, JP prefectures, BR, DE, ...) | partial: registry, invented sample pack, no real packs | build-time packs (simplified boundaries), provenance and attribution, no runtime download; only tiny original sample geometry is bundled, real packs need a sourcing and licence decision |
| **hex tile maps (tilegrams)**: `layout: hex`, custom layout tables, morph between boundary and hex | done: layout, registry, morph on the surface, TSX `geo.layout`, tested, golden | layout is a property of the geometry, keyed like the boundary pack; `isles-hex` ships with the sample; `geo.layout` change morphs each outline into its cell on the dynamic speed; the seven real-world tables of the reference are data work |
| pixel maps | done: square cells, `geo.layout: "pixel"`, tested, golden | same cell-table machinery as hex (`isles-pixel`) |
| **arcs and routes**: great-circle arcs, straight option, antimeridian cutting, endpoints, line routes through vertices, flow beads (animated) | done: surface, animated, TSX `type="arcs"`, tested, golden | arcs draw themselves on the reveal, markers at the ends, width by volume, beads travel with animations on and rest under reduced motion (the one perpetual animation); endpoints by place key or region key, `via` vertices make a route |
| **drilldown scoped to the click**, breadcrumb | done: click and Enter, breadcrumb, zoom transition, keys, tested, golden | click or Enter on a region with a child geometry opens it scoped to that region; the old map zooms to fill the plot while the child grows out of it (reverse going up); breadcrumb click, Escape, Home |
| point clustering and hexbin | done for bubble maps: `geo.cluster`, grid or hex lattice, counted bubbles, click or Enter expands, tested | `chart_map_cluster.hpp` bins projected places (and region centroids) by a lattice cell of `clusterSize` pixels, merges a bin of at least `clusterMin` into one bubble at the mean position with the summed value and its count written on it; the cell shrinks with the camera zoom, so a click zooms 2x about the cluster and the same places bin finer. Hexbin density as filled hexagon cells (instead of bubbles at the mean) is not drawn yet |
| linked selection across maps and charts (`link.group`) | planned | shared selection state, same seam as synced charts |
| annotations (editorial labels, callouts) | planned | reuses chart annotations |
| pattern and image fills | planned | reuses chart patterns and the retained-image seam |
| camera: zoom, pan, pinch, box selection, `view` API and view-change event | partial: zoom and pan on the raster, tested | `zoom_by` about an anchor, `pan_by`, `reset_view`, eased; hit testing follows; pinch, box selection and the surface host wheel and drag routing are later |
| story mode and time playback, map-to-chart morphing | planned | later; animation required, reduced motion honoured |
| raster tiles under a Web-Mercator map | partial | exists in ADR-101 |
| join diagnostics and fuzzy join | done in the unit and on the surface, tested | never gated; diagnostics with stable codes; `geo.fuzzyJoin` |
| loading and empty states, theme, RTL | done: `geo.loading` skeleton, no-data pill, light and dark, RTL mirror, tested, golden | the skeleton pulses (still under reduced motion); an empty join shows the muted map and a pill |
| accessibility (data table fallback, keyboard region navigation, live announcements) | done: table, keyboard, live text, per-region description on the box, tested | in every type: arrows, Enter, Escape, Home; `describe()` and the data table are published by the surface; the focus ring is drawn |
| PNG and SVG export | done: `map_to_svg`, `map_to_csv`, `map_export_png`, tested | the SVG is the final picture (regions or tile cells, bubbles, arcs, markers, legend swatches, title, breadcrumb, legend and count text with a text backend) with title and description; per-region data labels and the tooltip are not in the SVG; CSV is the data table with RFC 4180 quoting and formula guarding; PNG encodes the retained raster |
| options-object API (`geo`, `series`, `legend`, `tooltip`, `states`, `theme`, `responsive`) | partial: `geo`, `series.regions`, `series.flows`, `title`, `legend`, `tooltip`, `dataLabels`, `theme`, `animations`, `colors` | `map_spec_from_records` (ADR-117); `states`, `responsive` and `noData` of the cartesian options are not read by maps, the map has `geo.loading` and `geo.noData*` |
