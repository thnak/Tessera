# ADR-117: Map chart family surface, records and sample pack

- Status: Implemented
- Date: 2026-12-09
- Area: components
- Issues: #1536
- Evidence: [chart_map_scene.cpp](../src/ui/chart/chart_map_scene.cpp) and [chart_map_raster_tests.cpp](../tests/unit/chart_map_raster_tests.cpp) implement the map chart family over ChartSurface.
- Related: [ADR-101](ADR-101-raster-map-component.md) (raster map foundation), [ADR-103](ADR-103-record-typed-component-props.md) (record-typed props), [chart-map-family.md](../docs/design/chart-map-family.md) (design)
- History: accepted (2026-12-09)

## Context

The geometry units of the map family (projections, registry and join, choropleth and bubble layout, tile maps and the
morph, arcs, drilldown state) existed without a scene, a raster, a surface or a TSX form. A developer could not draw a map.

## Decision

1. **A map is a `ChartSurface` kind.** `MapChartRaster` (own scene, own tween clocks) sits behind `ChartSurface::make_map`,
   like the polar rasters, so hosting, damage, accessibility and the wake rule are shared. The scene is built from a
   `MapSpec`, a `MapPack` and the drill state with no rasterizer.
2. **Packs are built in, referenced by id.** A `MapPack` holds the geometry registry, the tile layout registry and named
   places. `MapConfig::pack` defaults to an invented sample archipelago (`map_sample_pack`, original data, MIT) with a child
   geometry, hex and pixel tables and six harbours. No real-world boundary data is bundled: sourcing and licensing real packs is
   a separate decision.
3. **TSX uses the existing `Chart` component.** New record members, not a new component: `type` values `choropleth`,
   `bubbleMap`, `arcs`, `routes`; `series[].regions` and `flows`; `options.geo`. The map type is `bubbleMap` because
   `bubble` is the cartesian bubble chart. `map_spec_from_records` is a sibling of `chart_spec_from_records`, not an extension:
   a `ChartSpec` cannot hold a geometry id or flows.
4. **Layout is an option of the spec, morph is the layout change.** `geo.layout` boundary, hex or pixel; a change tweens each
   outline into its cell (the existing `map_morph_ring`). A geometry without a table (a drilled child) stays a boundary map.
5. **Drilldown is a transition of two scenes.** The old scene zooms until the opened region fills the plot while it fades, the
   new scene grows out of the region; up is the reverse. Time is explicit (`advance(dt)`), reduced motion jumps.
6. **Flow beads are the one perpetual animation** and run only with animations enabled and no reduced motion; everything else
   ends, so a static map idles with zero wakes.
7. **No clip in the path seam**, so a zoomed or transitioning picture is masked by painting the margins with the theme
   background. Accepted trade-off: on a transparent surface the margins turn opaque while the camera is away from rest.
8. **`geo` rows are counted in the coverage matrix** (`tools/chart-api-coverage.csv`, group `geo`) although they are not
   reference options, so the TSX side of the family is tracked beside the rest.

## Open design questions (owner)

- Where real boundary packs come from (a public-domain source with an attribution file per pack) and how large a pack may be
  in the binary; the registry already refuses a pack without provenance.
- Whether the surface host should route wheel and drag to `zoom_by` and `pan_by` for every map by default (the raster API is in).
- Whether the transparent-surface masking above should become a real clip in the path seam.

## Consequences

Maps are first-class chart surfaces with animation, accessibility text and goldens. The sample pack is for tests, the gallery
and examples only. `link.group`, clustering, annotations, pattern fills, export and story mode remain open in the tracker.
