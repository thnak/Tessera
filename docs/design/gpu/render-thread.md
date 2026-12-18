# Render thread vs UI-thread recording: spike report

Status: **spike report, 2026-12-18** (issue #1855, part of #1840). No decision is taken here: the
owner decides from these numbers, and the frame graph (#1854) must not preclude either answer.
What the code does today is described in [`frames.md`](frames.md); the ADR-021 rules are in
[`ADR-021`](../../../decisions/ADR-021-async-runtime.md).

## 1. Outcome in one paragraph

Today the window driver records every frame's command list and calls `submit_async()` on the UI
thread (`src/app/window_frame.cpp`); the "render thread" in
`src/element/scene/element_scene_render.cpp` is only the offscreen-pass recording discipline, not a
separate OS thread. On the measured `samples/notes` scenes the UI-thread frame cost is dominated by style, layout
and paint; `record` and `submit` together are under 8% of the recorded five-stage CPU total in
every non-theme scene (0.7% in the theme scene, where layout dominates), and at most about 1% of
the through-present wall time. The 100 MP reference app (#1834) is not built yet; its nearest measured
path (the existing 4K CPU-to-GPU upload probe) shows the upload itself is the expensive stage at
that scale, and the gap is recorded in section 5.2. Stage 3D has only its CPU Tier 0 projection; no
GPU Stage renderer or windowed Stage host exists yet, and the Tier 0 probe shows CPU projection
costs a few milliseconds per window-sized frame (4-6 ms p50 on this host), a noticeable share of a
60 Hz budget. Recommendation (section 7): do not move
recording/submission to a render thread for ordinary 2D UI now; keep the submission seam and
frame-graph compilation separable so a render thread can be added for heavy upload/3D paths when
hardware-GPU measurements exceed the listed trigger.

## 2. What the code does today

- `WindowHost::Impl::render_and_present` (`src/app/window_frame.cpp`) runs on the UI/main thread:
  prepare target, acquire, create the command list, record the render pass and batched 2D commands,
  end the pass/copy/blit, call `commands->submit_async()`, call `swapchain->present()`, then poll
  `is_complete()` on a busy slot without waiting (a busy slot skips the tick). Recording and
  submission never leave the calling thread. Frame-slot reuse is paced by the swapchain timeline
  semaphore via `vkGetSemaphoreCounterValue`; there is no CPU wait in the steady-state loop.
- Offscreen/readback paths call the synchronous `submit()` by design (goldens, tests, and custom
  elements through `ElementSceneHost::render_tick` in
  `src/element/scene/element_scene_render.cpp`). That file's "render thread" is the offscreen-pass
  recording discipline: `on_render` records GPU commands only and must not mutate UI state, and it
  currently runs synchronously on the UI thread.
- The UI thread also owns style, layout, paint/draw-list building, animation ticks and input.
  `FrameDiagnosticsSample` records `style_ms`, `layout_ms`, `paint_ms`, and now the window driver's
  `record_ms` and `submit_ms` (section 3).
- ADR-021 forbids blocking the UI thread (`future::get`, `vkWaitForFences`, `vkDeviceWaitIdle`,
  blocking acquire/present) and detached fire-and-forget tasks; every task has an owner/cancel
  scope, completions post to a bounded main-thread queue, and GPU waits are scheduler events.
  Deterministic mode waits after each frame with no overlap.

## 3. Instrumentation added by this spike

- `FrameDiagnosticsSample::record_ms` and `submit_ms` (`include/tessera/runtime/frame_counters.hpp`)
  plus `total_record_ms()`/`total_submit_ms()` on `FrameCounters`/`FrameDiagnostics`. The window
  driver measures both with `hal::steady_now_seconds()`: record covers command-list creation and
  command recording outside `AppHost::paint_scene` (the paint pass has its own `paint_ms` bracket),
  and submit covers `submit_async()`; both are disjoint and stamped through
  `AppHost::observe_render_stages()` before `end_frame()`. `frame_ms` is the sum of the five
  stages. Headless hosts and skipped frames report 0. Covered by the deterministic
  `app_host_diagnostics` test (ManualClock, no wall times).
- Tracer zones `record` and `submit` inside the existing `upload` zone in
  `WindowHost::Impl::render_and_present` (the existing `frame`, `style`, `layout`, `paint`, `upload`
  and `present` zones are unchanged; `record` is split into two zones around `paint` when a frame
  paints). See `docs/design/perf-diagnostics-wiring.md`.
- `samples/notes --script SCENE` now prints `stage_p50_ms`/`stage_p95_ms` for style, layout, paint,
  record and submit from `host.host().frame_diagnostics().last()` (frames = 120 after 30 warm-up
  frames, deterministic scene actions). `scripts/notes_stage_split.py` runs a fixed scene set and
  reports medians; it has unit tests in `scripts/tests/test_notes_stage_split.py`.
- `tests/benchmarks/gpu/stage_tier0_measure.cpp`: manual probe for Tier 0 CPU projection cost
  (update + raster) of a single sphere and the 2,000-triangle budget scene.

## 4. Measurement environment and limits

- **This machine (measured):** Ubuntu 26.04, kernel 7.0.0-48, Intel Xeon E5-2680 v4 (28 logical
  cores), GCC 15.2.0, CMake 4.2.3, Vulkan loader 1.4.341 with Mesa 26.2.4 **llvmpipe/LLVM 22.1.2**
  (CPU software Vulkan; no hardware GPU, no integrated GPU, no display GPU). Measurements ran with
  Xvfb, `VK_ICD_FILENAMES=/usr/share/vulkan/icd.d/lvp_icd.json`, in a hidden window. CPU stage times
  are host CPU work, but llvmpipe's driver overhead inflates `record`/`submit` relative to a
  hardware GPU driver, and no GPU hardware timing is represented. Other lanes were building on the
  same host during the runs; medians are reported and p95 is kept where it shows the load tail.
- **Reference machine limits (not measured here):** the project's reference machines in existing
  docs are Windows 11 desktops (e.g. Ryzen 5 9600X + RTX 4060 in
  `docs/design/perf-native-gpu/README.md`; Ryzen 5 4600H and a 12-logical-core Windows 11 box in
  `docs/design/performance-cpu-benchmark.md`) and an Intel Xeon E5-2680 v4 Linux perf host. No
  integrated-GPU machine was available. The notes split must be re-taken on hardware MSVC Release
  and an integrated GPU before owner sign-off on any render-thread threshold.

## 5. Measurements

### 5.1 `samples/notes` UI-thread stage split

Release (`-O3`, `TESSERA_ENABLE_TRACING=ON` but `--trace` off, so tracer spans are inactive),
`--script SCENE --script-frames 120 --seed 200 --frame-target off`, 5 repeats per scene, hidden
Xvfb window, llvmpipe. Values are per-frame medians (ms). `record+submit %` is the share of the
recorded five-stage CPU total (`style + layout + paint + record + submit`); `cpu p50` is the
script's wall time from the action to the first presented frame.

| scene | presented | gpu p50 | cpu p50 | style | layout | paint | record | submit | stages total | record+submit % |
|---|---:|---:|---:|---:|---:|---:|---:|---:|---:|---:|
| cursor | 120/120 | 5.931 | 9.324 | 0.011 | 0.228 | 1.094 | 0.070 | 0.007 | 1.410 | 5.5% |
| sort | 120/120 | 5.782 | 8.603 | 0.010 | 0.114 | 0.905 | 0.067 | 0.006 | 1.102 | 6.6% |
| typing | 120/120 | 5.246 | 8.240 | 0.009 | 0.015 | 1.017 | 0.077 | 0.006 | 1.124 | 7.4% |
| theme | 120/120 | 7.432 | 18.889 | 0.125 | 8.834 | 1.153 | 0.068 | 0.006 | 10.186 | 0.7% |

Reading: `style`, `layout`, `paint`, `record` and `submit` are disjoint UI-thread brackets; their
sum (`stages total`) is the CPU work recorded by `FrameDiagnosticsSample::frame_ms`. `cpu p50` is
the script's wall time from the scene action to the first presented frame and includes the pacer
wake, acquire, present and llvmpipe's own execution; `gpu p50` is the RHI timestamp interval (or 0
when unusable). In the full-redraw `off` mode `paint` is ~1.0 ms and `record` ~0.07 ms; `submit` is
~0.006 ms. For comparison, the runtime default `hybrid` frame target (damage-only replay into the
persistent target) measured with the same command and `--frame-target hybrid` gives `paint`
0.09-0.19 ms and `record` 0.03 ms for cursor/sort/typing (stage totals 0.36/0.25/0.25 ms;
record+submit 10-16%), and layout 11.7 ms for theme. The record+submit share is smallest where
layout or paint dominates and largest on the cheapest frames, where the absolute numbers are
sub-0.05 ms; a render thread cannot help UI-thread paint/layout work in either mode.

### 5.2 100 MP reference app (#1834): closest existing capture path and gap

The 100 MP live viewer reference app does not exist yet: #1834 is open, and its dependencies
#1837 (frame handles + streaming upload), #1835 (tiled large-frame textures with a mip pyramid),
#1836 (GPU pixel-format conversion/debayer) and #1302 (external texture import) are not built. There
is no synthetic 100 MP frame source, no Mono8/Mono16/Bayer16 conversion path and no per-frame UI
report from which to take the acceptance numbers.

The closest measured capture/upload path is `tests/gpu/batched2d/cpu_to_gpu_4k_measure` (a manual
tool, 3840x2160 RGBA8 = 8.3 MP, 31.64 MiB = 33.2 MB per frame) on llvmpipe:

| Path (4K RGBA8, 31.64 MiB) | median |
|---|---:|
| host `memcpy` floor (CPU->CPU) | 3.74 ms (8.86 GB/s) |
| ThorVG CPU raster, sparse / dense | 15.1 / 32.2 ms |
| `Texture::write` CPU side (call returns) | 16.0 ms (2.07 GB/s) |
| `Texture::write` until GPU has pixels | 21.3 ms |
| `create_texture` CPU side / until GPU | 30.4 / 40.8 ms |
| `ImageTextureCache` 4K -> 4K miss | 40.6 ms |
| `submit_upload` per-step timer (370 calls) | avg 0.29 ms, max 3.42 ms |

A 100 MP RGBA8 frame (e.g. 12288x8192 = 100.7 MP) is 402.7 MB, 12.1x the 4K bytes; Mono8 is
100.7 MB and Bayer16/Mono16 is 201.3 MB. Linear extrapolation of the measured llvmpipe staging
write (clearly marked as an extrapolation, not a 100 MP measurement) is roughly 194 ms for RGBA8,
49 ms for Mono8 and 97 ms for Bayer16 per frame on this host; a memcpy-bandwidth floor would be
about 45 ms for RGBA8. The reference path also has the synchronous offscreen-element route
(`ElementSceneHost::render_tick`): record, `submit()` wait, CPU readback and `upload_texture->write`
all on the UI thread, which would stack a readback on top of the uploads above. The owner-selected
100 MP design (tiled textures, frame handles/streaming upload, GPU debayer and external import) is
what removes these costs; a render thread alone would not make the UI copy disappear.

### 5.3 Stage 3D scene

ADR-126's Stage implementation has only Tier 0 CPU projection (`render_tier0`,
`src/stage/tier0_raster.cpp`); the GPU tiers and a windowed Stage host are design only, so there is
no Stage 3D scene on the GPU frame path to record/submit. `stage_tier0_measure` (median of 3 runs
on this Xeon, update + `render_tier0`, no GPU) gives:

| Tier 0 scene (CPU projection) | extent | triangles (drawn) | p50 | p95 |
|---|---|---:|---:|---:|
| single sphere | 64x64 | 120 (43) | 0.087 ms | 0.091 ms |
| single sphere | 1280x800 | 120 (43) | 6.265 ms | 6.398 ms |
| 166 boxes (budget) | 64x64 | 1,920 (908) | 0.495 ms | 0.501 ms |
| 166 boxes (budget) | 1280x800 | 1,920 (908) | 4.242 ms | 4.292 ms |

Tier 0 is CPU work, not GPU record/submit. At 64x64 it is sub-millisecond; at window size it is
4-6 ms p50, roughly a quarter to a third of a 60 Hz budget on this Xeon, and it is the one Stage
workload a worker/render thread could offload today if a host wired it off the UI thread. The GPU
Stage tiers that would generate command recording/submit load (and the budgeted 2,000 triangles at
8 ms target in `docs/design/stage/tiers-and-resources.md` section 6.1) remain unmeasured until
those tiers exist.

## 6. Would a render thread pay off?

**What moves.** A render thread owning command recording and submission can move `record_ms` and
`submit_ms`, and optionally frame-graph compilation (#1854) and upload submission, off the UI
thread. It does not move style, layout, paint/draw-list building, animation ticks or input; those
own the UI-thread time in the notes measurements. Moving them would require immutable scene
snapshots and generation checks, which ADR-021 lists as a risk and which none of the current
codepaths provide.

**Cost to determinism.** Today one thread orders acquire -> record -> submit -> present, so
goldens, trace event ordering and manual-clock tests are deterministic. A render thread adds a
cross-thread handoff: deterministic mode would have to keep the synchronous UI-thread path (or a
manual-executor handoff that drains before `end_frame` and waits after each frame as deterministic
mode does today), which means two execution orders unless the handoff is designed as a deterministic
FIFO with a single queued frame. TraceRecorder's bounded ring is single-threaded; recording spans on
a second thread needs per-thread recorders or a lock-free merge, and GPU timestamp completion
ordering becomes an explicit scheduler event rather than a poll on the next frame. `ElementSceneHost`
reentrancy rules (`on_render` refuses UI mutation) would execute off the UI thread, so tests and
custom-element state assumptions must be rechecked. Per-frame CPU frame-time observations would
need the render-thread submit duration folded into the diagnostics without adding a blocking wait.

**ADR-021 constraints on any design.** The UI thread must never wait on the render thread, the
GPU or a fence in the steady state: the handoff queue is bounded, a full queue skips or carries the
damage plan (the existing `FrameResult::Busy`/`carry_unpainted` behaviour), and compress/coalesce
rather than block. No detached thread: the render thread is owned by `WindowDevice`/`WindowHost`
with an explicit lifecycle, a cancel scope and a bounded drain at shutdown, like the existing
executor/task owners. Resource creation/destruction must be posted with ownership and lifetime
rules (in-flight frames retire only after their completion value); worker threads never mutate the
scene graph; completions post to the bounded main-thread queue and are drained at tick boundaries;
no locks on the steady-state hot path. Device loss/swapchain changes stay explicit state machines,
not a parked UI thread. Deterministic tests use a manual executor with stable FIFO ordering.

**Payoff assessment.** For the measured notes UI scenes, record+submit is 0.07-0.08 ms per frame,
0.7-7.4% of the recorded UI-thread stage total and at most about 1% of through-present wall time; a render
thread would leave the dominant style/layout/paint work on the UI thread while adding
synchronization, lifetime and determinism cost. For a 100 MP live view, the dominant cost is the
per-frame pixel upload/copy (and the current synchronous element path's readback); moving record and
submit to a render thread only helps if the upload/submit state machine also moves and if the UI
thread stops copying source pixels (frame handles/external import/tiled textures). For Stage, the
GPU tiers do not exist yet; Tier 0 is CPU raster that could run on a worker/render thread once a
host exists. A general render thread therefore does not pay off for ordinary 2D UI now, and its
design is better deferred behind the frame graph and the heavy-frame primitives.

## 7. Recommendation

1. Keep UI-thread recording and submission as the default/deterministic path; do not add a render
   thread for 2D UI now.
2. Keep the frame graph (#1854) agnostic: compile the graph to an explicit, immutable command plan
   (passes, reads/writes, transient targets) with no UI-thread-only state, and let the executor be
   either the current UI thread or a future owned render thread. Keep the existing `upload` /
   `record` / `submit` measurement seam.
3. Treat a render thread as an opt-in path only when a hardware-GPU or integrated-GPU measurement
   shows record+submit above about 20% of the UI frame or over 4 ms at 60 Hz on a real target scene
   (or the 100 MP / GPU Stage tiers ship and their upload/record cost dominates), and only with the
   bounded-queue/no-detach/deterministic-mode rules of section 6.
4. Before that decision: land the 100 MP reference app (#1834 children) with its per-frame UI-thread
   acceptance report, wire a Stage GPU tier when its slice lands, and re-run
   `scripts/notes_stage_split.py` on a hardware MSVC/GPU machine and an integrated GPU with the
   same fixed scenes.

## 8. Reproduce

```bash
# notes stage split (from the repository root; build notes against this checkout, Release)
cmake -S samples/notes -B build/notes-release -G Ninja \
  -DCMAKE_BUILD_TYPE=Release -DTESSERA_SOURCE_DIR="$PWD" \
  -DTESSERA_ENABLE_TRACING=ON -DTESSERA_PRECOMPILE_STD_HEADERS=ON
cmake --build build/notes-release --target notes -j 4
xvfb-run -a env VK_ICD_FILENAMES=/usr/share/vulkan/icd.d/lvp_icd.json \
  python3 scripts/notes_stage_split.py \
  --notes build/notes-release/notes --frames 120 --seed 200 --repeat 5

# closest 100 MP capture path and Stage Tier 0 probe (manual tools; build them Release)
cmake -S . -B build/release -G Ninja -DCMAKE_BUILD_TYPE=Release -DTESSERA_BUILD_TESTS=ON \
  -DTESSERA_BUILD_POC=OFF -DTESSERA_ENABLE_TRACING=ON -DTESSERA_PRECOMPILE_STD_HEADERS=ON
cmake --build build/release -j 4 --target cpu_to_gpu_4k_measure stage_tier0_measure
VK_ICD_FILENAMES=/usr/share/vulkan/icd.d/lvp_icd.json \
  ./build/release/tests/gpu/cpu_to_gpu_4k_measure
./build/release/tests/benchmarks/gpu/stage_tier0_measure
```

## 9. Open gaps

- No hardware GPU or integrated GPU measurement; llvmpipe inflates driver submit costs.
- No 100 MP reference app yet (#1834; closest path and extrapolation in section 5.2).
- No GPU Stage tier or windowed Stage host; Tier 0 only (section 5.3).
- The frame graph (#1854) executor seam is not built; its design should keep the compile/execute
  split free of UI-thread affinity, as recommended above.
