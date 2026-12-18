# ADR-101: A raster Map component over a tile-source seam, with no bundled tiles and no network in the engine

- Status: Implemented
- Date: 2026-12-08
- Area: media
- Issues: none
- Evidence: [map_raster.cpp](../src/ui/map/map_raster.cpp) and [chart_map_raster_tests.cpp](../tests/unit/chart_map_raster_tests.cpp) implement the raster Map component and tile-source seam.
- Related: [map component design](../docs/design/map-component.md), [Map spec](../docs/specs/components/Map.md),
  [ADR-018](ADR-018-dirty-rendering-and-frame-pacing.md) (dirty rendering), [ADR-021](ADR-021-async-runtime.md) (async runtime),
  [ADR-040](ADR-040-generated-base-and-developer-class.md) (generated base and developer class),
  [ADR-012](ADR-012-static-linking.md) (static linking), [ADR-064](ADR-064-astryx-style-component-system.md) (component system),
  [chart options API](../docs/design/chart-options-api.md) (the surface-box pattern), [ADR-052](ADR-052-networking-platform-stacks.md) (networking; the app's fetcher belongs there), [dependencies](../docs/specs/dependencies.md) (no new dependency)
- History: **Accepted** (owner decision 2026-12-08: raster map first, vector tiles and 3D later)

## Context

The component library has charts but no map. A map is the next large Instrument component, and it differs from
every other one in three ways: its content is a stream of external images (tiles) the app does not own, its
view is continuous (fractional zoom, drag, pinch), and its data (tiles, place names) carries licences that
usually require a credit line. Three questions need a decision before code: what is drawn, where tiles come
from, and how the work stays off the UI thread.

## Decision

1. **Raster XYZ tiles in Web Mercator, north up, v1.** The engine draws square image tiles addressed by
   (z, x, y), at fractional zoom, with a software compositor into an RGBA8 image. No rotation, pitch, vector
   tiles or labels in v1; those are a later ADR (vector tiles) and the 3D viewer ADR.
2. **A seam, not a provider.** `TileSource` (URL template, subdomains, zoom range, tile size, **required
   attribution**) describes where tiles live. A user-supplied `TileFetcher` turns a request into decoded RGBA8
   pixels; it may complete on any thread. Tessera ships **no tiles, no map data, no API key and no HTTP call** in the
   engine. The only built-in source is the offline **procedural** one used by tests, goldens and demos.
3. **Async through the framework primitives.** The loader never blocks: fetches start through the fetcher,
   results are posted to the runtime `CompletionQueue`, cancellation uses `CancellationSource`, in-flight work is
   bounded, and a dropped post is recovered by the next request. No threads of its own.
4. **Bounded memory.** A byte-budgeted LRU tile cache (default 32 MiB) and a hard cap on wanted tiles; coarser
   tiles stand in while detail loads (parent fallback), so panning never shows a hole once anything was loaded.
5. **The component is a frame plus a surface box.** Like `Chart`, `Map.tsx` is the frame (surface box,
   zoom buttons, attribution line) and the developer-owned class (ADR-040) attaches a C++ `MapView` to the box by
   id. Markers, the view and the source are C++ state because the subset has no array or record props.
6. **Idle is free.** A settled map schedules nothing: `needs_redraw()` is false until the view, a marker or a
   tile changes, and animation exists only while a zoom tween runs (never under reduced motion).

## Consequences

- No licence or privacy exposure from the library itself: no bundled imagery, no telemetry, no network code to
  audit. The app chooses the provider and owns its terms, rate limits and keys; the API forces the credit line to be
  supplied and the TSX frame shows it.
- Tests and goldens are deterministic and offline: procedural tiles, a manual executor as the "network", a
  bit-exact CPU golden.
- The engine has no GPU dependency; the host uploads `MapImage` to a texture the way chart surfaces do. A direct
  GPU path (tiles as textures, no CPU composition) is possible later behind the same `MapView` without an API change.
- TSX cannot express markers or tile sources, and has no `application` role token; the cost is a small amount
  of developer C++ for any real map, the same cost as `Chart`.

## Alternatives

- **Bundle a free tile set.** Rejected: map data licences (ODbL attribution, tile-usage policies) and size.
- **Ship an HTTP tile client.** Rejected for v1: it pulls a TLS/HTTP dependency into every app and makes tests
  network-bound; the existing net service (ADR-052) is the natural place for an app's fetcher.
- **Vector tiles first.** Larger (style spec, label placement, glyphs); raster gives a useful map sooner and the
  seam, cache and viewport carry over.
- **Draw tiles as scene nodes.** Rejected: hundreds of nodes per pan; one surface texture matches the chart design
  and the dirty-rendering rules.

## Follow-up

Surface host (texture upload, input mapping, a11y publication) in a `tessera_map_host` target; sample gallery page
with the procedural source; polylines and polygons in the overlay layer; fit-to-markers helper in the component;
the `application` role token; vector tiles ADR.
