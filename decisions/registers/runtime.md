# Runtime decision register

One living entry point for runtime decisions. [decisions/README.md](../README.md) holds the
ADR index, metadata schema and status rules; the [register index](README.md) links every
area. The generated block lists every ADR whose metadata `Area` is `runtime`, grouped by status,
with supersede/amend links already resolved (do not chain-walk superseded decisions). The
block is maintained by `python3 -B scripts/gen_adr_index.py --write` and checked by the
`decisions` gate; never edit it by hand.

<!-- generated:register-decisions:start -->
### In force

- [ADR-017](../ADR-017-input-and-fixed-step-runtime.md) — Input handler and fixed-step runtime loop — **Implemented**.
- [ADR-018](../ADR-018-dirty-rendering-and-frame-pacing.md) — Dirty rendering, frame pacing, and display refresh — **Implemented** (amended by ADR-083, ADR-087, ADR-089, ADR-146).
- [ADR-019](../ADR-019-power-aware-runtime.md) — Power-aware runtime defaults; no full-load game loop — **Implemented**.
- [ADR-021](../ADR-021-async-runtime.md) — Async/await runtime; never block the UI thread — **Implemented** (amended by ADR-147).
- [ADR-022](../ADR-022-diagnostics-and-profiling.md) — Structured diagnostics, tracing, and profiling — **Implemented**.
- [ADR-025](../ADR-025-error-boundaries.md) — Error boundaries and exception isolation — **Implemented** (amends ADR-007).
- [ADR-069](../ADR-069-awaitable-declares-no-resume.md) — An awaitable declares when its frame will never resume — **Implemented**.
- [ADR-070](../ADR-070-frame-arena-not-pmr.md) — A custom frame arena, not `std::pmr` — **Implemented**.
- [ADR-086](../ADR-086-symbols-not-strings.md) — Identifiers are symbols, not strings, in the production runtime — **Accepted** (amends ADR-024, ADR-040).
- [ADR-091](../ADR-091-in-app-drag-and-drop.md) — In-app drag and drop is Tessera-native; the OS is used only at the edge — **Accepted**.
- [ADR-095](../ADR-095-park-removed-list-rows.md) — A keyed list parks the rows it removes and revives them when the key returns — **Implemented**.
- [ADR-102](../ADR-102-compute-and-device-dataflow-services.md) — Device and compute apps are C++ services with bounded dataflow; frames reach the UI as handles, never as TSX values — **Accepted**.
- [ADR-104](../ADR-104-timers-and-async-in-effects.md) — Timers and async work inside `useEffect` — **Implemented**.
- [ADR-120](../ADR-120-build-time-names-and-style-tables.md) — Build-time names and constexpr style tables — **Accepted**.
- [ADR-123](../ADR-123-interaction-cost-independent-of-off-screen-rows.md) — Interaction cost does not depend on the rows outside the scrollport — **Implemented**.
- [ADR-125](../ADR-125-born-parked-rows.md) — Rows that start outside the window are born parked — **Implemented** (amends ADR-087).
- [ADR-147](../ADR-147-disk-saturation-io-lanes-and-bounded-shutdown.md) — Responsiveness under disk saturation: bounded shutdown, cancellable I/O and I/O lanes — **Accepted** (amends ADR-021).

### Proposed

- [ADR-087](../ADR-087-dormant-subtrees-and-windowing.md) — Dormant subtrees and automatically windowed lists — **Proposed** (amends ADR-018, ADR-080; amended by ADR-125).
- [ADR-089](../ADR-089-structure-journal.md) — A structure journal replaces the process-wide structure epoch — **Proposed** (amends ADR-018).
- [ADR-094](../ADR-094-fluent-cpp-view-builder.md) — A fluent C++ view builder over `ui::Node` — **Proposed**.
<!-- generated:register-decisions:end -->

## Open questions and recorded decisions

The entries below are the `Open questions` sections of the runtime specs and design notes,
copied from the old repo-wide register. `_resolved_` marks a recorded V1 decision;
`_DEFERRED_` marks a decision that waits on the stated trigger; `_superseded_` points at a
later ADR. Answer the question in its source document first, then update its entry here in
the same change, or record an ADR and link both places.

**[`docs/design/dirty-rendering.md`](../../docs/design/dirty-rendering.md#12-open-questions)**

- ***design/dirty-rendering.md#1** — V1 supports render-side damage with full-frame present only; no per-platform or per-compositor damage-rect path is required or implemented. _resolved; D4 + ADR-018 §4: damage is render-work reduction; the present path stays the correctness baseline._
- **design/dirty-rendering.md#2** — Promotion only for nodes marked layer-worthy or matching the §5.2 heuristic, bounded by `layerCacheBudgetMb`; demotion on eviction, never automatically mid-frame. _resolved; dirty-rendering.md §5.1/§5.2; ADR-018 §3 requires bounded, evictable caches, so no unbounded auto-promotion._
- **design/dirty-rendering.md#3** — Keep paint and draw-list build single-threaded on the UI thread through V1; no worker recording in the frame loop. _DEFERRED; Deferred until measurement: trigger is `paint_time_ms` above ~4 ms or 30% of `frameBudgetMs` at 10k nodes on reference hardware._
- **design/dirty-rendering.md#4** — Occlusion stays window-level (`pauseWhenOccluded`); no per-node occlusion queries or scene-graph culling in V1 - damage, batching and layers bound the cost. _resolved; ADR-019 §4/§5 pauses at window level; ADR-018 §6 culls by damage, so per-node occlusion has no V1 budget case._
- **design/dirty-rendering.md#5** — One budget set for every platform: `layerCacheBudgetMb=64` and `drawListCacheBudgetMb=32`; no desktop/embedded split in V1. _resolved; runtime-config-v1 owns these keys and defaults; buffer-config-v1 fixes the schema, so no device-class profile exists._

**[`docs/design/performance.md`](../../docs/design/performance.md#10-open-questions)**

- **design/performance.md#1** — No per-platform or battery-state override: `backgroundMaxFps=0` (meaning `maxFps`) everywhere; an app opts into throttling explicitly. _resolved; runtime-config-v1 sets `0` = use `maxFps`; doc-contradiction-resolutions-v1 #6 keeps one default for all platforms._
- **design/performance.md#2** — V1 runtime ignores thermal/power-source signals; `PowerState` stays a HAL/diagnostics input for apps, and adaptive quality reacts to missed deadlines only. _resolved; ADR-019 §7: budgets, not utilization; hal.md exposes `PowerState`, but no V1 policy consumes it._
- ***design/performance.md#3** — One `renderScale` per window in V1, recomputed when the window's monitor/DPI changes; per-monitor scale is not implemented. _resolved; ADR-020 §9 re-queries DPI today; per-monitor scale stays deferred behind the same trigger (multi-window/multi-display rendering scheduled, or a mixed-DPI app). Implemented as `ui/scale/window_render_scale.hpp` (`WindowRenderScale`: derived from `hal::WindowMetrics`, recomputed only on a `dpi_scale` change or `notify_display_change()`, revision advances only when the quantized step changes); test `scale_state`._
- **design/performance.md#4** — Adaptive quality is capped at effects, `renderScale` down to `minRenderScale=0.6`, present divisor and non-essential animations; hysteresis plus cooldown, never layout/text metrics. _resolved; ADR-019 §8 fixes the ladder and requires recovery without visual regression; runtime-config-v1 bounds the values._
- **design/performance.md#5** — Deterministic scenes in `tests/benchmarks/` measuring stage counters, opt-in CTest label, checked-in baseline JSON with tolerance; no wall-clock CI gate in V1. _resolved; docs/guides/testing.md §7 (opt-in, stage counters, no noisy wall-clock gates) + ADR-019 follow-up asking for scenes and budgets._

**[`docs/design/game-loop.md`](../../docs/design/game-loop.md#12-open-questions)**

- **design/game-loop.md#1** — V1 treats VRR as unavailable: fixed refresh with FIFO/FIFO_RELAXED; `auto` falls back and logs the assumption. Trigger: the platform VRR/partial-present capability slice (DXGI/RandR query first). _DEFERRED; rendering-production-plan.md D4 parks VRR/partial present; game-loop section 6's 60 Hz fallback covers V1._
- ***design/game-loop.md#2** — V1 interpolates only paint-time visual state (transform, opacity, color) between ticks; layout boxes and text advances stay discrete per tick. _resolved; game-loop section 3.1 and animationInterpolation (runtime-config); ADR-018 keeps scene bounds authoritative, avoiding render-rate relayout and hit-test drift._ **Implemented:** `runtime::interpolation_alpha` (`fixed_step.*`) and the tick sample model (`include/tessera/ui/frame_interpolation.hpp`, `src/ui/frame/interpolation.cpp`: transform as a matrix around the box origin, opacity, color, background and the four border colors; layout/text declarations create no sample), applied through the `paint::PaintView` seam (`paint_pass.hpp`, `src/ui/frame/paint_view.cpp`) with `FramePipeline::tick(root, dt, alpha)` and `FramePipelineConfig::interpolation`; interpolated nodes' painted boxes are added to damage, interpolation never dirties layout and is never a wake source, and border colors are paint-only dirty (the wrong Layout classification was fixed); game-loop.md §3.1.1 records the contract. Tests: `fixed_step`, `frame_pipeline_style_sync`, `frame_pipeline_overflow`, `animation_pipeline`. Next: pass `RuntimeTick::alpha` from the runtime driver, feed spring overlays through the same capture path.
- **design/game-loop.md#3** — No render thread in V1: the UI thread records, one command buffer per frame slot reset only after that slot's timeline semaphore signals. _resolved; ADR-021 rule 3, game-loop sections 7/9, gpu/frames.md fence-gated slot reuse and gpu/rhi.md single-thread device access._
- **design/game-loop.md#4** — pauseWhenOccluded wins: hidden/minimized means zero frames and no animation ticks under every policy; power-save only lowers the visible cap and sleep slack. _resolved; ADR-019 rule 5 and runtime-config section 5.8; power-save presets (section 5.6) change visible pacing only._

**[`docs/design/async.md`](../../docs/design/async.md#10-open-questions)**

- **design/async.md#1** — Lazy Task stands (B2). V1 keeps default coroutine frames, one allocation per task; no frame pool until task churn is measured. _resolved; ADR-021 consequences flag frame cost; async.md section 2.1 bounds tasks; a pool is a measurement-driven optimization, not a V1 contract._
- **design/async.md#2** — Deferred: shaping stays synchronous through V1.1 planning. Trigger: shaping time above ~15% of the frame budget in text-heavy scenes. _DEFERRED; async.md sections 3/4 keep layout/shaping synchronous in V1; text.md caches shaped runs; ADR-021 rejects speculative offload._
- **design/async.md#3** — No render thread in V1: UI thread records, command buffers are per frame slot; a future render thread would own recording and receive resource creation. _resolved; ADR-021 decisions 3/6, async.md section 3; game-loop section 9 keeps scene and style UI-thread-owned._
- **design/async.md#4** — One queue with visible/layout/background priorities and a per-tick budget; prefetch is cancellable and holds no lock visible work needs. No priority inheritance. _resolved; async.md section 5 priority order plus runtime-config asyncMainThreadBudgetMs=2.0; ADR-021 rule 5._
- **design/async.md#5** — In-house: lazy Task<T> plus executors. No third-party structured-concurrency library; the fiber/coroutine framework was rejected for V1. _resolved; ADR-021 decision 1 and Alternatives; static linking/MIT and a small auditable core favor in-house._

**[`docs/design/input.md`](../../docs/design/input.md#14-open-questions)**

- **design/input.md#1** — V1 arena covers tap/double-tap/long-press/drag/swipe/pinch/rotate; custom elements consume via declared input categories (ADR-028). Wheel/edge-swipe and OS back gesture wait for B3. _resolved; input.md section 14 plus scroll-and-gestures-v1 sections 5.1/5.2; ADR-028 element input; platform edge/back policy belongs to the B3 shell._
- **design/input.md#2** — Already decided: actions are validated (node/role/state/epoch) and dispatched as UI-thread commands at the tick boundary, never from the bridge thread. _resolved; accessibility-v1 section 10.1 (Actions) and ADR-030; input.md keeps one tick-boundary path._
- **design/input.md#3** — Deferred: V1 ships no gamepad (no release named); pen pressure ships, tilt/barrel/orientation does not. Trigger: a product requirement or Big Step F mobile. _DEFERRED; input.md section 2 table and section 14; gamepad needs product input, pen tilt needs platform work outside V1._
- **design/input.md#4** — V1 leaves IME candidate windows OS-drawn and OS-styled; the framework only supplies the caret/composition rectangle, no custom candidate UI. _resolved; input.md section 8 is plumbing-only (no default insertion); custom candidate windows are app/platform work outside B2/B3._
- **design/input.md#5** — Timestamps come from the HAL steady clock at drain, converted to tick time; deterministic mode records simulated time. Event ordering uses source timestamps. _resolved; input.md sections 3/4 rules plus ADR-017; ManualClock keeps tests free of wall clock (ADR-009)._

**[`docs/design/diagnostics.md`](../../docs/design/diagnostics.md#14-open-questions)**

- **design/diagnostics.md#1** — Already decided: production profile is level=warn with file+ring sinks, 32 MiB per file and 3 rotations retained; info is the config default for dev/tools. _resolved; diagnostics-config-v1 section 5 Production example plus section 2 defaults; ADR-022 requires bounded, rotating sinks._
- **design/diagnostics.md#2** — Built-in recorder is canonical: RAII spans in a bounded ring exported to Chrome Trace JSON; Tracy/Perfetto stay optional adapters behind interfaces. _resolved; ADR-022 decision 3; diagnostics.md section 4; dependencies.md keeps them optional, preserving static linking._
- **design/diagnostics.md#3** — Lavapipe/CI use CPU timing: gpuTimestamps falls back to CPU frame time, reports once, and no golden or CI threshold reads GPU timings. _resolved; diagnostics-config-v1 section 3 rule 7 (fallback plus report); ADR-009 goldens must not depend on a real GPU._
- **design/diagnostics.md#4** — No bundled upload service: dumps stay local; upload is opt-in to an app-supplied endpoint behind CrashUploader, with the app owning policy. _resolved; crash-reporting-v1 sections 4/6 plus ADR-022 decisions 6/10 (opt-in, explicit endpoint); vendor choice is product._
- **design/diagnostics.md#5** — Overlay owns its region: it marks only its own rect dirty, or runs continuous in debug; never on by default in release. _resolved; diagnostics.md section 6 plus ADR-022 decision 5; overlay is drawn through the normal 2D renderer._

**[`docs/specs/diagnostics-config-v1.md`](../../docs/specs/diagnostics-config-v1.md#8-open-questions)**

- **specs/diagnostics-config-v1.md#1** — Already decided in this spec section 5: production is level=warn, 32 MiB per file, 3 rotations, file+ring sinks. _resolved; diagnostics-config-v1 sections 2/5 plus ADR-022 bounded sinks; no unbounded growth._
- **specs/diagnostics-config-v1.md#2** — Built-in recorder stays canonical (bounded spans to Chrome Trace JSON); Perfetto/Tracy are adapters selected by tracingSink/profilingBackend, never required. _resolved; ADR-022 decision 3 and section 7; diagnostics-config-v1 section 2 lists them as optional values._
- **specs/diagnostics-config-v1.md#3** — No bundled service: local dumps by default; opt-in upload to an app-supplied endpoint via CrashUploader, offline queue bounded and redacted. _resolved; crash-reporting-v1 sections 4/6 and ADR-022 decisions 6/10; privacy policy is owned by the app, not the framework._
- **specs/diagnostics-config-v1.md#4** — Overlay marks only its own rectangle dirty (or runs continuous in debug), so damage stays bounded; release builds default it off. _resolved; diagnostics.md section 6 and ADR-022 decision 5; overlay golden dashboard_overlay.png covers it._
- **specs/diagnostics-config-v1.md#5** — CI/lavapipe report no usable GPU timestamps: metrics fall back to CPU timing, one Info diagnostic, and CI never asserts GPU-time values. _resolved; diagnostics-config-v1 section 3 rule 7; ADR-009/ADR-022 keep goldens and CI independent of GPU timing._

**[`docs/specs/buffer-config-v1.md`](../../docs/specs/buffer-config-v1.md#11-open-questions)**

- **specs/buffer-config-v1.md#1** — Default-expose stagingRingBytes, glyphAtlasBytes, textureCacheBytes, virtualListPoolCap, virtualListOverscanPx; layer/draw-list budgets under Advanced. _resolved; buffer-config-v1 section 2 allowlist plus principle 8; vertex max, arena, readback and input queue stay hidden._
- **specs/buffer-config-v1.md#2** — Presets first (Low/Medium/High); raw numeric controls only in an Advanced section, for allowlisted ids with min/max/step. _resolved; buffer-config-v1 section 9 (prefer presets) and principle 8 (few knobs, good defaults)._
- **specs/buffer-config-v1.md#3** — GPU capacities apply through restartRenderer (new generation, old retired after in-flight frames); only CPU-side look-ahead is live. _resolved; buffer-config-v1 section 6 apply scopes plus ADR-020/ADR-021; principle 6 forbids hot-path reallocation._
- **specs/buffer-config-v1.md#4** — No per-platform caps in V1: one desktop table with the spec's 512 MiB budgetBytes. Trigger: Big Step F mobile bring-up or a device OOM report. _DEFERRED; Android/iOS are out of V1 (ADR-010, Big Step F); caps need device measurement, not guesses._
- **specs/buffer-config-v1.md#5** — No: per-category budgets stay developer-side (buffers/budgetBytes); the settings UI shows presets plus a total-memory estimate. _resolved; buffer-config-v1 section 9 (show an estimate, do not expose internals) plus principle 8._
- **specs/buffer-config-v1.md#6** — One versioned user-settings.json under the HAL app-data dir (Win LOCALAPPDATA, Linux XDG_CONFIG_HOME, platform prefs on mobile) via the services settings store. _resolved; buffer-config-v1 sections 4/8 plus the `services/storage.md` settings class; ADR-020 keeps OS paths in the HAL._
- **specs/buffer-config-v1.md#7** — Show the tunable's advisory powerImpact label (none/low/medium/high) plus static text; never estimate watts or GPU%. _resolved; buffer-config-v1 section 3 metadata plus performance.md sections 2/7 (no portable utilization signal)._

**[`docs/specs/runtime-config-v1.md`](../../docs/specs/runtime-config-v1.md#11-open-questions)**

- **specs/runtime-config-v1.md#1** — One window-level renderScale, re-clamped when DPI or monitor changes; no per-monitor overrides in V1. _resolved; runtime-config section 5.9 plus ADR-020 normalize DPI per window; performance.md still lists per-monitor scale as open._
- **specs/runtime-config-v1.md#2** — No auto battery probing: power-save is the battery profile (on-demand, maxFps=30), chosen explicitly by the app or OS package. _resolved; runtime-config sections 5.6/8 plus ADR-019 (no platform power probing in the loop); V1 scope discipline._
- **specs/runtime-config-v1.md#3** — Deferred: V1 queries no VRR range and sends no content-rate hint; auto behaves as fixed refresh. Trigger: the platform VRR/partial-present capability slice. _DEFERRED; rendering-production-plan D4 parks VRR capability APIs; game-loop section 6 fallback covers V1._
- **specs/runtime-config-v1.md#4** — pauseWhenOccluded wins: occluded/minimized means zero presents, submissions and animation ticks under every policy; power-save only throttles visible content. _resolved; runtime-config section 5.8 plus ADR-019 rule 5; power-save presets cannot add hidden work._
- **specs/runtime-config-v1.md#5** — Deferred: V1 ships single-window pacing; each window will own its pacer and refresh query when multi-window lands. Trigger: the multi-window/multi-display milestone. _DEFERRED; gpu/frames.md parks multi-window frame scheduling; rendering-production-plan parks multi-window/multi-display; not a V1 feature._

**[`docs/specs/virtualization-v1.md`](../../docs/specs/virtualization-v1.md#13-open-questions)**

- ***specs/virtualization-v1.md#1** — Unmeasured items estimate 32 px main size; a real measure replaces the estimate in the prefix sum and shifts only the suffix after that key, re-anchoring on (item_key, offset). _resolved; Spec section 4 already defines prefix sums plus refine-on-measure; 32 px matches the section 10 IR example estimateSize. Deterministic and no relayout of measured items._
- **specs/virtualization-v1.md#2** — Not in V1: grid is a fixed column count or fixed column width, row-major (section 4). Trigger: a product surface needs spans after the V1 DataGrid ships, with a new range-index design. _DEFERRED; Sections 1, 4 and 10 exclude span/masonry and IR v1 keeps VirtualGrid closed; spans would change the windowing index, not just layout._
- **specs/virtualization-v1.md#3** — Not in V1: a nested collection inside a realized row builds as a plain, non-virtual list. Trigger: a real screen needs it, with nested measure constraints and pool sharing designed first. _DEFERRED; Section 1 lists infinite nested virtualization as out of scope; nested measure constraints and pool sharing are undesigned._
- ***specs/virtualization-v1.md#4** — Item state lives in an explicit keyed store owned by the component and keyed by VirtualItemId; the data source stays a read-only model and recycled nodes hold no item state. _resolved; Section 2 requires state that survives scrolling to live outside recycled nodes; section 3 says build must not read recycled state, so the store is the only safe owner._
- **specs/virtualization-v1.md#5** — Recycle plain View-template items; rebuild items whose subtree contains a custom element or an IME/focus-owning control instead of recycling them. _resolved; Section 5 requires reuse to be indistinguishable from rebuild and forbids recycling captured, composing or animating items; custom elements are leaf-scoped (ADR-028)._
- **specs/virtualization-v1.md#6** — already decided: ir-v1.md node kinds VirtualList and VirtualGrid (spec section 10) are closed for V1; codegen emits collection construction/update calls. _resolved; The bullet itself records the answer and ir-v1 defines the node kinds; nothing remains to choose._
- **specs/virtualization-v1.md#7** — V1 supports one sticky header per section with its measured height; that height feeds the prefix index as its own row and clamps inside the container. Nested sticky stays out. _resolved; Section 1 allows headers but not nested sticky, and section 6 resolves sticky after offset changes; a measured header keeps anchor and prefix sums consistent._
- **specs/virtualization-v1.md#8** — The in-memory list is the source of record; paging is the app's job through async-data cursor/page results that append to it. The collection never pages itself in V1. _resolved; G-21 defers streaming/subscriptions and V1 keeps cursor/page (async-data section 8.1), so the collection stays free of transport and backpressure concerns._
- **specs/virtualization-v1.md#9** — already decided: section 7 - semantics expose set size and pos_in_set, and unrealized targets are realized, scrolled and focused on demand with bounded announcements. _resolved; Section 7 defines the virtual collection semantics; ADR-030 supplies the normative role/action matrix and announcement rate limits._
- **specs/virtualization-v1.md#10** — The anchor is (item_key, offset_within_item) on the logical axis; offset stays physical and non-negative and insert/remove re-applies the same anchor arithmetic after logical-to-physical mapping. _resolved; G-07 and section 4 map RTL at the API edge with non-negative start offsets, so one anchor rule avoids a second RTL code path._

**[`docs/specs/error-boundaries-v1.md`](../../docs/specs/error-boundaries-v1.md#10-open-questions)**

- **specs/error-boundaries-v1.md#1** — No: catchEvents defaults to true in every build type; strict debugging is opt-in per boundary through the prop. No build flag changes boundary semantics. _resolved; Section 4 fixes the default and ADR-025 forbids silent catch; build-dependent behavior would break the deterministic boundary matrix in section 9._
- ***specs/error-boundaries-v1.md#2** — Auto-retry stays off by default; when maxAutoRetries is above 0 use fixed backoff 250 ms doubling, capped at 4 s, max 5 attempts, then TESSERA_BOUNDARY_LOOP disables it. _resolved; Section 4 requires bounded and logged retries plus loop protection; backoff on the fixed-step clock keeps tests free of wall clock._
- **specs/error-boundaries-v1.md#3** — The root fallback is a minimal framework error surface (message, retry, copyable diagnostic id) with no telemetry; crash reporting is an opt-in onError reporter hook (ADR-031). _resolved; Section 7 forbids user-facing stack traces and telemetry is opt-in (ADR-022, ADR-031); the root handler is the last catch per section 1._
- **specs/error-boundaries-v1.md#4** — already decided: section 5 - V1 assumes exceptions are enabled, guards are boundary-scoped try/catch, and a no-exceptions build is unsupported and fails loudly. _resolved; Section 5 records the assumption and that arbitrary throws cannot be caught without exceptions; ADR-025 is written for exception-enabled builds._
- **specs/error-boundaries-v1.md#5** — already decided: section 1 - OOM/bad_alloc, stack overflow, abort/process and platform/GPU/device-loss go to the root handler; generated component throws go to the nearest boundary. _resolved; Section 1 not-caught list is normative and section 9 tests each case; error-model-v1 owns the value versus exception split._
- **specs/error-boundaries-v1.md#6** — already decided: section 6 - tasks return Result<T,Error>, carry the owning boundary generation, and report on the UI thread; a stale generation drops with a diagnostic. _resolved; Section 6 defines report-at-frame-boundary and the no-stale-callback rule; ADR-021 supplies the bounded completion queue._
- **specs/error-boundaries-v1.md#7** — Suspense stays rejected in V1: loading uses async-data placeholders and skeletons inside normal components. Trigger: suspense is ever admitted, which needs a component-model change plus an ADR. _DEFERRED; component-model-v1 section 8 rejects suspense and section 10 assigns no release; boundaries stay independent of loading._

**[`docs/specs/memory-model-v1.md`](../../docs/specs/memory-model-v1.md#12-open-questions)**

- **specs/memory-model-v1.md#1** — Keep the small custom arena/pool API; std::pmr may back arenas internally but never appears in public headers or component signatures. _resolved; Section 2 already allows pmr behind aliases and forbids exposing it; explicit arenas keep frame budgets countable and deterministic._
- **specs/memory-model-v1.md#2** — No per-platform tier tables in this spec: one budgetBytes key plus per-category shares in buffer-config-v1, and embedded devices clamp through the same key. _resolved; buffer-config-v1 makes the memory budget win and rejects or clamps overflow; its section 11 owns the numeric caps, so this spec must not fork a second table._
- **specs/memory-model-v1.md#3** — V1 always uploads through pooled staging buffers. Trigger: profiling shows upload bandwidth limiting a frame on a supported device, or the designer needs SharedArrayBuffer zero-copy. _DEFERRED; Section 4 mandates batched pooled staging and section 3 forbids resetting buffers in flight; zero-copy needs per-backend ownership rules inside the RHI seam._
- **specs/memory-model-v1.md#4** — The designer bridge stays versioned JSON over IPC. Trigger: Big Step D live-view latency or throughput measurement shows framing dominates. _DEFERRED; designer-protocol-v1 defines JSON messages only and ADR-024 keeps bridges out of the frame loop._
- **specs/memory-model-v1.md#5** — VMA suballocation plus per-category budgets only; no defragmentation pass in V1. Trigger: measured fragmentation or an allocation failure on a supported device, with validation-layer evidence. _DEFERRED; Section 4 mandates VMA and forbids raw vkAllocateMemory; a defrag pass needs frame-in-flight retirement rules that are not designed._
- **specs/memory-model-v1.md#6** — Counters are compiled in for all build types as cheap atomics and surface only through diagnostics/metrics sinks; release does no per-allocation logging. _resolved; ADR-022 requires diagnostics to be cheap when disabled, and section 9 metrics are the same counters behind that gate._

**[`docs/specs/resource-lifecycle-v1.md`](../../docs/specs/resource-lifecycle-v1.md#12-open-questions)**

- **specs/resource-lifecycle-v1.md#1** — Bootstrap/Font/Icon/Shader are bundled and hash-keyed, so cache-only; Image/Media are cache-first with network on miss; Data follows async-data network-first plus offline cache. _resolved; Sections 5 and 10 make cache hits I/O-free and cache-first the offline path, while async-data (G-20) owns query caching so payloads are never mirrored._
- **specs/resource-lifecycle-v1.md#2** — No separate resource disk cache in V1: bytes go through the optional encrypted async-data disk cache, LRU by bytes; the manager tracks only states, leases and budgets. _resolved; async-data section 8.1 owns cache format and encryption, and this spec's boundary section forbids storing the same payload twice._
- **specs/resource-lifecycle-v1.md#3** — V1 loads whole assets within its size caps and Streaming stays a declared policy with no protocol. Trigger: an asset class exceeds the caps or progressive decode is required (G-27 media package). _DEFERRED; resources.md section 2.1 caps files at 16 MiB and 8192 px and decodes whole files; section 3 keeps Streaming as a policy value only._
- **specs/resource-lifecycle-v1.md#4** — Under battery saver or power-save policy only route-intent preload runs, with 2 MiB per tick; otherwise 8 MiB per tick, both bounded by queue depth and cancellable. _resolved; Section 6 requires power-aware bounded preload, performance.md section 4 makes power-save reduce work, and ADR-019 forbids aggressive prefetch._
- **specs/resource-lifecycle-v1.md#5** — already decided: sections 4 and 6 - preload creates no lease, it only warms the cache; a real request still takes the lease and no weak-lease type is added. _resolved; Section 4 states preload is not a user-visible lease and section 6 that it never pins, so leases stay the only lifetime mechanism._
- **specs/resource-lifecycle-v1.md#6** — Route scope is explicit: a route declares its resource set, budgets are per route, and route exit unloads scoped entries that hold no lease. No global asset graph walk. _resolved; Section 7 already lists route exit as an unload trigger and section 8 lists route budgets; explicit scope avoids scanning the scene graph for owners._
- **specs/resource-lifecycle-v1.md#7** — One process, one ResourceManager, cache shared in-process by asset id across windows. Trigger: multi-window or multi-process support lands (cross-window ownership, G-08/Q-07). _DEFERRED; Overlays defers cross-window ownership for the same reason, and ADR-024 forbids per-frame IPC, so a shared cache needs a process model first._
