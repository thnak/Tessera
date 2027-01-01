# Sparkline and Line chart v1

**Status:** implemented (issue #184 follow-up; the chart-track step after the drawing model decided in
[`chart-node-v1.md`](chart-node-v1.md) section 11). **Scope:** the two path-drawn chart components
that sit on [`ChartSeriesRing`](chart-series-v1.md): decimation, the retained raster cache, how a
chart reaches a texture, and the memory and allocation budgets. Axes, grid, legend, crosshair, Area,
Bar and Pie/Donut are later steps of the same track.

This document is normative for decimation, the cache's invalidation and equivalence rules, and the
budgets. The pixels themselves (antialiasing, joins) are the path seam's, not specified here.

## 1. Where it fits

```text
ChartSeriesRing --decimate--> DecimatedPoint[] --build_polyline--> PathShape
   --PathRasterizer--> RGBA8 raster (retained) --write_region--> rhi::Texture --quads--> screen
```

The retained box chart node of [`chart-node-v1.md`](chart-node-v1.md) stays the damage and equivalence
model for dashboards drawn from boxes. These two components follow its section 11 consequences:
decimate before emission (consequence 2) and raster once, not per frame (consequence 3). They are
in `include/tessera/ui/chart/` (`chart_decimate.hpp`, `chart_raster.hpp`, `line_chart.hpp`,
`sparkline.hpp`, `chart_raster_upload.hpp`) with sources in `src/ui/chart/` (library
`tessera_chart`, which needs only `tessera_path`).

They are C++ components (a raster plus the quads to draw it), not a TSX element: the
`packages/tessera-ui` wrappers and their style hooks are separate work (section 8).

## 2. Decimation (closes chart-series-v1 section 8, question 1)

The ring stores raw samples at any rate; the chart reduces them **before** it builds a path.

- The x axis is split into **pixel columns**: `column(t) = floor((t - origin) * pixels_per_second)`,
  absolute from the chart's origin (`ChartColumnMap`).
- Per column the lowest and the highest finite value survive, emitted in time order; a column with
  one sample emits one point, a column with none emits none, a column with two samples emits both.
  Ties keep the earliest sample. Non-finite values are skipped.
- The output is therefore **at most two points per pixel column**, the bound of chart-node-v1
  section 11. A 10,000-point series over 400 columns hands the rasterizer at most 800 points.
- Spikes survive (the global minimum and maximum are always emitted); the newest sample is *not*
  forced into the output, so the line may end at the extreme of the newest column rather than at the
  newest value. That keeps decimation a function of one column and nothing else.
- A column's points depend only on the samples inside that column. Appending a sample can change the
  newest column and no older one; this is what makes a band update exact (section 3).
- `sample_range_for_columns` finds the samples for a column range by binary search over the ring
  and widens the range by the whole neighbouring column on each side, so the segments entering and
  leaving the range are the ones a full draw has.

Decimation is allocation-free and `noexcept`; the caller supplies the output (`decimated_capacity`).

## 3. Line chart: the column-ring raster cache

`LineChartRaster` keeps an RGBA8 image `width x height` of the visible window and updates it from
the ring with `update(ring)`.

- The window shows absolute columns `[left, left + width)`, where `left = max(0, newest_column -
  width + 1)`: it fills left to right, then follows the newest sample.
- Column `c` lives in physical column `c mod width`. **Scrolling moves no pixels**: the newest columns
  overwrite the oldest. The owner draws two quads (`make_chart_raster_quads`, split at `wrap()`).
- `update` re-rasterizes only the columns an append changed: from the previous newest column minus
  the stroke reach (half the width, widened by the miter limit for miter joins, plus two pixels) up
  to the new newest column. The report (`ChartRasterUpdate`) lists up to two physical column bands
  (two when the band crosses the wrap), and `upload_chart_raster` writes exactly those with
  `Texture::write_region`.
- Bands are rasterized in chunks of at most 64 columns into a scratch image that carries 4 columns of
  margin per side; only the inner columns are copied. A rasterizer's antialiasing differs on the
  first and last column of its target, so a kept column must never be one. With the margin a band is
  **byte-identical** to the same columns of a full draw.
- **Equivalence rule:** after any sequence of appends, the incrementally updated raster equals a
  raster drawn from scratch from the same ring. Tested with a fake rasterizer everywhere and with
  ThorVG on every sampled append across fill, scroll and wrap.
- A full redraw (every column) happens only on: the first draw, `invalidate()`, a changed y domain
  (`set_value_range`), an emptied or restarted ring (`newest` older than drawn, or the ring's oldest
  sample newer than the last drawn newest), a window jump of a full width or more, a rasterizer
  failure (`ChartRasterUpdate::failed`, retried by the next update), and **truncation**: the ring
  dropped samples that are still visible (its oldest sample's column is inside the window and its
  oldest timestamp changed). Truncation is a configuration error, not a mode: size the ring for
  `width / pixels_per_second` seconds of samples. It is counted in `Stats::truncation_rasters`.
- The y domain is **pinned** (`value_min < value_max`, values outside clamp to the edges). An
  auto-fit y domain would move every vertex when an extreme leaves the window, so it cannot be
  incremental; use the Sparkline or pin a range.
- An unchanged ring (same oldest and newest timestamp) costs two comparisons and no raster.

## 4. Sparkline

`SparklineRaster` draws a whole ring in a small plot: x domain `[oldest, newest]` stretched across
the padded width (decimated per pixel column of that stretch), y domain auto-fit with padding, a
round-joined stroke and an optional filled dot (four cubic quarter arcs, the arc model of
chart-node-v1 section 11) on the newest sample. One sample draws the dot alone, centred. A flat
series is drawn at the middle of the plot.

Because the y domain is auto-fit, a change redraws fully; an unchanged ring (size, oldest and newest
timestamp) does nothing. A sparkline plot is small (at most `2 * width` points) so the full redraw
is the cheap choice; chart-node-v1 measures 0.69 ms for 100 points.

## 5. Texture and draw

The raster is straight-alpha RGBA8 for a UNORM texture (the path texture cache's golden rule). The
owner creates a `width x height` RGBA8 texture, calls `upload_chart_raster` with each update, and
draws `quads()` with `push_texture`: one quad until the window scrolls, two after. The Sparkline is a
single quad and a full upload on change. Device loss handling is the owner's: `invalidate()` then
upload the whole image.

## 6. Budgets

| Budget | Value | Where enforced |
| --- | --- | --- |
| Raster size | at most 8192 x 4096 px and 16 MiB of RGBA8 | constructors throw `std::invalid_argument` |
| Line chart heap | `budget_bytes(config)`: pixels + one 72-column scratch + decimation buffer + path | `chart_line` test pins it to the constructor's allocation |
| Sparkline heap | its pixels + decimation buffer + path | `chart_line` test |
| Steady-state allocation in chart code | **zero** after construction (append, update, decimate, polyline build, quads) | `chart_line` allocation test, replaced global `operator new` |
| Points per rasterizer call | at most `2 * (columns + 2)` | decimation bound |

A 1920 x 400 streaming line chart costs about 3.2 MiB (the pixels dominate). The allocation test
uses a no-op rasterizer, so it measures this code only. **The path seam's rasterizer allocates per
call** (ThorVG builds a canvas); that cost is the seam's budget, bounded here by making each call
cover at most 72 columns and the cached texture a fixed size, and it is not asserted.

## 7. Verification

- `chart_line` (unit): decimation bound, extremes, ordering, sparse columns and non-finite values;
  quads; validation and budgets; incremental equals full across fill, scroll and wrap; band width
  (one appended sample redraws a handful of columns); invalidation, y-domain change and truncation;
  sparkline behaviour; `write_region` plumbing on the null device; the allocation proofs.
- `chart_line_golden` (ThorVG; skips cleanly without it): ThorVG incremental equals full on every
  sampled append, two runs byte-identical, bit-exact goldens `panel_fill` and `panel_scrolled` in
  `tests/golden/baseline/chart_line/` (generated on the lavapipe/CPU reference host), and with
  Vulkan (lavapipe in CI) a texture updated only through bands drawn as two quads matches the CPU
  composite within 3 levels.

## 9. Chart surface (issue #1082)

`ChartSurface` (`chart_surface.hpp`) is the unit a Sparkline or Line component paints: the
RGBA8 texture, a `SparklineRaster` or `LineChartRaster` over it, and the `ChartSeriesRing` the
developer's C++ appends to. Design choices:

- **Not a scene node.** Same reasoning as chart-node-v1 section 1: `node.hpp` is at its size
  baseline and a new `PaintKind` would touch paint, damage and hit testing. The surface is a plain
  object an owner places; the owner draws `quads()` with `push_texture` and hangs
  `accessibility()` on the node it paints inside. Scene wiring is a follow-up (below).
- **Ring handle.** `series()` is the ADR-040 `bind::` handle: developer C++ appends, the surface
  only reads. The surface owns the ring so its lifetime matches the texture's.
- **Uploads.** `update()` runs the raster and `write_region`s only the bands it rewrote, never
  throws, and reports `ChartSurfaceUpdate` (bands, bytes, full). A rasterizer refusal or an upload
  exception reports `failed` and invalidates, so the next call redraws and re-uploads everything.
- **Device loss.** `recreate_texture(device)` makes a fresh texture and invalidates, so the next
  `update()` is a full upload; `invalidate()` does the same without a new texture. A device that
  refuses the texture leaves none and `update()` reports `failed`.
- **Accessibility.** `accessibility()` returns role `img`, the owner's label and a value text
  (`latest 0.75, range 0.25 to 0.75, 2 samples`, or `no data`); it allocates, so it feeds the
  accessibility tree, not the frame.

### Scene hookup (issue #1086)

`chart_surface_scene.hpp` (header-only, no new library edge) is the owner-side glue:

- **Paint.** `paint_chart_surface(surface, box, sink, opacity)` stretches `quads()` over the node's
  absolute box and emits one `PaintSink::draw_texture(TextureDraw)` per quad. `draw_texture` is a
  new optional sink hook (default no-op): `Batched2DSink` maps it to `push_texture`,
  `ClippedPaintSink` replays it per damage region, the wrapper sinks forward it, and the paint
  cache recorder forwards it without recording (the texture is caller-owned and changes under a
  cache). No `PaintKind` was added, so `node.hpp`, damage and hit testing are untouched; the owner
  that holds the surface calls it from its own paint step.
- **Accessibility.** `ChartAccessibilityBinding::sync(node, surface)` sets `role="img"`, `aria-label`
  and the generated value text as `aria-description` (the builder exposes no value for an image),
  so the existing tree builder emits the chart with no change. Node metadata is borrowed, so the
  binding owns the strings the pairs point at and must outlive the node's use of them. Re-syncing
  replaces the pairs.
- **Device loss.** `restore_chart_surfaces(device, surfaces)` runs after `Device::recover()` (or on a
  replacement device); it does nothing while the device is not `Ready`, else recreates every
  surface's texture so the next `update()` is a full upload.

Verified by `chart_surface_scene` (draw_texture quads, box stretch, damage clipping, tree role /
name / description, device-loss restore) and, on Vulkan, `chart_line_golden` (a surface painted
through `Batched2DSink` equals the CPU line region of the bit-exact `panel_scrolled` composite
within 3 levels).

### Frame-loop host (issue #1097)

`ChartSurfaceHost` (`chart_surface_host.hpp`, library `tessera_chart_host`) is what the frame loop
drives so an app calls none of the above by hand. Register with `attach(node, surface)` or
`attach_by_id(root, id, surface)` (the node a TSX `id` names), then per frame:

- **`tick(dt, device)`, before `FramePipeline::finish_frame`.** Runs `update()` on every attached
  surface (idle ones upload nothing) and marks the node paint+render dirty when it changed or
  failed, so damage and the wake logic see the chart box like any other change. Accessibility is
  re-synced only for surfaces that changed and at most once per `a11y_interval_seconds` (default
  0.5 s; a sync allocates and re-announces). If a recovery is pending and a Ready `device` is passed,
  every texture is recreated and the same tick re-uploads it; a device that is not Ready recreates
  none and the latch stays set, so it retries next tick.
- **`paint(sink, plan)`, after `paint_frame` painted (overlay route).** Draws each rendered, visible
  node's quads into its world box through `paint_chart_surface`; a partial plan goes through a
  `ClippedPaintSink`. No `PaintKind` exists, so this is an overlay: the chart draws above the
  scene's own content for that frame, and a later sibling or overlay that covers the chart box is
  painted under it.
- **In-pass route (issue #1112).** `set_in_pass_paint(true)` plus
  `FramePipeline::set_node_paint_hook(&host)` (or `PaintContext::node_hook` for a direct
  `paint_scene`) makes the host a `paint::NodePaintHook`. The pass calls it in the node's own paint
  slot (after background and borders, inside the overflow clip, before the children;
  `paint_node_payloads`), so z-order, later siblings and overlays treat the chart like any content,
  and `paint()` then draws nothing so a chart is never drawn twice. The hook shape needs no ADR:
  it is one additive, nullable `PaintContext` pointer, it adds no `PaintKind` and no scene field,
  and it is reversible. Cache rules: the hook runs only when the node is painted, and what it emits
  is recorded. `PaintCache::Recorder::draw_texture` now records a `DrawTexture` op holding the
  borrowed texture pointer and quad geometry (the texels are sampled at draw time), so a per-node
  hit, a subtree draw list and a retained layer all replay the chart in place. The invariant that
  makes this safe is the host's: `tick()` marks the node paint-dirty whenever the surface changed
  (new column bands move the quads) and after a device-loss restore (the texture was replaced),
  and `detach`/`set_in_pass_paint` mark it too, so no record outlives the pointer or geometry it
  holds. A `PaintView` paint bypasses the cache entirely, as for every node.
- **`notify_recovery(update)`** latches on `DeviceRecoveryUpdate::recovered` or
  `full_frame_required`.

**Node lifetime (route change).** A chart attached with `attach_by_id` survives its node being
destroyed: the host checks its node pointers when `scene_identity_epoch()` moved, never reads a
stale one, re-binds to a new node with the same element id under `root` (which must outlive the
host) and republishes accessibility. Without such a node the chart is dormant: not updated,
painted or animating. A chart attached with `attach(node, surface)` has no root, so `detach(node)`
before that node is destroyed. Calling `attach_by_id` again after a re-bind returns true and adds
no second entry. A **theme change** keeps the chart (the node repaints it), but the raster's colours
come from its config or spec: the app re-applies them (`set_spec`, or a new surface).

**Resize.** By default the raster is stretched over the node's box. With
`ChartHostConfig::follow_box_size`, `tick(dt, device)` calls `ChartSurface::resize` when the box
(rounded to pixels) differs: sparkline, line, area, pie and options charts re-rasterize from their
rings or spec without replaying the reveal, a wider line chart showing more history. Polar, map and
Sankey surfaces keep their raster. A size the raster refuses is not retried. The paint routes record
a mismatch so that `animating()` asks for the frame that applies it.

The host borrows surfaces. Appends from
developer C++ do not wake a sleeping loop by themselves; use the update scheduler as for any state.
Verified by `chart_surface_host` (idle tick, damage, throttle, clip, detach, id lookup, restore with
retry) and, on Vulkan (lavapipe), `chart_line_golden` (the stream driven and painted through the host
equals the CPU line of `panel_scrolled` within 3 levels). The in-pass route is verified by
`chart_surface_host_inpass` (order against a later sibling, warm per-node and subtree replay, dirty
re-record, restore) and `chart_area_golden` (a covering sibling paints over a hosted chart on
lavapipe).

### Multi-series (issue #1117)

`LineChartConfig::extra_series` (one `LineSeriesStyle` stroke and optional fill per series after the
first) makes one raster carry several series. They share the value domain, the time scale, the
column ring, the decimation buffer and the texture, so bands, uploads and the accessibility text
describe one chart. `ChartSurface` then owns one `ChartSeriesRing` per series (`series(i)`,
`series_count()`); `LineChartRaster::update` takes a span of rings, one per series. Each chunk is
rasterized once per series, in series order, over the same scratch image (a later series paints
over an earlier one; a rasterize call takes a contiguous shape list and a gathered list would copy
and allocate). Change detection is per series: the raster tracks each series' newest/oldest
timestamps, rewrites from the earliest column any changed series reaches, and redraws everything
when a series appears, empties or rewinds. The y inset and the stroke reach use the widest stroke.
The heap budget grows by one path per extra series. A single-series config behaves exactly as
before (`area_scrolled` is unchanged). `accessibility()` reads `series 1: latest ..., range ...;
series 2: ...` when there is more than one. Verified by `chart_surface` (two-series upload and
incremental == fresh on the column rasterizer) and `chart_area_golden` (ThorVG incremental ==
fresh over 900 steps, `multi_scrolled` golden, two runs byte-identical).

### Pie and Donut (issue #1076)

`PieChartRaster` fills the slices of [`chart_pie.hpp`](../../include/tessera/ui/chart/chart_pie.hpp) into a retained
RGBA8 image through the path seam: `PieChartConfig` gives the raster size, the `inner_ratio` (0 is a
pie, above 0 a donut), the gap, start angle and direction, a background, and one colour and optional
name per slice (the slice count is `colors.size()`). The circle is centred and inset one pixel from the
smaller side. There is no column ring: a pie is a function of its values, so `update(values)` redraws
the whole image (one rasterize call per non-empty slice) when a cleaned value changed, after
`invalidate()` and on the first call, and otherwise reports nothing. Negative, NaN and infinite values
count as zero (compared after cleaning, so a NaN does not redraw every call); a zero-sweep slice
draws nothing. `slice_at(point)` is the geometry's hit test on the last drawn values.

`ChartSurface::make_pie(device, rasterizer, config, label)` hosts it: a slice is a series, so the surface
has one `ChartSeriesRing` per slice and a slice's value is the newest sample of its ring, set with
`set_value(i, v)` (an internal clock supplies the strictly increasing timestamps). Texture,
`ChartSurfaceHost` attach, in-pass paint, device-loss restore and band uploads (always one full-width band)
are the line chart's. `accessibility()` reads `EU: 30 (20%); US: 70 (47%); slice 3: 50 (33%)`, or
`no data` while the values sum to zero. TSX: `PieChart` and `DonutChart`
([`chart-components-v1.md`](chart-components-v1.md) section 5). Verified by `chart_pie_surface` (redraw
only on change, hit test, uploads, accessibility text, failure retry, validation) and
`chart_pie_golden` (ThorVG: exact slice colours at mid-angles, empty hole and corners, two runs
byte-identical, `pie_donut` golden).

### Area chart (issue #1110)

`LineChartConfig::fill` (optional `Rgba8`) turns the line raster into an area raster: each chunk
rasterizes the closed polygon between the decimated polyline and the plot's bottom edge (`build_area_polygon`)
as a fill shape under the stroke shape, in one rasterizer call. The polygon's vertical edges sit at
the first and last decimated point, which are `reach` columns beyond the kept columns of a chunk, so
a band stays byte-identical to the same columns of a full draw (`chart_line`, and ThorVG in
`chart_area_golden`). The column ring, band uploads and quads are the line chart's.
`ChartSurface::make_area` is `make_line` with a default fill of the stroke colour at 25% alpha. The heap
budget grows by one path (`points + 3` segments) when a fill is set. One sample encloses no area, so
the fill is empty until the second decimated point.

Verified by `chart_surface` (null device, column rasterizer): narrow band after one append, no
upload when idle, invalidate, device-loss recreation, failure retry, accessibility text and
construction validation.

### Hosted streaming dashboard (issues #1111, #1117)

`samples/stream_dashboard/hosted_dashboard.*` (`HostedStreamDashboard`) is the streaming dashboard
rebuilt on this section: each of the four panels is one two-series `ChartSurface` (multi-series,
above) hosted in its card node through `ChartSurfaceHost` in the in-pass route and painted by
`paint_scene`, with the scripted load and layout shared with the box-segment scene
(`stream_load.hpp`). It needs an RHI device and a rasterizer, so the renderer-agnostic
`StreamDashboard` stays as it is: it keeps the CPU goldens, the zero-allocation proof
(`stream_dashboard_allocation`) and the `--frames` CLI. The chart code is allocation-free in
steady state but the rasterizer seam is not (section 6), so the hosted scene has no allocation
proof; the box scene's remains the proof of the sample's own per-frame path.
`hosted_dashboard_golden` (lavapipe) checks two runs byte-identical, that frames past the window
upload bands not whole textures, that every panel's accessibility text reads both series, and frames
40, 200 and 800 against `tests/golden/baseline/stream_dashboard_hosted/` within 2 levels.

The Vulkan halves of `chart_line_golden`, `chart_area_golden` and `hosted_dashboard_golden` are
linked through a deferred CMake call: `tessera_rhi_vulkan` is defined by a directory added after
`src/ui/chart`, so the earlier in-place `if (TARGET ...)` never enabled them.

## 8. Non-goals and open items

- TSX `LineChart` and `Sparkline` surface boxes landed in #1087 (see
  [`chart-components-v1.md`](chart-components-v1.md) section 5); the scene paint path and
  accessibility hookup are #1086, the frame-loop host #1097 (section 9).
- Axes, ticks, grid and legend are built as shared TSX parts (same spec); crosshair is not.
- Pie/Donut: geometry (`chart_pie.hpp`), raster and surface (section 9) and the TSX boxes are built.
  Still open: on-chart labels and a crosshair/tooltip overlay (#1076).
- Probing (`chart_probe.hpp`, #1128, verified by `chart_probe`): `probe_nearest_sample` maps a plot-space pointer to the nearest finite sample and the pixel the raster drew it at (crosshair/tooltip anchor, optional max distance), `pie_label_anchor` gives a slice's label point, and `fit_value_range` computes an auto-fit y domain (padding, minimum span) to feed `set_value_range`. Still open: the crosshair/tooltip overlay and pie legend as drawn parts, and wiring auto-fit into `ChartSurface`.
- The GPU rasterizer route for
  dense charts ([ADR-071](../../decisions/ADR-071-gpu-compute-tile-rasterizer.md)).
- Forcing the newest sample into the decimated output (section 2) if a component needs a
  last-value-exact line end.
