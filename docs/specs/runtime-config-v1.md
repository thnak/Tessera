# Runtime configuration v1

Status: proposed for Big Steps B2 and B3 (defined in [`AGENTS.md`](../../AGENTS.md#big-steps-group-work-dont-micro-step):
B2 = runtime slice, B3 = window/swapchain/OS path). Decisions behind these fields:
[ADR-017](../../decisions/ADR-017-input-and-fixed-step-runtime.md) (fixed-step runtime),
[ADR-018](../../decisions/ADR-018-dirty-rendering-and-frame-pacing.md) (dirty rendering, frame pacing),
[ADR-019](../../decisions/ADR-019-power-aware-runtime.md) (power-aware defaults),
[ADR-020](../../decisions/ADR-020-window-resize-and-lifecycle.md) (resize/lifecycle), and
[ADR-021](../../decisions/ADR-021-async-runtime.md) (async runtime). Extends [`project-config-v1.md`](project-config-v1.md)
with the `runtime` object. The C++ API mirror is `tessera::RuntimeConfig`. Buffer capacities and
user tunables are in [`buffer-config-v1.md`](buffer-config-v1.md). Startup/loading/auth budgets
and resource policy are in [`startup-and-loading.md`](../design/startup-and-loading.md) and
[`resource-lifecycle-v1.md`](resource-lifecycle-v1.md).

Terms used below: vsync = present synchronized to display refresh; VRR = variable refresh rate
(adaptive sync); swapchain = the set of images presented to a window; tick = one fixed-timestep
simulation step; damage = the screen region that changed and needs repainting; golden = a
deterministic reference image (see [`golden-tests-v1.md`](golden-tests-v1.md)); dirty domains =
style/layout/paint/render invalidation scopes (see the [glossary](../reference/glossary.md)).

## 1. Goals

- Make frame pacing, FPS caps, vsync/VRR, dirty rendering, and deterministic mode explicit.
- Keep defaults safe and predictable on every platform.
- Separate **simulation rate** from **present rate**.
- Allow the same project to run continuous (dashboard/video) or on-demand (static tool UI).
- Never require the application to hand-roll a game loop.

## 2. Schema

```json
{
  "runtime": {
    "fixedTimestepHz": 60,
    "maxFps": 0,
    "vsync": "on",
    "dynamicRefreshRate": "auto",
    "preferredRefreshRate": 0,
    "framePacing": "auto",
    "latencyFrames": 2,
    "allowTearing": false,
    "maxFrameDeltaMs": 250,
    "maxUpdatesPerFrame": 5,
    "renderScale": 1.0,
    "renderOnDemand": true,
    "powerPolicy": "adaptive",
    "adaptiveQuality": true,
    "minRenderScale": 0.6,
    "frameBudgetMs": 0,
    "pauseWhenOccluded": true,
    "pauseWhenUnfocused": false,
    "backgroundMaxFps": 0,
    "resizeMode": "adaptive",
    "resizeDebounceMs": 16,
    "swapchainRecreateDelayMs": 16,
    "maxPendingResizes": 1,
    "layoutObservationMaxRounds": 4,
    "asyncWorkerThreads": 0,
    "asyncIoThreads": 1,
    "asyncQueueCapacity": 4096,
    "asyncMainThreadBudgetMs": 2.0,
    "asyncTraceTasks": false,
    "dirtyRendering": "auto",
    "damageRects": true,
    "cullDraws": true,
    "maxDamageRects": 16,
    "fullRedrawThreshold": 0.6,
    "layerCacheBudgetMb": 64,
    "drawListCacheBudgetMb": 32,
    "viewTransitionMaxMb": 64,
    "viewTransitionMaxSharedElements": 8,
    "presenceExitTimeoutMs": 1000,
    "presenceMaxExiting": 32,
    "layoutAnimationMaxNodes": 64,
    "gpuFramesInFlight": 2,
    "glassMaxBlurRadius": 64,
    "glassMaxBlurTargets": 4,
    "glassMaxBackdropArea": 4000000,
    "offscreenMaxMb": 256,
    "offscreenIdleSeconds": 2,
    "layerPromotion": false,
    "diagnosticsOverlay": false,
    "frameTarget": "hybrid",
    "animationInterpolation": true,
    "interpolationEpsilonPx": 0.0625,
    "deterministic": false
  }
}
```

## 3. Fields

| Field | Type | Default | Range / values | Notes |
|---|---|---|---|---|
| `fixedTimestepHz` | number | `60` | `1..1000` | Simulation tick rate. Deterministic. |
| `maxFps` | integer | `0` | `0..1000` | Presented frames/sec cap. `0` = uncapped (display/vsync limits). |
| `vsync` | string | `on` | `off`, `on`, `adaptive`, `mailbox` | Present mode policy. |
| `dynamicRefreshRate` | string | `auto` | `off`, `auto`, `preferred` | VRR/refresh-rate policy. |
| `preferredRefreshRate` | integer | `0` | `0` or `24..1000` | Used when `dynamicRefreshRate=preferred`. `0` = platform default. |
| `framePacing` | string | `auto` | `auto`, `smooth`, `low-latency`, `power-save` | Pacing strategy. |
| `latencyFrames` | integer | `2` | `1..3` | Max queued frames; lower = lower latency. |
| `allowTearing` | boolean | `false` | | Required for `vsync=off` on platforms that gate tearing. |
| `maxFrameDeltaMs` | number | `250` | `1..5000` | Clamp for catch-up after a stall. |
| `maxUpdatesPerFrame` | integer | `5` | `1..16` | Spiral-of-death guard. |
| `renderScale` | number | `1.0` | `0.25..4.0` | Render-target resolution scale; the swapchain keeps the window's physical size. |
| `renderOnDemand` | boolean | `true` | | Render only on dirty/wake events; static UI idles. |
| `powerPolicy` | string | `adaptive` | `adaptive`, `power-save`, `balanced`, `performance`, `benchmark` | Preset for power/quality behavior. |
| `adaptiveQuality` | boolean | `true` | | Reduce optional cost when frame budgets are missed. |
| `minRenderScale` | number | `0.6` | `0.25..1.0` | Lower bound for adaptive resolution scaling. |
| `frameBudgetMs` | number | `0` | `0..1000` | `0` = derive from effective rate; otherwise CPU+GPU target. |
| `pauseWhenOccluded` | boolean | `true` | | Stop rendering/animations when hidden/occluded. |
| `pauseWhenUnfocused` | boolean | `false` | | Stop or throttle when the window loses focus. |
| `backgroundMaxFps` | integer | `0` | `0..1000` | Cap when unfocused but visible; `0` = use `maxFps`. |
| `resizeMode` | string | `adaptive` | `live`, `deferred`, `adaptive` | Live vs deferred swapchain/target recreation. |
| `resizeDebounceMs` | number | `16` | `0..1000` | Coalesce resize events before layout/recreate. |
| `swapchainRecreateDelayMs` | number | `16` | `0..1000` | Delay after resize settles before recreation. |
| `maxPendingResizes` | integer | `1` | `1..16` | Coalescing queue bound; excess events merge. |
| `layoutObservationMaxRounds` | integer | `4` | `1..16` | Same-tick settle rounds for size observations; `1` delivers on the next tick ([`layout-observation.md`](../design/layout-observation.md) section 5.3). Out-of-range values clamp. |
| `asyncWorkerThreads` | integer | `0` | `0..256` | `0` = auto (hardware concurrency minus UI/IO). |
| `asyncIoThreads` | integer | `1` | `1..16` | Dedicated blocking I/O threads. |
| `asyncQueueCapacity` | integer | `4096` | `64..1048576` | Bounded completion/task queue. |
| `asyncMainThreadBudgetMs` | number | `2.0` | `0..16` | Per-tick main-thread completion budget. |
| `asyncTraceTasks` | boolean | `false` | | Trace task spans/queue latency; debug overhead. |
| `dirtyRendering` | string | `auto` | `auto`, `on`, `off` | `auto` enables dirty paths with the safety fallbacks of [`dirty-rendering.md`](../design/dirty-rendering.md) section 6.2; no other criterion is specified. |
| `damageRects` | boolean | `true` | | Partial redraw when the present path supports it. |
| `cullDraws` | boolean | `true` | | CPU culling for the frame's damage regions, in both stages: the paint pass skips nodes and clip-bounded subtrees that cannot touch the redraw plan (`FramePipelineConfig::cull_paint`, [`dirty-rendering.md`](../design/dirty-rendering.md) section 6.8), and the renderer drops quads that cannot touch the active scissor or the damage bounding box (`Batched2DConfig::cull_draws`, section 6.4). `false` paints every node and stages every quad, for a pixel-identical full-work comparison; it never changes output. |
| `maxDamageRects` | integer | `16` | `1..64` | Exceeding this falls back to full redraw. |
| `fullRedrawThreshold` | number | `0.6` | `0.0..1.0` | Damage area ratio above which to full-redraw. |
| `layerCacheBudgetMb` | integer | `64` | `0..4096` | Byte budget in MiB of the retained layer cache ([`offscreen-layers-retention.md`](../design/gpu/offscreen-layers-retention.md)): it becomes `Batched2DConfig::max_retained_bytes`. `0` disables retained layers and the output is byte-identical. Layers kept for masked, filtered or isolated-opacity groups; other subtrees only with `layerPromotion` (#1014). |
| `drawListCacheBudgetMb` | integer | `32` | `0..4096` | Retained draw-list budget in MB (one list per clean subtree, [retained-draw-list.md](../design/retained-draw-list.md)). `0` disables it and the output is byte-identical. The per-node `PaintCache` keeps its own limits. |
| `viewTransitionMaxMb` | integer | `64` | `0..4096` | Memory limit in MiB for the two window-sized textures of a view transition ([`view-transitions-v1.md`](view-transitions-v1.md) section 9). A transition that would exceed it is skipped, not an error. `0` skips every transition. |
| `viewTransitionMaxSharedElements` | integer | `8` | `0..64` | Shared elements (named groups) per view transition; `0` disables sharing ([`element-transitions-v1.md`](element-transitions-v1.md) section 9). |
| `presenceExitTimeoutMs` | integer | `1000` | `0..10000` | Longest exit animation of an `AnimatePresence` node before forced removal; `0` removes exiting nodes at once. |
| `presenceMaxExiting` | integer | `32` | `1..1024` | Exiting nodes kept per presence; the oldest is removed at once past the limit. |
| `layoutAnimationMaxNodes` | integer | `64` | `0..4096` | Nodes laid out per tick by `layout-animation: size`; `0` turns size animation off ([`element-transitions-v1.md`](element-transitions-v1.md) section 3.7). |
| `gpuFramesInFlight` | integer | `2` | `1..3` | CPU/GPU overlap; 1 = lowest memory, 3 = deepest pipeline. |
| `glassMaxBlurRadius` | number | `64` | `0..256` | `backdrop-filter` blur radius clamp in CSS px ([`glass-v1.md`](glass-v1.md) sections 2 and 5). Out-of-range declarations clamp to it; the effect is never disabled. |
| `glassMaxBlurTargets` | integer | `4` | `0..16` | Cap on offscreen targets held at once, for glass backdrops, layers, masks and filters (`Batched2DConfig::max_offscreen_targets`). It bounds the peak of targets live together, not the number of effects: a finished target is recycled inside the frame, so twelve sibling masked layers need two ([`offscreen-layers.md`](../design/gpu/offscreen-layers.md) section 5e). `0` disables the pool, so a frame paints without the effect instead of growing without bound; a request over the cap paints without the effect and is counted. The byte cap and the idle release are `offscreenMaxMb` and `offscreenIdleSeconds` below; the 120-frame release is an engine default. |
| `offscreenMaxMb` | integer | `256` | `1..4096` | Cap on the bytes of all pooled offscreen targets together, in MiB (`Batched2DConfig::max_offscreen_bytes`). 256 MiB holds 7 frame-size targets at 4K. A request that would pass the cap paints without the effect and is counted, like the target cap; the pool is never switched off by this key (`glassMaxBlurTargets=0` does that), so `0` is an error. |
| `offscreenIdleSeconds` | number | `2` | `0..3600` | Seconds a lone settled window waits, with its frames in flight complete, before it destroys its pooled offscreen targets so a static UI holds no layer memory (`WindowHost` idle branch, [`offscreen-layers.md`](../design/gpu/offscreen-layers.md) section 5e). `0` releases at the first idle pass. Not used by a multi-window group, which relies on the 120-frame release. |
| `layerPromotion` | boolean | `false` | | Generic layer promotion ([`offscreen-layers-retention.md`](../design/gpu/offscreen-layers-retention.md) section 11): a clean, large, expensive container with no glass inside is kept as a retained layer like a masked or filtered one (`FramePipelineConfig::promote_layers`, read in `window_pipeline_config`). Off by default: the measured full paint is cheap and each layer holds device memory; the promoted frame matched the flat frame byte for byte on lavapipe ([section 11](../design/gpu/offscreen-layers-retention.md)). Needs `layerCacheBudgetMb` above `0`; the draw/area/stability thresholds are the engine defaults of `LayerPromotionConfig`. |
| `diagnosticsOverlay` | boolean | `false` | | Draws the diagnostics overlay in the window driver (`window_overlay.cpp`): smoothed `fps`, frame ms, damage/scissor counts and, with `layerCacheBudgetMb` above `0`, the layer-cache line (`fill_layer_overlay`), as one rounded panel of text after the scene, inside the frame it describes. Off by default; the numbers lag the frame by one because they are the cost of the frames before it. |
| `frameTarget` | string | `hybrid` | `off`, `hybrid`, `always` | Persistent frame target ([ADR-083](../../decisions/ADR-083-persistent-frame-target.md)). Frames go into one window-owned target at the presented extent and are copied into the acquired swapchain image in the same submission (RHI 1.25 `Swapchain::supports_copy_present()`). `always` sends every frame that would paint straight into the image. `hybrid` sends only frames whose damage plan is partial; a full redraw paints directly and pays no copy. Over a target holding the previous frame, a partial plan replays only its regions (`LoadOp::Load`). The composite copies only the regions the acquired image misses, once a retention canary has verified that the driver keeps image contents between presents; until then, or if the canary fails, it copies the whole target. Frames that already render offscreen (adaptive render scale, glass, 4x MSAA) are unchanged. Translucent windows and the diagnostics overlay keep the full redraw. `hybrid` is the default; `off` paints every frame straight into the image, which is the switch for tracing the direct path and the baseline of the ADR's measurement gate. A frame with a partial plan keeps the full-quality extent when the adaptive render scale is lowered ([issue #1457](https://github.com/thnak/Tessera/issues/1457)). Counted in `WindowFrameStats::frame_target_frames`, `frame_target_partial_frames`, `frame_target_damage_copies`, `frame_target_canary_probes`, `frame_target_retention` and `frame_target_fallbacks`. |
| `glassMaxBackdropArea` | integer | `4000000` | `0..268435456` | Backdrop dependency-region area in device pixels (`4000000` = 4 Mpx) above which the blur runs at half resolution and is upsampled bilinearly ([`glass-v1.md`](glass-v1.md) section 5). A quality choice, not a removal of the effect. |
| `animationInterpolation` | boolean | `true` | | Interpolate visual state at render rate. |
| `interpolationEpsilonPx` | number | `0.0625` | `0.0..4.0` | Device pixels an interpolated transform must move before its painted box is damaged again ([`game-loop.md`](../design/game-loop.md) section 3.2). `0` disables the suppression. Never a wake source. |
| `deterministic` | boolean | `false` | | Simulated clock, fixed steps, no vsync/sleep. Forced in goldens. |

## 4. Validation rules

1. `fixedTimestepHz > 0`.
2. `maxFps = 0` means uncapped; a non-zero value is a hard present cap.
3. `vsync=off` requires `allowTearing=true` on platforms with tearing gates; otherwise the
   runtime coerces to `on` with a warning.
4. `dynamicRefreshRate=preferred` requires `preferredRefreshRate > 0`.
5. `preferredRefreshRate` must be `0` or in `24..1000`.
6. `latencyFrames`, `gpuFramesInFlight`, and `maxUpdatesPerFrame` must be within their ranges.
7. `renderScale` is clamped to `0.25..4.0`.
8. `fullRedrawThreshold` is a ratio; `1.0` means "always damage-redraw unless full".
9. `dirtyRendering=off` disables dirty caches for debugging; it does not change visual output.
10. `deterministic=true` forces a simulated clock and ignores `vsync`, `maxFps`, and
    `renderOnDemand` for the duration of the run.
11. Unknown fields are errors (strict schema).
12. `layerCacheBudgetMb=0` or `drawListCacheBudgetMb=0` is valid and disables that cache.
13. `minRenderScale <= renderScale`; `renderScale` may be reduced down to `minRenderScale` by
    adaptive quality.
14. `backgroundMaxFps=0` means "use `maxFps`"; it is not a pause. Use
    `pauseWhenUnfocused=true` or `pauseWhenOccluded=true` to stop rendering.
15. `powerPolicy=benchmark` is allowed but emits a diagnostic and must not be shipped.
16. `resizeMode` is `live`, `deferred`, or `adaptive`; debounce/recreate delays are
    `0..1000 ms`.
17. `maxPendingResizes` is `1..16`; excess resize events are coalesced, never queued unbounded.
18. `asyncWorkerThreads=0` means auto; `asyncIoThreads >= 1`.
19. `asyncQueueCapacity` is `64..1048576`; overflow applies backpressure/cancellation, never
    unbounded growth.
20. `asyncMainThreadBudgetMs` is `0..16`; completions beyond the budget defer to the next tick.
21. `viewTransitionMaxMb` is `0..4096`. The size checked is 2 x width x height x 4 bytes of the window in pixels.
22. The glass keys are `0`-valued or in range; `0` bounds the cost (no blur radius, no pooled
    targets, no full-resolution backdrop) and is never an error. They never disable `backdrop-filter`
    as a fallback: the limits only cap radius, resolution and target count ([`glass-v1.md`](glass-v1.md)
    section 8).

## 5. Semantics

### 5.1 Simulation vs present

- `fixedTimestepHz` controls simulation.
- `maxFps`, `vsync`, `dynamicRefreshRate`, and `framePacing` control presentation.
- `maxFps` never changes simulation behavior.
- `timeScale` is a runtime API (`Time::SetTimeScale`), not a config field; `0` pauses.

### 5.2 `maxFps` and vsync

Effective present rate:

```text
if maxFps == 0: rate = refresh (or VRR content rate)
else:           rate = min(maxFps, refresh)
```

When `vsync=on`, a cap below the refresh rate uses a refresh divisor when one exists (the cap equals
the refresh rate divided by an integer); otherwise the pacer uses deadlines and reports jitter.

### 5.3 Dynamic refresh rate

- `off`: fixed/preferred refresh; no VRR negotiation.
- `auto`: use VRR when the platform/display supports it; otherwise preferred/desktop refresh.
- `preferred`: request `preferredRefreshRate` when supported; otherwise fall back to `auto`.

VRR never overrides `maxFps`; a non-zero cap still applies.

### 5.4 Dirty rendering

- `auto`: dirty style/layout/paint/render plus damage when partial redraw is safe, as defined in
  [`dirty-rendering.md`](../design/dirty-rendering.md) section 6.2.
- `on`: always use dirty paths (for profiling/validation).
- `off`: full rebuild/redraw every frame (debug/regression comparison).

`damageRects` is a separate switch. Even with `dirtyRendering=on`, the renderer may full-redraw
when damage is unsafe or above `fullRedrawThreshold`.

`cullDraws` is a third, independent switch and the last stage of the same story, in two halves of one
concept ("CPU culling"): the paint pass skips nodes whose painted reach cannot touch the redraw plan
([`dirty-rendering.md`](../design/dirty-rendering.md) section 6.8), and the renderer drops a quad whose
transformed bounds cannot touch the active scissor or the damage bounding box before it is staged
(section 6.4). Both only remove work the clip and the GPU scissor would have discarded, so `false`
(every node painted, every quad staged) is the reference for a pixel-identical, full-work comparison,
never a different picture; it is not a performance policy and does not affect invariants in section 1.

### 5.5 Deterministic mode

In deterministic mode:

- simulate a fixed step count; no wall clock;
- force offscreen rendering; ignore present modes;
- fix viewport, DPI, and refresh inputs;
- disable interpolation if the golden mode requires it (which golden modes require it is not
  specified here; see [`golden-tests-v1.md`](golden-tests-v1.md));
- record/consume an input script.

### 5.6 Power policy

`powerPolicy` is a preset applied at load time; explicit fields in the same object override it.

| Policy | Present default | Dirty default | Adaptive | Notes |
|---|---|---|---|---|
| `adaptive` | on-demand, `maxFps=0` | on | on | normal apps; idle when static |
| `power-save` | on-demand, `maxFps=30` | on | aggressive | battery/kiosk |
| `balanced` | on-demand, `maxFps=60` | on | moderate | desktop apps |
| `performance` | continuous, `maxFps=0` | on | off | live dashboards/video |
| `benchmark` | uncapped, full redraw | off | off | diagnostics only |

- `adaptive` is the default and is the recommended policy for application UIs.
- `performance` may render continuously but still honors dirty work and explicit caps.
- `benchmark` must be reported in logs and is rejected for release packaging by tooling.
- A policy must never silently change simulation dt or correctness.
- Hardware utilization is controlled by work (dirty/damage/scale/effects/present rate), not by a
  "GPU utilization %" target. See [`performance.md`](../design/performance.md).

### 5.7 Adaptive quality

When `adaptiveQuality=true` and a frame budget is missed:

1. reduce optional effects (blur/large shadows/extra AA),
2. lower `renderScale` toward `minRenderScale`,
3. lower the present cap to the next refresh divisor,
4. pause non-essential animations,
5. report the downgrade.

Use hysteresis/cooldown; never oscillate every frame. Never skip correctness, dirty
invalidation, or input responsiveness. All changes are visible in metrics.

### 5.8 Idle, occluded, and background behavior

- **Static:** no presents, no GPU submissions, no animation ticks after settling.
- **Input:** wakes exactly the frame(s) needed, then idles again.
- **Occluded/minimized:** `pauseWhenOccluded=true` stops rendering and active animations;
  restoring marks the target dirty and renders one frame.
- **Unfocused but visible:** `pauseWhenUnfocused=true` stops rendering; otherwise
  `backgroundMaxFps` caps it (`0` = use `maxFps`).
- **VRR:** do not present empty frames to keep VRR alive; idle between real frames.

### 5.9 Resize and DPI

- `resizeMode` is infrastructure policy; styles/animations never branch on it.
- Resize events are coalesced to the latest size, consumed at a frame boundary, then
  style environment -> style -> layout -> paint -> target -> render.
- Keep the old swapchain/target until the new one is ready and in-flight frames retire.
- `resizeDebounceMs`/`swapchainRecreateDelayMs` tune live resize; they do not change layout
  semantics.
- Zero-size/minimized skips target creation; restore marks the root dirty and renders one frame.
- OS event mapping, display capabilities, and fold posture/hinge/occlusion are in
  [`os-events-v1.md`](os-events-v1.md).
- See [`window-resize.md`](../design/window-resize.md).

### 5.10 Async completions

- `asyncWorkerThreads=0` means auto; `asyncIoThreads` are for blocking I/O.
- Queues are bounded (`asyncQueueCapacity`); overflow applies backpressure/cancellation.
- Completions are drained at tick boundaries on the main thread with
  `asyncMainThreadBudgetMs`; excess defers to the next tick.
- No blocking UI waits: GPU fence/acquire/present and I/O use async events/state machines.
- `asyncTraceTasks` enables task spans/latency in diagnostics.
- See [`async.md`](../design/async.md).

### 5.11 Glass limits and `glass_ms`

- `glassMaxBlurRadius`, `glassMaxBackdropArea` and `glassMaxBlurTargets` bound the cost and never
  disable the effect ([`glass-v1.md`](glass-v1.md) section 8). The paint pass clamps the emitted
  sigma and the renderer clamps again with the same limits (`Batched2DConfig::glass`), so a caller
  cannot blur past the damage region the sigma produced.
- `glassMaxBlurTargets=0` disables the offscreen pool: a frame with a glass node then paints the
  node without the effect and counts it (`GlassPaintStats::unsupported`), instead of growing.
- `glass_ms` (issue #244, pinned 2026-11-14) is the **CPU time the frame spent recording its glass
  work** - region plan, region copy, the two blur pass records and the composite record, summed over
  the frame's backdrop draws - and is 0 on a frame with none. It is deliberately not a GPU interval:
  `gpu_frame_time_ms` is the frame-level GPU signal, the blur shares the frame's submission, and a
  per-node interval would need a query pool per glass node. The CPU benchmark (#241) measures the
  same quantity at scene level, so its `max_glass_paint_ms` and `glass_ms` are comparable.
  `glass_backdrop_count` is the number of backdrop draws the frame emitted, from `GlassPaintStats`
  (`draws` + `unsupported`). Both are fields of `runtime::FrameDiagnosticsSample`; the sample's
  production on a driver frame is the remaining frame-diagnostics wiring
  ([`glass-v1.md`](glass-v1.md) section 8.1).

## 6. C++ API mirror

```cpp
namespace tessera {

enum class VsyncMode { Off, On, Adaptive, Mailbox };
enum class RefreshMode { Off, Auto, Preferred };
enum class FramePacing { Auto, Smooth, LowLatency, PowerSave };
enum class DirtyMode { Auto, On, Off };
enum class PowerPolicy { Adaptive, PowerSave, Balanced, Performance, Benchmark };
enum class ResizeMode { Live, Deferred, Adaptive };

struct RuntimeConfig {
    double fixed_timestep_hz = 60.0;
    std::uint32_t max_fps = 0;
    VsyncMode vsync = VsyncMode::On;
    RefreshMode dynamic_refresh_rate = RefreshMode::Auto;
    std::uint32_t preferred_refresh_rate = 0;
    FramePacing frame_pacing = FramePacing::Auto;
    std::uint32_t latency_frames = 2;
    bool allow_tearing = false;
    double max_frame_delta_ms = 250.0;
    std::uint32_t max_updates_per_frame = 5;
    float render_scale = 1.0f;
    bool render_on_demand = true;
    PowerPolicy power_policy = PowerPolicy::Adaptive;
    bool adaptive_quality = true;
    float min_render_scale = 0.6f;
    double frame_budget_ms = 0.0;
    bool pause_when_occluded = true;
    bool pause_when_unfocused = false;
    std::uint32_t background_max_fps = 0;
    ResizeMode resize_mode = ResizeMode::Adaptive;
    double resize_debounce_ms = 16.0;
    double swapchain_recreate_delay_ms = 16.0;
    std::uint32_t max_pending_resizes = 1;
    std::uint32_t async_worker_threads = 0;
    std::uint32_t async_io_threads = 1;
    std::uint32_t async_queue_capacity = 4096;
    double async_main_thread_budget_ms = 2.0;
    bool async_trace_tasks = false;
    DirtyMode dirty_rendering = DirtyMode::Auto;
    bool damage_rects = true;
    std::uint32_t max_damage_rects = 16;
    float full_redraw_threshold = 0.6f;
    std::uint32_t layer_cache_budget_mb = 64;
    std::uint32_t draw_list_cache_budget_mb = 32;
    std::uint32_t view_transition_max_mb = 64;
    std::uint32_t gpu_frames_in_flight = 2;
    bool animation_interpolation = true;
    float interpolation_epsilon_px = 0.0625f;
    bool deterministic = false;
};

}
```

### 6.1 Loader

[`include/tessera/runtime/config.hpp`](../../include/tessera/runtime/config.hpp) and
[`src/runtime/config.cpp`](../../src/runtime/config.cpp) implement the mirror above. The loader
takes the **whole** `tessera.json` text and reads its optional `runtime` member; an absent member,
`"runtime": null` and `{}` all yield the section 3 defaults. Only a `std::string_view` overload is
exposed (no harness JSON type): `tessera_runtime` sits below the harness in the link graph.

```cpp
namespace tessera {

enum class RuntimeConfigErrorCode {
    MalformedJson, // not JSON, duplicate key, invalid UTF-8/escape, nesting too deep
    InvalidType,   // wrong JSON type, including an integer field written as `60.0` or `1e2`
    InvalidValue,  // enum string outside the documented set (message lists the set)
    OutOfRange,    // outside a range the table does not clamp
    NonFinite,     // NaN/+-inf, including a literal that overflows double (`1e400`)
    CrossField,    // minRenderScale > renderScale
    UnknownField,  // a key that is not a runtime-config field (section 4 rule 11)
};

struct RuntimeConfigError {
    RuntimeConfigErrorCode code;
    std::string field;   // JSON key; empty for a document-level error
    std::string message; // names the field, the allowed enum values, or both cross-field keys
    std::size_t offset;  // byte offset of the offending value or syntax error
};

std::expected<RuntimeConfig, RuntimeConfigError>
parse_runtime_config(std::string_view project_json);

}
```

Rules applied by the loader:

- **Clamp vs error.** Exactly two fields clamp, matching the table's own wording: `renderScale`
  (`0.25..4.0`, section 4 rule 7) and `layoutObservationMaxRounds` (`1..16`, "Out-of-range values
  clamp"). Every other range is an error: where the table gives no clamp rule, the loader rejects
  rather than clamps. `preferredRefreshRate` accepts `0` or `24..1000` and rejects `1..23`.
- **Integer strictness.** An `integer` field needs a JSON integer literal; `60.0` and `1e2` are
  `InvalidType`, because the table types them as integers.
- **Cross-field.** `minRenderScale <= renderScale` is checked after clamping, so `renderScale=10,
  minRenderScale=1` is valid (10 clamps to 4) while an inverted pair is a `CrossField` error naming
  both keys; lowering `renderScale` below the default `minRenderScale=0.6` alone is also an error.
- **Non-finite.** A number that is not finite (`1e400`, `-1e400`) is `NonFinite`. JSON has no
  `NaN`/`inf` spelling, so those tokens are `MalformedJson`.
- **Unknown keys** in the `runtime` object are an `UnknownField` error (section 4 rule 11: strict
  schema), naming the first unknown key in document order. There is no tolerant mode: a project file
  written for a newer runtime must be read by that newer runtime, and a typo is never ignored.
- **Determinism.** The first error in table order wins (unknown keys are checked first, in document
  order), no clock/RNG/locale is consulted, and the returned `RuntimeConfig` owns no allocation.
  The loader prints nothing; diagnostics are values.

Section 6's code block above omits `layoutObservationMaxRounds`, which section 3 and
[`layout-observation.md`](../design/layout-observation.md) section 5.3 define; the header includes
it with default `4`. This is model-only unless the key appears in section 6.2.

### 6.2 Consumed keys (wiring status)

The loader lands first; consumers wire one key at a time. The keys below reach runtime code today,
most of them through the pure mapping layer `src/app/window_config.hpp`:

| Key | Consumer | Effect |
|---|---|---|
| `animationInterpolation` | `FramePipelineConfig::interpolation` | `false`: the pipeline never creates an `InterpolationPaintView`, so paint uses the authoritative scene/style state instead of blending the previous and current tick samples. Default `true`. |
| `interpolationEpsilonPx` | `FramePipelineConfig::interpolation_epsilon_px` | Duplicate-present suppression for interpolated transforms: a painted corner must move at least this many device pixels since the last frame that damaged it. `0` keeps every interpolated box in damage. |
| `pauseWhenOccluded` | `WindowPausePolicy` (`pause_when_occluded`, `pause_when_minimized`) | `false`: an occluded or minimized window keeps rendering; `true` (default) pauses both. Focus/blur is never part of the policy. |
| `adaptiveQuality`, `powerPolicy`, `renderScale`, `minRenderScale`, `frameBudgetMs` | `AdaptiveQualityPolicy` -> the controller in [`src/runtime/adaptive_quality.hpp`](../../src/runtime/adaptive_quality.hpp) -> the render target sized by [`src/ui/scale/render_target_extent.hpp`](../../include/tessera/ui/scale/render_target_extent.hpp) and the present cap of [`src/runtime/present_cap.hpp`](../../src/runtime/present_cap.hpp) | The deterministic decision layer of [`performance.md`](../design/performance.md) section 6.1 plus its step-2 render-target consumer and its step-3 present cap. `powerPolicy` is consumed only as the `benchmark` disable bit (the preset's present/dirty defaults stay unwired). |
| `glassMaxBlurRadius`, `glassMaxBackdropArea` | `FramePipelineConfig::glass` -> `paint::PaintContext::glass` (paint pass) and `Batched2DConfig::glass` (renderer) | The paint pass clamps the emitted blur sigma and chooses half resolution from the same `rendering::gpu::GlassLimits`; the resolved sigma also lands on `Node::set_glass_blur_sigma` for the 3 sigma damage dependency ([`glass-v1.md`](glass-v1.md) section 7). The renderer re-clamps with the same limits before planning the region, so the copy cannot be smaller than the blur's reach. Both default to the values above, so an unset config paints the documented defaults. |
| `glassMaxBlurTargets` | `Batched2DConfig::max_offscreen_targets` | The bounded offscreen target pool of the render-pass seam (a cap on peak live targets); `0` disables it. It is read where the window creates the renderer, next to the two glass pipelines ([`offscreen-layers.md`](../design/gpu/offscreen-layers.md) section 5.1). |
| `offscreenMaxMb`, `offscreenIdleSeconds` | `Batched2DConfig::max_offscreen_bytes`, the window idle trim | Read once where the window creates the renderer and starts its driver (`window_offscreen_max_bytes` in [`window_config.cpp`](../../src/app/window_config.cpp)). There is no live reload: a changed value takes effect for the next window, which keeps the pool and its in-flight targets consistent. |
| `cullDraws` | `FramePipelineConfig::cull_paint` (paint pass) and `Batched2DConfig::cull_draws` (renderer) | One "CPU culling" key for both stages. The pipeline hands the paint pass the redraw plan's scissor bounding box, and the pass skips nodes, and clip-bounded subtrees, that cannot reach it ([`dirty-rendering.md`](../design/dirty-rendering.md) section 6.8); the renderer drops quads outside the scissor and the damage bounding box (section 6.4). `false` paints every node and stages every quad, for a pixel-identical full-work comparison. `cull_paint` is read where the window builds the pipeline config ([`window_config.cpp`](../../src/app/window_config.cpp)); `cull_draws` where it creates the renderer, like the glass limits. |

The adaptive-quality keys reach the **render target** and the **present cap**. The host feeds the
controller one observed frame time per presented frame, reports its decision in
`runtime::FrameDiagnostics`, and the window driver renders the scene into a target whose extent is
the presented (physical) extent times the decision, rounded down per axis with a minimum of 1:

- `renderScale` moves **only** that target extent. The window, the swapchain, the layout and the
  glyph atlas keep their size; the device scale (the monitor-derived ladder value of
  [`window-resize.md`](../design/window-resize.md) section 2.3) is not an input, so text is never
  re-rasterized for a quality change.
- The present resamples the smaller target up to the window physical size with a filtered blit, in
  the same submission as the paint. A scale change applies at the next frame boundary and does not
  recreate the swapchain; at `renderScale` 1.0 the target extent equals the presented extent, so
  the frame is byte-identical to today. Diagnostics: `WindowFrameStats::render_scale`,
  `target_extent`, `present_extent`, `scaled_frames`, `scale_fallbacks`.

**Step 3, the present cap.** Each downgrade lowers the cap to the next refresh divisor below the
previous step's effective rate (`refresh/2`, `refresh/3`, ...), never below the 10 Hz floor; an
upgrade restores the previous divisor. The rule is pure in
[`src/runtime/present_cap.hpp`](../../src/runtime/present_cap.hpp): step 0 keeps `maxFps`, which is
a hard ceiling, and a cap already on a divisor moves to the next one; `FramePacer::update()`
applies it at the next frame boundary with no blocking wait or swapchain recreation. Diagnostics:
`WindowFrameStats::present_cap_hz`, `present_interval_seconds`, `present_cap_changes`. Its divisor
base is `Platform::displays()` (per-display refresh), validated by the pure
[`refresh_rate.hpp`](../../include/tessera/hal/refresh_rate.hpp): Windows reads the current mode of
the window's monitor (`MonitorFromWindow`/`GetMonitorInfoW`/`EnumDisplaySettingsExW`), Linux/X11 the
active RandR CRTC mode when the extension is present (unknown otherwise or without mode timing, as
on Xvfb), other platforms unknown. 0 = unknown (a failed query, non-finite, or outside 1..1000 Hz),
never a guess and never a throw. `WindowHost` reads it once at creation into
`WindowOptions::refresh_hz` (an explicit non-zero value wins); with no refresh the cap stays at
`maxFps` and the pacer keeps deadline pacing (section 5.2).

`adaptiveQuality=false` or `minRenderScale == renderScale` leaves the target at `renderScale` and
the cap at `maxFps` forever; `renderScale` above 1.0 renders a larger target, clamped by the field
range and the RHI extent ceiling. `WindowOptions::runtime` is the single entry point (default
`RuntimeConfig{}`); every key not mapped above is still unwired.

## 7. Platform support

| Capability | Windows | Linux/X11 | Linux/Wayland | Android | macOS |
|---|---|---|---|---|---|
| `maxFps` cap | yes (waitable swapchain / timer) | yes | yes (frame callbacks) | not specified | not specified |
| `vsync` modes | flip model | Present ext / driver | compositor | not specified | not specified |
| tearing | `ALLOW_TEARING` | driver/extension | compositor | not specified | not specified |
| dynamic refresh/VRR | OS/driver | driver/compositor | compositor | not specified | not specified |
| damage rects | DXGI dirty rects | Present damage | surface damage | not specified | not specified |
| resize/DPI/occlusion | `WM_SIZE`/`WM_DPICHANGED` | `ConfigureNotify`/RandR | `xdg configure`/`ack` | not specified | not specified |
| fold/posture | no standard hinge API | no standard hinge API | compositor-specific | Jetpack WindowManager | no mainstream foldable |
| async scheduler | portable C++23 | portable | portable | portable | portable |

"not specified" in the Android and macOS columns means no behavior has been decided yet (Android
is in Big Step F and macOS follows [ADR-010](../../decisions/ADR-010-macos-via-moltenvk-deferred.md);
both in [`AGENTS.md`](../../AGENTS.md#big-steps-group-work-dont-micro-step)). The Adaptive column of
section 5.6 (`moderate`, `aggressive`) is likewise not quantified in any spec.

Missing capability -> documented fallback, never a crash. The selected mode is reported in the
diagnostics/metrics.

## 8. Defaults rationale

- `fixedTimestepHz=60`: deterministic baseline for goldens and animations.
- `maxFps=0`: uncapped lets the platform/vsync decide; avoids fighting VRR.
- `vsync=on`: stable first-run behavior, no tearing.
- `dynamicRefreshRate=auto`: use VRR when available, fall back safely.
- `dirtyRendering=auto`: optimize by default, but correctness-first fallbacks.
- `gpuFramesInFlight=2`: enough overlap for smooth input latency without deep queues.
- `renderOnDemand=true`: static scenes idle; active animations/data streams are wake sources and
  still render every tick. Continuous video/benchmark modes opt out explicitly.
- `powerPolicy=adaptive`: on-demand + dirty + adaptive quality; the safe default for apps.
- `adaptiveQuality=true`: recover from frame-budget misses without application code.
- `pauseWhenOccluded=true`: no GPU work when the window is hidden/minimized.
- `backgroundMaxFps=0`: use `maxFps` when unfocused but visible; opt into throttling explicitly.
- `frameBudgetMs=0`: derive the budget from the effective present rate.
- `resizeMode=adaptive`: live for small changes, defer/throttle large or slow frames.
- `maxPendingResizes=1`: resize storms coalesce to the latest size, never an unbounded queue.
- `asyncWorkerThreads=0`: auto; `asyncIoThreads=1`; task/completion queues are bounded.
- `asyncMainThreadBudgetMs=2`: completion floods cannot stall input or rendering.
- `asyncTraceTasks=false`: task tracing is a diagnostic/debug cost, not a default.

## 9. Interaction with `project-config-v1.md`

- `window` defines initial size/DPI/title; `runtime` defines pacing/presentation.
- `dev` may add an overlay and hot-reload; it must not change runtime semantics.
- `build` may change `renderScale` only through presets, not silently.
- `deterministic` is forced by `tessera test`/golden runs regardless of the project file.

### 9.1 Examples

Worked configurations — a 144 Hz VRR dashboard, a 60 Hz low-latency tool UI, a 120 Hz cap on a
144 Hz display, a power-save kiosk, benchmark mode, and the frame-cap outcome table — live in
[`runtime-config-examples.md`](../guides/runtime-config-examples.md). They are illustrative and
add no rules; the normative text stays in this file.

## 10. Metrics exposed

At minimum:

- `effective_fps`, `refresh_hz`, `vrr_active`, `present_mode`
- `frame_time_ms`, `update_time_ms`, `paint_time_ms`, `render_time_ms`, `present_wait_ms`
- `gpu_frame_time_ms` (when `diagnostics.gpuTimestamps=true`), `idle_time_ms`
- `steps_this_frame`, `dropped_steps`, `missed_deadlines`
- `power_policy`, `adaptive_scale`, `quality_level`
- `resize_mode`, `resize_sequence`, `pending_resizes`, `swapchain_generation`
- `display_count`, `display_id`, `display_refresh_hz`, `hdr_active`, `color_gamut`
- `fold_state`, `fold_orientation`, `fold_occlusion`, `hinge_bounds`
- `safe_area`, `work_area`, `multi_window`, `picture_in_picture`
- `async_tasks`, `async_queue_depth`, `async_main_thread_latency_ms`
- `dirty_style_nodes`, `dirty_layout_nodes`, `dirty_paint_nodes`
- `draw_calls`, `vertices`, `damage_area_ratio`, `full_redraw_reason`
- `glass_ms`, `glass_backdrop_count` (CPU record time and backdrop draws of the frame,
  [`glass-v1.md`](glass-v1.md) section 8.1)

## 11. Open questions

- Whether `renderScale` should be per-monitor.
- Default `maxFps` for battery-powered devices (possibly a platform profile).
- VRR min/max refresh querying and content-rate hints.
- Power-save policy when the window is occluded/minimized.
- Multi-window refresh/VRR independence. **Decided** (issue #228,
  [multi-window.md](../design/multi-window.md) section 5): the `FramePacer` is app-scoped, so one
  app presents at one rate. The first window seeds the pacer from its own `maxFps`/`refreshHz` and a
  later window adopts the group's existing rate instead of resetting it. A per-window cap is not a
  V1 feature; the remaining question is whether a window on a *different-refresh* monitor should be
  able to opt out of the app rate.
