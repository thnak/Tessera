# Production perf diagnostics wiring (Phase 1, P1)

What is observable in a production-shaped binary after the Phase 1 baseline
slice, and exactly where it is produced. The audit this closes is
[`performance-audit-2026-12.md`](performance-audit-2026-12.md) section 2
("Diagnostics gaps") and section 5.3; the backlog row is P1.

## Stage timers

One observational bracket type, `tessera::ui::frame::FrameStageTimer`
(`include/tessera/ui/frame_pipeline.hpp`), reads a borrowed
`runtime::Clock` — never a wall clock of its own. A null clock, or a
`ManualClock` that never advances, yields exactly `0.0`, so deterministic
tests read a written zero and no test asserts a wall time. Elapsed values
are clamped at 0, so a non-monotonic pair cannot poison a sum. Nothing
branches on a duration; the brackets only write fields.

| Field | Producer | Bracket |
|---|---|---|
| `FrameDiagnosticsSample::style_ms` | `AppHost::begin_frame` (`src/app/host.cpp`) | frame entry → the layout pass |
| `FrameDiagnosticsSample::layout_ms` | same | the layout pass → `finish_frame` return (includes the damage derivation) |
| `FrameRender::damage_ms` | `FramePipeline::finish_frame` | the whole damage stage inside `finish_frame` |
| `FrameRender::paint_ms` → sample `paint_ms` | `FramePipeline::paint_frame` overloads; `AppHost::paint_scene` | context build + one paint pass |
| `FrameDiagnosticsSample::record_ms` | `WindowHost::Impl::render_and_present` → `AppHost::observe_render_stages` | command-list creation and command recording outside the host paint pass on the UI thread (disjoint from `paint_ms`) |
| `FrameDiagnosticsSample::submit_ms` | same | the `submit_async()` call on the UI thread |
| `FrameDiagnosticsSample::frame_ms` | `AppHost::Impl::record_frame_diagnostics` | `style_ms + layout_ms + paint_ms + record_ms + submit_ms` |

The pipeline's clock is installed by the host from its `RuntimeLoop`
(`RuntimeLoop::stage_clock()`), so a windowed `SteadyClock` host records
real durations and a `ManualClock` host records zeros. A directly
constructed pipeline keeps a null clock and every duration stays 0.

Composition invariant, by construction: `style_ms + layout_ms <= frame
total` on a real clock (the layout half contains `damage_ms`), and
`style + layout + paint + record + submit == frame_ms` exactly in the recorded sample. The
window driver stamps `record_ms`/`submit_ms` with its steady clock in
`WindowHost::Impl::render_and_present` (issue #1855); headless `AppHost` frames and a skipped
frame leave both 0.

## The per-frame record

`AppHost::end_frame` records one `FrameDiagnosticsSample` per completed
frame into `AppHost::frame_diagnostics()` — before this slice the record
had no production producer at all (only tests called it). Both shipped
drivers follow `begin_frame -> paint -> end_frame`
(`window_run.cpp`, `window_lifecycle.cpp`, `web_driver.cpp`), and the
paint half is stamped by whichever paint path ran (`AppHost::paint` or
`AppHost::paint_scene`). The sample carries `steps = 1`, the damage rects,
scissors and full-redraw flag from `last_render`, and the stage durations
above. `FrameCounters`/`FrameDiagnostics` accumulate totals:
`total_style_ms`, `total_layout_ms`, `total_paint_ms`, `total_record_ms`,
`total_submit_ms`, `total_frame_ms`, `total_dependency_walk_visits`.

## Frame budget gauges

`WindowHost` constructs one `diagnostics::FrameBudgetRecorder` on the
app's registry when `WindowOptions::metrics` was supplied
(`src/app/window_offscreen.cpp::init_offscreen_diagnostics`), with the
configured `frame_budget_ms`, and calls `record` once per presented frame
from `observe_frame_time` (`src/app/window_frame.cpp`) — the same
presented-frame cost the overlay meter and the adaptive controller read.
Published metric names, unchanged from the recorder's contract:
`frame.time_us` (gauge, µs), `frame.budget_us` (gauge, µs),
`frame.budget_overruns` (counter). No registry supplied → no recorder,
one null test per presented frame.

## Process-wide counters (`ui::perf`)

All behind the existing relaxed-atomic registry; each is one add per
event or per pass, never per node.

| Counter name | Producer | Unit |
|---|---|---|
| `dependency_walk_visits` | `DamageTracker` (`src/ui/layout/damage_tracker.cpp`) | nodes visited by the fused filter+blend+glass dependency walk (`add_all_dependencies`), one publish per presented frame; the legacy per-kind entry points still publish once per call |
| `text_measure_hit` / `text_measure_miss` / `text_measure_evict` | `TextMeasureCache::measure` (`src/ui/text/text_measure_cache.cpp`) | layout text-cache lookups, gated exactly like the cache's local `Stats` |
| `sink_shape_hit` / `sink_shape_miss` | `Batched2DSink::draw_text` (`src/ui/paint/paint_sinks.cpp`) | drawn runs answered (or not) by the 2048-entry glyph-shape `TextRequestCache` |

## Allocations: partially wired, honestly

`FrameDiagnosticsSample::allocations` has a producer only when a binary
opts in: `AppHost::set_allocation_counter` takes a cumulative-count hook
and the host differences successive readings once per recorded frame, so
the field is that frame's count. `alloc_per_frame_tests` installs it from
its counting `operator new`; no shipped binary does, and a normal build
pays one null test per frame.

Still unwired, deliberately:

- `allocation_bytes` — the counting seam counts calls, not bytes; no
  byte-counting producer exists, so the field stays 0 rather than
  carrying a fake estimate.
- `arena_high_water_bytes` — there is no frame arena (audit section 5.1:
  system malloc everywhere; the old engine NodeArena is layout-private). The
  spec sentence claiming it is "measured, not assumed" remains a
  spec-vs-code gap until an arena exists to measure.
- `glass_ms` / `glass_backdrop_count` — unchanged: still written only by
  tests. The backdrop count now has a producer candidate
  (`PaintStats::backdrops` on the recorded frame); wiring it into the
  sample is a one-line follow-up deliberately left out of the surgical
  diff.

## Built-in tracer zones (#1844)

With `TESSERA_ENABLE_TRACING=ON`, the same production stages emit scoped CPU zones into a
`diagnostics::TraceRecorder` that carries an injected `runtime::Clock` (clock microseconds;
`ManualClock` gives byte-deterministic event streams). `HostConfig::trace` borrows the recorder;
`nullptr` or `stop()` leaves one inline branch per zone.

| Zone | Producer | Notes |
|---|---|---|
| `frame` | `AppHost::begin_frame` | outer CPU zone, frame id in `args.frame` |
| `style` | `AppHost::Impl::restyle_and_layout` | selector/restyle and sync halves |
| `layout` | same, around `run_layout_pass` | nested inside the frame zone |
| `paint` | `FramePipeline::paint_frame`, `AppHost::paint_scene` | context build + paint |
| `upload` | `WindowHost::Impl::render_and_present` | outer zone: command recording through submit |
| `record` | same, nested in `upload` | command recording outside the paint pass, split around the `paint` zone when a frame paints (issue #1855) |
| `submit` | same, nested in `upload` | the `submit_async()` call (issue #1855) |
| `present` | same, around `swapchain->present` | CPU wait of the present call |
| `service.start` / `service.stop` | `ServiceRunner` bridge coroutine | spans the service task |
| `stage.build` / `stage.update` / `stage.render` | `build_stage`, `StageScene::update`, `render_tier0` | Stage zones |

The RHI timestamp pair read when a completed slot is recycled becomes a `gpu.frame` complete event
on the GPU track (`tid:2`, `cat:"gpu"`, duration microseconds); no GPU event is emitted when the
RHI probe reports timestamps unusable. `--trace <path>` on `tessera test`/`tessera headless` and
`samples/notes` writes `to_perfetto_trace_json` (CPU + GPU track metadata, opens in
`ui.perfetto.dev`). Tests: `diagnostics_trace` (timestamps, start/stop, GPU complete, bounded
export) and `tracer_frame` (AppHost frame stages under `ManualClock`).

## Tests

`app_host` (diagnostics block: recorded frame, zero durations under a
stalled `ManualClock`, in-frame advances read by the layout/paint
brackets, hook differencing, cache counters after a measured layout),
`diagnostics` (duration accumulation), `perf_counters` (the six names),
`text_measure_cache` (registry mirrors local `Stats`), `frame_budget`
(the recorder's production names/units). All deterministic: `ManualClock`
stepping only.
