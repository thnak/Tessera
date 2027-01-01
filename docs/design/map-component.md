# Map component (raster, v1)

Design note for [ADR-101](../../decisions/ADR-101-raster-map-component.md). Normative component contract:
[Map spec](../specs/components/Map.md). Code: `include/tessera/ui/map/`, `src/ui/map/` (library `tessera_map`),
frame `packages/tessera-ui/Map.tsx`. Original design: slippy-map conventions are public (Web Mercator, XYZ tiles);
no code or assets from a map library or provider are used, and the design references (ApexCharts, Astryx) for the
library only inform naming and anatomy.

## 1. Shape

```text
TileSource (url template, attribution) ──> TileFetcher (user code, any thread)
                                                  │ decoded RGBA8
MapViewport ─ visible_tiles ─> TileLoader ─ CompletionQueue ─> TileCache (LRU, bytes)
     ▲                              ▲                              │
MapView (input, tween, markers, a11y, dirty flag) ── compose_map ──┘──> MapImage ──> surface texture
```

`MapView` is host-agnostic: it takes plain coordinates and `MapKey`s and never sees a window, a swapchain or a
GPU type. The surface host (section 13) maps pointer, wheel and key events to it and uploads the image.

## 2. Web-Mercator tile math

World pixels at zoom `z` span `[0, tile_size * 2^z)` on both axes, x east, y south. Projection:
`x = (lng + 180) / 360 * S`, `y = (0.5 - ln(tan(pi/4 + lat/2)) / 2pi) * S` with `S = tile_size * 2^zoom`; the inverse
uses `atan(sinh(n))`. Zoom is a `double`, so fractional zoom is just a different `S`. Latitude clamps to
+-85.0511287798066 (the square world), longitude wraps to [-180, 180).

- **Tile level.** The drawn level is `round(zoom)` clamped to the source's range; tiles are scaled by
  `2^(zoom - level)`, between 0.71 and 1.41 for an in-range source, more when overzooming (up to two levels past the
  source maximum).
- **Visible set.** Column and row ranges come from the centre's world position; rows outside the world are
  skipped, columns past the antimeridian wrap in the id but keep their unwrapped screen position, so the world repeats
  horizontally. Tiles are ordered centre first (the loader's priority) and capped (512).
- **No seams.** Each tile's integer rectangle uses `round(origin + i * size)` for both its own edge and the next
  tile's, so neighbours share exact pixel edges at any fractional zoom.
- **Clamping.** `clamp()` repairs non-finite input, bounds zoom (the world must fill the view vertically, or the
  poles would show empty bands), wraps longitude and stops the view at the poles.
- **Anchored zoom.** `zoom_about(z, anchor)` records the geographic point under the anchor, changes zoom and pans so
  that point returns to the anchor. Wheel, pinch and animation all go through it.

## 3. Tile source seam

`TileSource`: `url_template` with `{z}`, `{x}`, `{y}`, optional `{s}` (subdomain by `(x + y) % count`, stable per
tile), zoom range, tile size (multiple of 8 in [64, 1024]) and **attribution (required, non-empty)**. `validate()`
returns the reason a source is unusable. `TileFetcher(request, cancel_token, done)` runs on the UI thread, must
return promptly and may call `done` once from any thread (inline included). The result is `Ok` with
`TilePixels` (RGBA8, exactly `tile_size^2`), `Failed` or `Cancelled`. A wrong-sized result counts as failed.

**What the app does.** Its fetcher issues the HTTP request through whatever stack it has (the networking service,
ADR-052, is the intended one), decodes the PNG or JPEG on a worker, and calls `done`. Tessera does not choose a
provider, hold a key or send a request. A provider's usage policy (rate limits, caching rules, credit text) is the
app's to honour; the engine only guarantees a bounded request rate (`max_in_flight`) and cancellation of tiles
that left the view.

**Offline test source.** `procedural_source()` / `procedural_fetcher()` generate tiles from the id: a smooth
world-space gradient (so zoom levels and neighbours line up visibly), a checker, a border and the `z/x/y` label in a
built-in 5x7 digit font. Options defer the work to a `ManualExecutor` (the network stand-in) and inject failures.
No file, network, clock or random number is used.

## 4. Tile cache

`TileCache` is an LRU over a byte budget (default 32 MiB = 128 tiles of 256 px). `get` touches recency, `peek`
does not. `put` evicts least-recently-used tiles until the new one fits and rejects a tile larger than the budget.
Memory is bounded under any scroll pattern (tested with 1000 inserts). Frame cost: one hash lookup per visible tile;
no allocation while composing besides the plan vector reused by the view.

## 5. Async loading

`TileLoader::request(wanted)` (most important first):

1. drain finished results; keep at most `max_wanted` (512) tiles;
2. cancel in-flight tiles that are no longer wanted (their token is cancelled, the fetcher may stop);
3. start fetches for wanted tiles that are neither cached, in flight nor failed, up to `max_in_flight` (6).

Results reach the UI thread only through the `CompletionQueue`: `done` pushes into a mutex-guarded inbox and posts a
drain task. The drain applies results (cache insert, failure bookkeeping), starts the next fetches and calls
`on_loaded` so the view schedules a redraw. A post dropped by a full queue loses nothing: the inbox is also drained
by the next `request()` or `poll()`. A result whose serial no longer matches (cancelled, replaced) is discarded.
The loader's destructor cancels everything and detaches the shared state, so late completions after teardown touch
nothing. A throwing fetcher is a failed tile.

**Failure policy.** Without a clock a failed tile stays failed until `retry_failed()`. With a clock it is retried
after `retry_delay_seconds` up to `max_attempts`; `next_retry_time()` tells the host which deadline to wake for
(the pacer), so there is no polling timer.

## 6. Rendering

`compose_map` fills the background, draws tiles far to near, then markers. A cached tile is blitted exactly (1:1)
or resampled bilinearly in 8.8 fixed point (texel centres aligned). A missing tile uses the nearest cached ancestor
up to four levels up (its quadrant, upscaled), else a flat placeholder. Everything is integer arithmetic except the
marker coverage (one `sqrt` of an exact integer), so the output is bit-identical across hosts that do not fuse
multiply-add differently; the golden is generated on x86-64 Linux. The stats (`drawn / fallback / missing`) let a
host or test see whether the picture is final.

## 7. Markers and overlays

`MarkerLayer`: up to 4096 markers with a stable `id`, position, label (spoken by assistive technology), colour and
radius. Markers are drawn as a ringed disc, the focused one with an extra ring; `hit_test` returns the topmost
marker whose disc plus a 4 px slop contains the pointer. A marker across the antimeridian draws on the near side.
Polylines, polygons and clustering are follow-ups; the layer is the place they attach.

## 8. Interaction

- **Pointer drag** pans after a 4 px threshold; a release without drag over a marker focuses and activates it.
- **Wheel** zooms by 0.25 level per notch about the pointer, tweened (160 ms ease-out cubic) and retargeted while
  running. **Pinch** (`pinch_begin`/`pinch_update(scale, focal)`) is cumulative and follows the fingers untweened.
- **Keyboard:** arrows pan 64 px, `+`/`-` zoom a whole level (about the centre), `Home` resets, `]`/`[` move focus
  through markers (bringing an off-screen one to the centre), `Enter` activates the focused marker. Each zoom, reset
  and marker move is announced through the live text.
- Pointer press stops a running tween, so a drag never fights an animation.

## 9. Dirty rendering and idle

`needs_redraw()` is set by a view change, marker change, focus change or a tile arriving, and cleared by `render`.
`animating()` is true only during a zoom tween. A settled map with all tiles loaded therefore has no redraw, no
animation, no pending fetch (`sync_tiles` compares the wanted list and does nothing when unchanged) and the host
presents nothing and schedules no timer (tested in `map_view`: idle sync leaves both queues empty). The only wake the
engine ever asks for is `next_retry_time()` after failures.

## 10. Reduced motion

`set_reduced_motion(true)` makes every zoom change apply its end state at once (wheel, keys) and, if a tween is
running, jumps it to the end. Pinch and drag are direct manipulation and are unaffected. Panning has no tween.

## 11. Accessibility

`MapView::accessibility()` returns role `application` with role description `map`, the label, a value text
("Zoom 5.0. Center 48.8566 N, 2.3522 E. 3 markers. Loading tiles.") and a live text (last keyboard announcement). The
TSX role token list has no `application` (closed list), so the surface box carries `group` until the token is added;
the host publishes the value and live text. Everything the pointer does has a keyboard equivalent; markers are reachable
by key with their labels. The attribution is visible text in the frame. Zoom buttons are named buttons.

## 12. Limits and follow-ups

North-up raster only; nearest-ancestor fallback only (no children fallback when zooming out); no inertia; no
polylines; no offline tile store. Follow-ups are listed in the ADR. Verification: `map_tile_math`, `map_viewport`,
`map_tile_cache`, `map_tile_loader`, `map_view`, `map_golden`, `library_map` (lowering, validation, codegen, sheet), `map_surface_host` and
`codegen_map_runtime` (the generated `Map` under `TestApp` with real input).

## 13. Surface host and offline land tiles

`MapSurfaceHost` (`map_surface_host.hpp`, library `tessera_map_host`) fills the `Map` frame's surface box:

```cpp
ui::map::MapView view(ui::map::land_source("Made with Natural Earth"),
                      ui::map::land_fetcher(std::move(rings)), completions, config);
ui::map::MapSurfaceHost host(device);
host.attach(app_root, "world-map", view);        // the Map component's `id`
app_host.add_tick_host(host);
app_host.add_node_paint_hook(host);
```

- The view takes the node's box size; `tick` advances the zoom tween, asks for tiles, renders when the view
  needs it, writes the texture and marks the node dirty. A settled map does none of this.
- Drag, wheel (a notch zooms 0.25 level, and the page does not scroll), arrows, `+`, `-`, `Home`, `[`, `]` and
  `Enter` come from bindings on the node. Pinch is not routed yet.
- The node gets `aria-label`, `aria-valuetext` and the live text.
- A node destroyed and rebuilt with the same id under `root` (route change) is re-bound; meanwhile the map is
  dormant. `detach(view)` or destroy the host before the tree and the view die.

**Real geography without a provider.** `land_fetcher` (`land_tiles.hpp`) rasterizes app-supplied
latitude/longitude rings (for example Natural Earth's public-domain land set) into tiles, even-odd, with
edges taking the short way across the antimeridian. Tessera bundles no geography. It runs on the UI thread
inside the fetch, which suits coarse world data; finer data belongs in a worker. There are no borders,
labels or roads: those need a tile provider.
