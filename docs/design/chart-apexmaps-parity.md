# ApexMaps parity (map chart family)

Design reference only (nothing copied): the public ApexMaps feature list at apexcharts.com/apexmaps. Tessera builds its own
versions, including the ones ApexMaps sells as Premium. Status words follow
[`chart-apexcharts-parity.md`](chart-apexcharts-parity.md): nothing is "done" without a test. Foundation:
the raster map ([`map-component.md`](map-component.md), [ADR-101](../../decisions/ADR-101-raster-map-component.md)).
Every row is planned unless stated. The pure geometry units are in and tested; design and the list of what remains:
[`chart-map-family.md`](chart-map-family.md) (#1536). No "Apex" in identifiers.

| Feature | Status | Notes |
|---|---|---|
| choropleth (region fill by value, join by key, sequential and range scales, legend, tooltip, keyboard) | partial: layout unit | needs a geometry pack seam (regions keyed by ISO-3 / abbr / ISO-3166-2) and a projection set; Web-Mercator exists in the raster map |
| bubble map (area-proportional, sqrt scale) and marker series | partial: layout unit | markers exist in the raster map; bubble sizing reuses the chart bubble layout |
| projections (Mercator, equal-area, conic, orthographic globe with rotation) | partial: math unit, tested | pure math unit with tests per projection; globe rotation needs a camera API |
| geometry registry (world, countries, US states, EU, JP prefectures, BR, DE, ...) | partial: registry only, no packs | build-time packs (simplified boundaries), provenance and attribution, no runtime download of geometry we do not draw |
| **hex tile maps (tilegrams)**: `layout: hex`, custom layout tables, morph between boundary and hex | partial: layout, registry, morph; no shipped tables | layout is a property of the geometry, keyed like the boundary pack so data and join keys serve both; seven shipped layouts in the reference (US 51, JP 47, EU 37, BR 27, DE 16, ...); ours: our own cell tables, `register_layout`, morph tween on the chart tween loop |
| pixel maps | partial: square cells | same cell-table machinery as hex |
| **arcs and routes**: great-circle arcs, straight option, antimeridian cutting, endpoints, line routes through vertices, flow beads (animated) | partial: geometry unit; no draw or animation loop | geodesic resampling in a pure unit; antimeridian split; endpoints by [lon,lat] or region key; flow animation on the chart tween loop with reduced motion and idle zero-wake |
| **drilldown scoped to the click**, breadcrumb | partial: state, breadcrumb keys, zoom easing | click a region to load a child geometry scoped to it; breadcrumb with keyboard; zoom tween; matches the matrix-types treemap drill pattern |
| point clustering and hexbin density | planned | grid or hex binning with counts, cluster expand on click |
| linked selection across maps and charts (`link.group`) | planned | shared selection state, same seam as synced charts |
| annotations (editorial labels, callouts) | planned | reuses chart annotations |
| pattern and image fills | planned | reuses chart patterns and the retained-image seam |
| camera: zoom, pan, pinch, box selection, `view` API and view-change event | planned | raster map has pan and zoom |
| story mode and time playback, map-to-chart morphing | planned | later; animation required, reduced motion honoured |
| raster tiles under a Web-Mercator map | partial | exists in ADR-101 |
| join diagnostics and fuzzy join | partial: done in the unit, tested | never gated; diagnostics with stable codes |
| accessibility (data table fallback, keyboard region navigation, live announcements) | partial: table and keyboard model; no announcements | in every plan; required for each type above |
| PNG and SVG export | planned | reuse the chart export module |
| options-object API (`geo`, `series`, `legend`, `tooltip`, `states`, `theme`, `responsive`) | planned | same record-typed props approach as the chart options (ADR-103) |
