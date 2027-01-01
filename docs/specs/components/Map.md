# Map

A raster tile map the developer's C++ drives: frame, attribution line and zoom buttons in TSX; tiles, view and markers in the `tessera_map` engine. Design: [map-component](../../design/map-component.md), decision: [ADR-101](../../../decisions/ADR-101-raster-map-component.md).

```text
component: Map
family: Data display
tier: 3
status: implemented-pending-verification
implementation: complete engine (include/tessera/ui/map, src/ui/map); frame packages/tessera-ui/Map.tsx, map.css
verified_by: [map_tile_math, map_viewport, map_tile_cache, map_tile_loader, map_view, map_golden, library_map]
```

## 1. Contract at a glance

| Aspect | Contract | Rules |
|---|---|---|
| Props | `label`, `id`, `attribution`, `zoomInLabel`, `zoomOutLabel`, `onZoomIn`, `onZoomOut` | section 3 |
| Behavior | Surface box filled by a C++ `MapView`; zoom buttons; credit line | FR1 to FR6 |
| Accessibility | Named focusable group, value and live text from the engine | AR1 to AR5 |
| Theming | Theme tokens only; parts in section 6 | section 6 |
| Compatibility | Tile source and fetcher are the app's; no bundled data | AV1 |

## 2. Intent and ownership

- **Owns:** frame, credit line, zoom buttons, the `MapView` engine (math, cache, loader, compositor, input model).
- **Does not own:** tile data, the HTTP stack, provider keys or terms (the app's fetcher), markers as props (C++), rotation, vector tiles.

## 3. Public concepts

| Concept | Closed values or type | Default | Meaning | Invalid value |
|---|---|---|---|---|
| `label` | string | required | Accessible name | n/a |
| `id` | string | required | Surface box id the `MapView` surface attaches to; unique, non-empty | not attachable |
| `attribution` | string | required | Credit line; must equal `TileSource::attribution` | an empty source attribution fails `validate()` |
| `zoomInLabel`, `zoomOutLabel` | string | "Zoom in", "Zoom out" | Button names | n/a |
| `onZoomIn`, `onZoomOut` | callback | none | Forward to `MapView::key(MapKey::ZoomIn / ZoomOut)` | n/a |

Engine surface (C++, not props): `TileSource`, `TileFetcher`, `MapView::Config` (viewport, cache bytes, loader limits, reduced motion), markers, `set_view`, `fit_bounds`.

## 4. Behavior rules

| Id | Rule | Reason |
|---|---|---|
| FR1 | The engine MUST draw tiles at `round(zoom)` clamped to the source range, scaled for fractional zoom, with no seams between tiles. | Continuous zoom. |
| FR2 | Tile loading MUST NOT block the UI thread, MUST bound in-flight requests, MUST cancel tiles that left the view and MUST deliver results through the completion queue. | ADR-021. |
| FR3 | The tile cache MUST stay within its byte budget; a missing tile MUST fall back to a cached ancestor before a placeholder. | Bounded memory, no holes. |
| FR4 | A settled map (view still, tiles loaded, no tween) MUST need no redraw, no timer and no present. | ADR-018. |
| FR5 | With reduced motion every zoom change MUST apply its end state at once. | Motion preference. |
| FR6 | The credit line MUST be shown; a `TileSource` without attribution MUST be refused by `validate()`. | Provider terms. |
| AV1 | The library MUST NOT bundle tiles or map data and MUST NOT make a network request. | Licences, privacy. |

## 5. Accessibility rules

| Id | Rule | Criterion |
|---|---|---|
| AR1 | The surface box is one Tab stop named `label`; the engine reports role `application` ("map"), the TSX frame uses `group` until the token exists. | 4.1.2 |
| AR2 | Value text states zoom, centre, marker count and loading. | 1.3.1 |
| AR3 | Arrows pan, `+` and `-` zoom, `Home` resets, `]` and `[` move through markers, `Enter` activates. | 2.1.1 |
| AR4 | Zoom, reset and marker moves are announced as live text; each marker has a spoken label. | 4.1.3 |
| AR5 | Drag and wheel have keyboard equivalents; no gesture is required. | 2.5.1 |

## 6. Anatomy, parts and theming

| Part | Mapping | Notes |
|---|---|---|
| `tmap` | target | Frame, 360 by 240, clips |
| `tmap-surface` | target | The painted box; focus ring inset |
| `tmap-controls`, `tmap-zoom` | target | Zoom buttons, top right |
| `tmap-attribution` | target | Credit line, bottom right |

- **Attributes:** `role="group"`, `aria-label`, surface `tabIndex=0`; buttons `role="button"` with names.
- **Tokens read:** `--surface-sunken`, `--surface-raised`, `--surface-hover`, `--surface-pressed`, `--border`, `--border-strong`, `--on-surface`, `--on-surface-muted`, `--focus-ring`, space, radius and font tokens.

## 7. Relationships

Same surface-box pattern as [Chart](../../design/chart-options-api.md). Fetchers belong with the networking service ([ADR-052](../../../decisions/ADR-052-networking-platform-stacks.md)).

## 8. Verification map

| Rule | Test | States | Failure signal |
|---|---|---|---|
| FR1 | `map_tile_math`, `map_viewport`, `map_golden` | integer and fractional zoom | seams, wrong tiles, golden diff |
| FR2 | `map_tile_loader` | in flight, cancel, stale, dropped post, teardown | blocked, leaked or applied stale tile |
| FR3 | `map_tile_cache`, `map_golden` | churn, fallback panel | cache over budget, placeholder with ancestor present |
| FR4, FR5 | `map_view` | idle, tween, reduced motion | redraw or fetch while idle |
| FR6, AV1 | `map_tile_math` (validate) | empty attribution | accepted source |
| AR1 to AR5 | `map_view`, `library_map` | keys, live text, lowering | wrong text, class without rule |
| Hosted behavior | `map_surface_host`, `codegen_map_runtime`; the gallery Marks page still shows the frame over a placeholder | drag, wheel, keys, idle, rebuilt node | a blank box, redraw while idle |

## 9. Current state

Engine, frame and surface host (`MapSurfaceHost`, [design section 13](../../design/map-component.md)) are tested offline on gcc (Linux), with offline land tiles for real geography. Not yet done: pinch routing, `application` role token, polylines.

## 10. Decisions and open questions

- **DEC1:** Raster first; vector tiles later ([ADR-101](../../../decisions/ADR-101-raster-map-component.md)).
- **DEC2:** Markers and source are C++ because props are scalar.
- **Open:** one-slot marker children once the subset can carry typed child records.
