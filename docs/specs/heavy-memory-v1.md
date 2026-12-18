# Heavy memory v1: memory contract for developer-owned heavy services

Status: **Proposed** (spec); **sections 4, 5 and 7 implemented** — the declared-budget accounting
(`appfw::HeavyBudget` / `HeavyBudgetTracker`, `include/tessera/appfw/heavy_budget.hpp`), the section 5
counters snapshot, the pressure-sink registry (`appfw::PressureRegistry`,
`include/tessera/appfw/pressure_registry.hpp`), CapturePipeline wired onto both
(`appfw::CapturePressureHost`, `include/tessera/appfw/capture_pressure_host.hpp`), the automatic
pressure detector (`appfw::PressureDetector`, `include/tessera/appfw/pressure_detector.hpp`: OS
hint level -> the same `PressureLevel`, budget refusal -> High, repeated refusals / allocation
failure -> Critical, cooldown- and quiet-gated, one structured diagnostic per escalation), the HAL
window-path `MemoryPressure` event (with its platform-mapped `MemoryPressureLevel`) reaching it
through `WindowHost`/`Application`, the GPU memory-pressure signal (RHI allocation-failure seam,
declared-budget threshold over admitted `GpuBytes` plus RHI `DeviceMemoryStats`, driver heap
budgets as corroboration only; issue #1790), and the TSX `tessera.memory_pressure` read/verb
facade exist and are tested by `appfw_heavy_memory`, `appfw_lifecycle`, `image_texture_cache`,
`rhi_null` and `os_event` (section 9). Still paper: the vendor-bytes watchdog question of
section 4.2 (deliberately no timer in the tracker; the watchdog is a separate component - see
sections 4.2 and 7's closing note).
Companion to [`memory-model-v1.md`](memory-model-v1.md) (accepted), which this spec extends for
developer-owned heavy services (camera frames, inference tensors, simulation state, large
buffers) and does not override. It is the memory half of
[`compute-dataflow.md`](../design/compute-dataflow.md) (sections 4.3 and 4.5) and of
[ADR-102](../../decisions/ADR-102-compute-and-device-dataflow-services.md) (proposed-pending);
the GPU interop it budgets is
[ADR-137](../../decisions/ADR-137-gpu-external-memory-interop.md) (proposed). Where this spec and
memory-model-v1 say different things, memory-model-v1 wins for framework code and this spec
governs service-owned large buffers; conflicts are called out where they arise.

## 1. Goals and non-goals

Goals:

- One ownership and budget contract for pools a developer service sizes at open: capture frame
  rings, inference tensor arenas, simulation double buffers — large, long-lived, moved across
  threads at frame rate.
- Budget refusal as a value with a diagnostic, never silent growth and never an allocator
  roulette the service discovers when the OS kills it.
- A memory-pressure protocol a heavy service can answer (trim, shrink, degrade) without the
  framework reaching into service-owned pools.

Non-goals: framework-internal caches (glyph atlas, image textures — memory-model-v1 sections 4-5
and [`memory-pressure.md`](../design/memory-pressure.md) own those); process-level free-space or
swap policy; any vendor allocator's internal accounting (a CUDA caching allocator's pool is the
developer's problem, visible to the framework only through the seam counters of section 4).

## 2. Ownership classes (extension of memory-model-v1 section 1)

memory-model-v1's six classes stand. A heavy service adds three shapes of them:

| Shape | Class source | Representation | Rules |
|---|---|---|---|
| Pool slot lease | Handle + Unique | move-only RAII `FrameLease`-style type over a pool slot | crosses threads only by moving through a ring (section 6); destroying it returns the slot; the pool core is reference-counted so the pool outlives every lease (compute-dataflow 4.5) |
| RHI-owned exported buffer | GPU handle | `rhi::Texture`/`Buffer` created by the device, exported per ADR-137 | the lease of the pool slot is attached to the consuming submission's completion; the slot is reusable only after that completion retires (section 3) |
| Developer-vendor allocation | Developer-owned | the vendor's own handle/id (a CUDA tensor handle, an inference session tensor) | referenced at the seam by handle/id only; the framework never dereferences it, never logs it, never frees it; its lifetime is the stage's, bounded by the service's declared budget (section 4) |

- No raw pointer to service or vendor memory crosses a thread, a ring element, or the RHI seam.
  The one exception: a mapped staging pointer inside a single stage's own thread, which never
  leaves the stage (and is itself an open item, compute-dataflow 5.2).
- A lease is move-only. Copying a lease is a type error, because two owners returning one slot
  is the classic double-free this contract exists to prevent.
- `shared_ptr` may keep a pool core alive; it must not appear on the per-frame path (memory-model
  section 1). The ring element is the lease (fixed size: slot index + pool reference + meta),
  never the payload.

## 3. GPU completion is the release

1. A slot handed to the GPU — sampled by the UI submit, or written by a vendor stage and signalled
   on an external semaphore — returns to the pool **by completion, never by a wait**: the lease's
   release is attached to the submission/semaphore completion value, and the existing
   frames-in-flight retirement returns it (compute-dataflow 4.5; memory-model section 3).
2. The UI thread never waits to reclaim a slot (non-negotiable 12). A service thread may poll a
   completion to learn a slot is free; polling is the only legal reuse check on a path that
   also runs when the GPU is slow.
3. Ring depth therefore *is* the in-flight allowance: depth = frames the consumer may hold + one
   being produced + one of slack (compute-dataflow 4.3). A pool smaller than the sum of the ring
   depths it feeds is a configuration error, asserted at open, counted in diagnostics if it
   occurs anyway.
4. After device loss, GPU-owned slots are dead with their epoch (ADR-137 Decision 4): leases are
   returned by the drain path, not by completion, and the pool re-creates its GPU side after
   restore. CPU-side slots survive a device loss untouched.

## 4. Declared budgets and accounting

Every heavy service declares, at open, a budget record. It is configuration, versioned with the
service's other tunables the way [`buffer-config-v1.md`](buffer-config-v1.md) versions framework
buffers.

```text
HeavyBudget {
  cpu_pinned_bytes      // host pinned/staging arenas the service owns
  cpu_arena_bytes       // plain host arenas (decoded frames before upload, tensor staging)
  gpu_bytes             // device memory charged through the RHI (section 4.1)
  vendor_bytes          // developer-allocations, self-reported (section 4.2)
  max_leases            // pool slots across all rings of the service
  ring_depths           // per-ring depth, derived per section 3 rule 3
}
```

As built (`include/tessera/appfw/heavy_budget.hpp`): `HeavyBudget` carries the five byte/lease
caps above; `ring_depths` is not a field, because the reference consumer derives its ring depth
from its own config and a field nothing fills would be a number nobody checks. **0 in any field
means "not budgeted"**, explicitly: reserving against an unbudgeted field always succeeds but is
still counted, so the live figure exists for diagnostics either way. An all-zero budget is the
one invalid declaration (`validate` refuses it as `UndeclaredBudget`). `HeavyBudgetTracker`
enforces it with lock-free `reserve`/`release` (error values, never a block, never an
allocation), `set_budget` for the shrink rung (a cap below live is refused as a value), and the
section 5 counters in `snapshot()`.

### 4.4 Three-class declaration and admission control

Sections 4–4.3 are per-service enforcement: a tracker cannot answer "may this service join the
resident set at all, alongside the others?" That is admission, and it needs a declaration richer
than per-field caps — the three classes (`appfw::MemoryDeclaration`,
`include/tessera/appfw/memory_admission.hpp`):

- **`essential_bytes`** — the working-set floor: memory the service must hold to remain
  operational. Pressure may degrade features toward this floor; it never evicts below it, and
  essential bytes are never a relieve target (section 7).
- **`reclaimable_bytes`** — memory releasable under pressure without breaking correctness:
  caches, idle pool slots, retained results.
- **`transient_peak_bytes`** — short-lived headroom above the resident baseline (staging/scratch
  during one operation), released when the operation ends.

The algebra is deliberately *not* three additive caps. **Resident baseline = essential +
reclaimable** (held, worst case, all the time); **worst-case envelope = baseline + transient**
(touched only while an operation runs, never preallocated). This spec takes reading (a) of the
two honest readings — transient as *additional* headroom above the baseline, not a slice borrowed
out of reclaimable — because its guarantee is the one a service can plan against: *if you are
admitted, your transient peak fits whenever your baseline fits* (subject to the wall rule below).
Registration allocates nothing proportional to the declaration: a 512 MB envelope
(128 + 256 + 128 in the owner's example) is three integers in one fixed table slot.

`appfw::ResourceAdmission` is the cross-service manager (a separate type from both the tracker
and the detector: the tracker is per-service producer-thread accounting, the detector is the
escalation decision, admission is the open-time resident-set decision — folding admission into
either would couple a producer hot path or a level policy to a table both must stay free of).
Admission checks, in order (capacities are explicit ctor config, never an invented OS figure):

| Class | Admitted against | Rule |
|---|---|---|
| essential | `essential_capacity_bytes` | strict: admitted sum + new <= capacity, else refused. No overcommit — the floor cannot go below itself. |
| reclaimable | envelope × `reclaimable_overcommit_permille` | optimistic: projected baseline (essential+reclaimable sums) may reach the scaled wall, since pressure frees reclaimable first. |
| transient | envelope headroom after essential+transient sums | strict, with the reclaimable carve-out: projected essential+transient sums plus *this* declaration's reclaimable must fit the unscaled envelope. Admitted reclaimable never blocks a transient; a service's own reclaimable baseline does. Bytes that only fit by trimming someone else's cache are declared reclaimable, not transient. |

Refusal is an error value (`AdmissionError`: kind, service name, requested/admitted/capacity
sizes — names and sizes only) plus one diagnostic (`TESSERA_HEAVY_ADMISSION_REFUSED`) and a
counter — never a silent start. The composition root maps a refusal to the service's `Failed`
start outcome through the existing runner semantics; the admission RAII token (`AdmissionToken`)
frees the admission at stop. A duplicate name refuses (`DuplicateService`): two admissions under
one name would double-count the resident set. The declaration optionally carries the per-field
`HeavyBudget` caps, and `ResourceAdmission::make_tracker` builds the service's tracker from
them, so the caps a service is admitted under and the caps it is enforced under cannot drift.
Live figures are read from admitted trackers at checkpoints (`totals()`); under pressure only the
live *reclaimable* figure may fall — essential accounting is verified unmoved (section 7).

The capture reference consumer declares from its pool sizing
(`CapturePressureHost::memory_declaration`): one slot essential (the in-flight frame), the
remaining slots reclaimable (idle/queued, exactly what the trim rung releases), one slot
transient (step staging).

### 4.1 GPU bytes are charged where the RHI charges

The GPU side of the budget is not a second tally. An exported or imported texture is created
through the RHI with a `MemoryCategory` (`TextureDesc::category`, RHI 1.14) and counted by
`DeviceMemoryStats`; per-heap usage and the driver-reported budget come from
[`heap_budget.hpp`](../../include/tessera/rendering/rhi/heap_budget.hpp) (RHI 1.23:
`HeapBudgets`, `budget_bytes` per heap). A service's `gpu_bytes` is a *limit it checks against
those same figures* (its categories' live bytes plus its allowance), so the service budget and
the device accounting cannot drift apart. Driver-reported heap budgets are advisory inputs
(they demote and evict at the OS's pleasure); the enforceable limit is the service's own sum.

### 4.2 Vendor bytes are self-reported, and that is a contract

The framework cannot see inside a vendor allocator. The developer stage therefore reports its
live vendor bytes through the seam counters (section 5) at the same points it allocates and
frees, and the budget check treats a stage that stops reporting as a stage that is over budget.
This is deliberately the honest version of the rule: pretending the framework measured CUDA
memory would be a worse lie than naming the seam.

A stage that stops reporting *at all* is a stall, and stalls are detected — just not by the
tracker. `HeavyBudgetTracker` deliberately owns no timer (its reserve path is allocation-free
and wait-free, and a timer in it would tax every producer); the watchdog is the separate
`appfw::ProgressWatchdog` component of section 7's closing note, which samples progress stamps
the stage makes at the same points it reports bytes. The tracker stays timer-free; the watchdog
is where the silence becomes visible.

### 4.3 Refusal is a value, a metric, and a diagnostic

- Exceeding any budget returns an error value (`std::expected`, memory-model section 7) to the
  caller of the allocation path. It never grows the pool silently, never falls back to
  `malloc`, and never retries in a loop. One deliberate retry after a pressure response
  (section 7) is the only retry allowed, mirroring the image cache's evict-and-retry-once.
- Every refusal increments a counter and emits a structured diagnostic (ADR-022) naming service,
  budget field, requested bytes, live bytes. The diagnostic carries sizes and names only —
  never payload bytes (section 8). As built: the tracker carries the counter and `last_refusal()`
  (field, requested, live, limit) and invokes its optional refusal hook only for
  `BudgetExceeded`; the `PressureDetector` formats the one structured line
  (`TESSERA_HEAVY_PRESSURE`, `LogCategory::Memory`, plus the `heavy.pressure.escalations` metric)
  once per escalation on the UI thread, since a formatted line allocates and the tracker's
  reserve path must not. The retention half of the same diagnostic (which reservation/lease is
  still holding bytes when live does not fall) is the optional retention hook: the tracker
  reports each successful reserve/release movement (field, amount, live-after), and `FramePool`
  stamps leases with a pool-unique monotonic id and reports acquire/return on it - fn ptr +
  context, allocation-free on the steady path, names/ids/sizes only, no formatted line on a
  producer thread (the GPUI `observe_release` analogue; see
  [`appfw-vs-gpui.md`](../design/appfw-vs-gpui.md) section 9 item 1).
- A producer that cannot allocate applies its ring's declared drop policy (section 6) rather
  than blocking or throwing across its thread boundary.

## 5. Counters (framework-visible)

Per service, atomics read by the metrics publisher (compute-dataflow 4.3, 6.2), never per-frame
proxied through the UI:

| Counter | Meaning |
|---|---|
| `live_bytes` per budget field | currently held, sampled at checkpoints |
| `peak_bytes` | high-water since open; what makes a transient spike visible (the `MemoryCategoryStats` reasoning of memory-model section 4) |
| `outstanding_leases` | leases not yet returned; returns to zero at clean stop (section 9) |
| `allocations_rejected` | budget refusals (section 4.3) |
| `copies_per_frame` | explicit layout/format conversion copies (ADR-137 Decision 5) — a silent copy would be a contract breach, a counted one is a tuning signal |
| `upload_bytes` | CPU-fallback bytes moved per interval, so the section 5.2 arithmetic of compute-dataflow is measured, not asserted |
| `dropped_oldest` / `dropped_newest` / `rejected` | ring policy outcomes (compute-dataflow 4.3) |

These join the existing GPU category and heap figures in diagnostics; they do not replace them.
Sampling is at checkpoints, not per frame (the `memory_statistics()` rule).

## 6. Streaming without blocking the UI

1. **Move leases, not bytes.** A ring element is the lease plus a small header (`FrameMeta`,
   compute-dataflow 4.4). Pushing or popping copies no payload. Any code path that copies a
   frame to cross a thread is a bug by this spec's definition, and section 5's `copies_per_frame`
   exists to catch it.
2. **Backpressure is per producer type** (compute-dataflow 4.3, restated as memory law):
   an OS capture callback must not block, so its rings are `DropOldest` or `DropNewest` only —
   a full ring costs a counted drop, never a stall of the driver. A file/network/test producer
   on its own thread may use `Reject` and pause itself. Audio blocks are never dropped
   silently: overrun is counted as a glitch and reported.
3. **Chunked transfer for stills and models, streaming for frames.** A still capture or a model
   load moves through a bounded staging chunk (fixed size at open, reused), never one allocation
   of the whole resource on a frame path. Inference tensors that arrive whole are leased from
   the pool and returned; a stage that needs more than a slot must declare a larger slot size at
   open, within budget, or refuse.
4. **Scratch is bounded per callback.** Any conversion scratch (format, tiling, colour) is a
   pool-owned buffer sized at open. Per-callback allocation on a producer thread is forbidden
   for the same reason memory-model forbids it on the UI thread: it is where steady-state
   allocation hides.

## 7. Memory-pressure protocol

This extends [`memory-pressure.md`](../design/memory-pressure.md), whose largest-first eviction
order governs framework caches. Heavy services are not caches — their pools hold live pipeline
state — so they join the protocol at a different rung rather than being evicted like textures.

1. **Registration.** A service registers a pressure sink: a level callback plus its live-bytes
   query, the same shape as `EvictableCache` (`live_bytes`, `evict_idle`) but with service
   semantics. Registration order does not set response order (the `MemoryPressure` rule).
2. **Levels.** `PressureLevel { Advisory, High, Critical }`: advisory = the OS reports memory
   pressure or the service crosses a soft threshold of its declared budget; high = a refusal
   occurred, GPU usage crosses the declared GPU envelope (or the ceiling lowered by a driver heap
   budget), or usage is within a declared margin of the hard budget; critical = the device reports
   it cannot continue allocating for this service (including a terminal allocation failure after
   evict-and-retry-once). An OS memory-pressure hint names its own level (`MemoryPressureLevel`,
   mapped per platform in os-events-v1.md section 2.5) and maps directly to `PressureLevel`; a
   source that cannot tell reports Advisory. Driver heap budgets are corroboration only and never
   escalate on their own (issue #1790).
3. **Response ladder** (the service applies the lowest rung that restores headroom, and stops):
   1. trim service-local caches (decoded thumbnails, retained results beyond the newest);
   2. reduce ring depth / shrink the pool — permitted only by returning idle slots; slots with
      outstanding leases shrink when they return, never by force;
   3. degrade the stage: drop to the CPU reference stage or a reduced resolution (a reported
      stage change, compute-dataflow section 8), which shrinks GPU bytes structurally;
   4. report: surface the state observable and diagnostic; the app decides (close the pipeline,
      lower its own quality). The framework never kills a service for pressure alone.
4. **Pressure never touches in-flight work.** A lease outstanding to a GPU submission or an OS
   producer is untouchable, exactly as `evict_idle` must not drop what the current frame
   references (memory-pressure.md). A service that cannot tell what is in flight must not
   register for the trim rungs.
5. **Suspended/Hidden duties** (with `BackgroundCoordinator` and media-capture-v1 section 8):
   on Hidden, stop delivering and, after the service's grace period, release the device and
   shrink GPU pools to the last-frame/placeholder the UI still shows; on Suspended, return every
   producer lease, release GPU memory, keep at most the placeholder. Returning to Visible does
   not silently regrow pools — growth is a budgeted open-time act, repeated explicitly.

As built (`include/tessera/appfw/pressure_registry.hpp`): `PressureRegistry` is the appfw-side
registry (composition-root borrowed object, bounded capacity, RAII `PressureRegistration`),
asking sinks largest-live-first with the level passed through. It is a complement to, not a
replacement for, `rendering::memory::MemoryPressure` (framework caches): the rendering registry
still owns evict-and-retry-once for allocation failures, this one owns the service ladder, and a
host under real pressure drives both. `ServiceUnloadBridge` is the composition-root P4 sink that
turns the `Unload` rung into `ServiceRunner::stop_service` (the registry still stops nothing
itself). The capture reference consumer (`CapturePressureHost`)
implements rungs 1–3 in accounting form: Advisory trims queued frames, High halves the arena cap
(shrink-on-return), Critical degrades by stopping the step; the optional sink `resume`
callback drives automatic recovery below, and `CapturePressureHost::resume()` stays the app
override (rule 5).

**Detection is automatic** (`appfw::PressureDetector`, section 4.3 above): the OS hint
(`hal::WindowEventType::MemoryPressure` on the window path, forwarded by `WindowHost` through
the separate defaulted `LifecycleSink::on_memory_pressure` callback - state only, no frame
request, no lifecycle semantics - to `Application`'s borrowed detector) carries a platform-mapped
`MemoryPressureLevel` (Advisory when the source cannot tell); the detector maps that level
directly to `PressureLevel` (Advisory/High/Critical), so a severe OS shortage can pause a P3 node.
A single `BudgetExceeded` refusal is
High (rule 2's high clause names a refusal High, so the first refusal is not Advisory); repeated
refusals inside the window, or a refusal while already High, are Critical; an allocation-failure
note is Critical. A cooldown bounds escalations to one relieve per level-step, and `tick()`
de-escalates one rung at a time after a continuous quiet interval below the configured soft
ceiling (the detector sees the registry total and refusal counts, not per-service percents - the
refusal itself is the hard signal). Producer-thread signals stage atomics and post one coalesced
completion; sink callbacks that touch service state never run off the UI thread.

**GPU memory signal (issue #1790, ADR-138 section 9.4).** Three inputs extend the same detector:
the layer-0 allocation-failure seam, the declared-budget threshold, and driver heap budgets as
corroboration only. The seam is `rhi::AllocationFailure` on `rhi::Device` (RHI 1.29): when a
framework cache's evict-and-retry-once also fails (the image texture cache's rule), it calls
`Device::report_allocation_failure()`; the host drains the value with
`Device::take_allocation_failure()` and forwards it through the defaulted
`app::LifecycleSink::on_gpu_allocation_failure` callback (the `on_memory_pressure` shape, state
only, no frame request) to `Application`'s detector, which calls `note_allocation_failure()` and
escalates Critical. Rendering names no appfw type. Separately, the detector compares the admitted
services' live `GpuBytes` (`ResourceAdmission::totals().live_gpu_bytes`, bound through
`PressureDetector::observe_admission`) plus the RHI `DeviceMemoryStats` live bytes (fed by a host
checkpoint through `note_gpu_memory`: the larger of `allocation_bytes` and `buffer_bytes +
image_bytes`) to the configured GPU envelope (`PressureDetectorConfig::gpu_envelope_bytes` /
`gpu_high_ceiling_bytes`); over the effective High ceiling escalates High. `HeapBudgets` are
corroboration only: when the driver's device-local heap budget (summed; all heaps if none is
marked device-local) drops below the declared envelope, the detector lowers its effective GPU
ceiling to the driver figure and that same threshold check then fires on its own; driver data
alone never escalates. Each escalation writes one `TESSERA_HEAVY_PRESSURE` line naming its source:
`alloc_failure`, `declared_budget` or `driver_budget_shrink` (plus the existing `os_hint` and
`budget_refusal`), and an over-ceiling state keeps the quiet rule from stepping the level down.
Tests: `gpu_pressure_tests.cpp` in `appfw_heavy_memory` (null RHI device with test-supplied
statistics and injected creation failures), `image_texture_cache_tests.cpp` (the cache records
the seam only after the retry fails), and `rhi_null` (the RHI version and null controls).

**TSX facade** (`tessera.memory_pressure`, builtin manifest): registration of sinks stays
composition-root C++ work (two `std::function`s over service internals, which TSX cannot
express), but the detector's read half is genuinely clean as scalars - the committed `level` word
and the registry `live_bytes` total as observables, plus the explicit `relieve(level)` verb - so
the manifest registers those three over `PressureDetector`'s cells and `relieve_at`, and a TSX
component can observe pressure and ask for relief without any registration path. The sink side of
the protocol remains C++ composition-root work, which is the same boundary the registry header
states.

### Hang/stall detection and cooperative cancellation

Pressure relief and stall cancellation are different acts by different types: the detector above
*asks* services to trim (the framework never kills a service for pressure alone, rule 3 rung 4),
while a stall — work that has stopped making progress — is *cancelled* cooperatively and then
quarantined. `appfw::ProgressWatchdog` (`include/tessera/appfw/progress_watchdog.hpp`) owns the
second ladder, per registration, driven by one atomic progress stamp any thread can bump
(`note_progress()` / `note_progress(units)`; producers never read a clock):

1. silence past the registration's `stall_threshold_seconds` -> **Suspected**: one diagnostic
   (`TESSERA_HEAVY_STALL`, names/ages/sizes only) and a counter;
2. still silent after `grace_seconds` -> **cooperative cancel**: the registration's cancel action
   plus its linked `CancellationSource` cancelled with `CancelReason::Watchdog` (a distinct
   enumerator appended to `runtime::CancelReason`: `Timeout` is a caller-set deadline, and the
   reason a post-mortem reads first should say the work stalled, not that a deadline expired);
3. still unfinished after `stop_grace_seconds` -> **Abandoned**: diagnostic + counter, and the
   registration stays accounted — quarantine, meaning the service is reported abandoned while
   its core/leases/scope slot stay alive until actual exit (the `ServiceThread`/scope rule).

Progress at any rung resets the episode; the cancel fires once per episode. A registration may
pause its expectation (`IdlePaused` — a capture thread legitimately blocked on its ring must not
false-positive) or finish via a predicate; resumption re-bases the clock, so a resumed producer
gets a full threshold. Driving is explicit `pump(now)` (deterministic tests) or one shared
periodic timer that only posts to the completion queue, the `live_service` silence-watchdog
shape. The watchdog never force-kills: a native thread inside a vendor call cannot be safely
unwound in-process, so Abandoned quarantines (late completions dropped by generation; pool slots
reusable only after actual exit or epoch teardown). If the UI thread itself blocks, no
same-thread timer fires — the detectable signal there is a loop-tick heartbeat stamp age, read by
a separate host; production policy is DiagnoseOnly/CancelHeavyWork, never auto-abort.

Reference consumer: `CapturePipelineService` stamps `note_progress(processed)` per step and
idle-pauses while its compute loop parks; the watchdog's cooperative cancel reaches it through
its existing `request_thread_stop()` stop path (the interim `std::thread` has no `StopToken`
yet). Sink relieve callbacks stay under their existing contract — bounded and non-blocking: a
hanging sink stalls the UI tick that runs it, and the watchdog reports it at the next tick, it
cannot preempt it. Section 4.2's watchdog wording is the tracker-side half of this paragraph:
the tracker owns no timer; this component is the timer.

### Reclaim priority (P0–P4), stop-at-sufficient, and hysteresis recovery

How hard the pressure is (`PressureLevel`) and what may be touched (`ReclaimPriority`) are
**orthogonal axes**; neither collapses into the other, and a third axis (stall state, above) is
unrelated to both. Priority is a service-level declaration at sink registration
(`PressureSink::priority`, mirrored on the admission declaration), never a sink-improvised
choice: the registry reads level × priority through one total matrix
(`reclaim_rung_for` in `pressure_registry.hpp`) and grants the sink a *rung*, not the raw level:

| Priority | Advisory | High | Critical |
|---|---|---|---|
| P0 never reclaim | — | — | — |
| P1 caches only | CacheTrim | CacheTrim | CacheTrim |
| P2 reduce buffers | CacheTrim | BufferShrink | BufferShrink |
| P3 pause + release large | CacheTrim | PauseAndRelease | PauseAndRelease |
| P4 unload iff restartable | CacheTrim | PauseAndRelease, then Unload (2nd pass) | Unload (1st pass) |

P0 sinks are never invoked at any level (their bytes count in totals/headroom, never as a
source). P4 requires the explicit `restartable` opt-in — P4 without it is invalid at
registration and admission; a non-restartable service declares P3 as its ceiling. The one
asymmetry (P4/High unloading only on a second pass) is deliberate: unload is the most
destructive rung, so at High it is earned by an exhausted first pass; at Critical the device
cannot continue allocating, so waiting would only prolong the failure. Within a pass the order
is priority ascending (least destructive first), then **largest reclaimable** first (the
`live_reclaimable_bytes` query, not total live — the pre-priority largest-live rule refined).
**Stop-at-sufficient:** `relieve(level, needed_bytes)` stops asking once released >= needed
(the admission manager/detector computes the episode's need); later sinks are simply not asked,
and `PressureRelief::{sinks_asked, sinks_total, stopped_early}` say so honestly. The
ask-everyone `relieve(level)` wrapper (need = ∞) keeps the old behaviour for callers that have
no need figure. Essential bytes are never reclaimable at any priority; admission verifies live
essential accounting is unmoved after a relieve. A P3 `PauseAndRelease` is **not** cancellation:
the workload pauses and drops its progress expectation (watchdog idle mode), so a pressure
pause never reads as a stall; a P4 `Unload` stops the service through the owner's stop path
(`ServiceRunner::stop_service(ServiceId)`, only `required=false` and `restartable=true`; a P4
service with a dependent is refused at `prepare()` with `HasDependents`, and a stop deadline
overrun is terminal `Abandoned`). Nothing restarts automatically: the app calls
`restart_service(ServiceId)` when it decides to reload, and before the restarted `start()` the
runner re-runs `ResourceAdmission`; a refusal is that service's `Failed` start, not an app
failure. `ServiceUnloadBridge` (`include/tessera/appfw/service_pressure_bridge.hpp`) is the
composition-root sink that routes `ReclaimRung::Unload` to `stop_service` — the registry itself
still knows nothing about the runner. A stopped service's `ServiceAvailability` cell makes
`ServiceContext::find<T>()`/`handle<T>()`/`available()` report it unavailable (the may-be-absent
form; P4 services have no service dependents).

**Hysteresis recovery** (`PressureDetector`): the committed state machine
Normal → Advisory → High → Critical (by the escalation table above) steps down **one rung per
full quiet interval**, and only when both hold continuously for `deescalation_quiet_seconds`:
(a) pressure signals absent (no hint, refusal, or alloc failure), and (b) headroom sufficient
(total live <= `normal_ceiling_live_bytes`). One rung per interval, not all the way to Normal,
so a recovering service does not collapse the ladder in one tick and re-escalate on the next
burst. A relieved-and-allocating flap therefore stays elevated until the interval runs; a
headroom-short resident set stays elevated however long the quiet runs. Every transition is
counted (`transitions()`/`deescalations()`) with one diagnostic.

**Automatic recovery** (ADR-138 section 9.1, #1787): a `PressureSink` may set an optional
`resume(ReclaimRung previous)` callback (empty = no automatic resume, the app-explicit path
only). The detector calls `PressureRegistry::resume_one` on signal-free ticks; the registry
offers at most one paused sink per tick, in exact reverse relieve order, once the committed
level leaves the pause zone (for P3, and P4's paused first pass, that is Advisory or Normal:
Critical -> High stays paused because High still grants `PauseAndRelease`). Sink state is
Active -> Paused (warm; the sink sets its `ProgressRegistration::set_expecting_progress(false)`
so the watchdog stays IdlePaused) -> Resuming (visible inside the callback) -> Active. Unload is
not resumable (the app restarts a P4 service through the runner). Resume requires
re-admission: before reloading, the sink asks `ResourceAdmission::admit` again for its
declaration. A callback returning false (admission refused or reload failed) leaves the sink
Paused, counts the refusal on the registry and detector, emits one
`TESSERA_HEAVY_PRESSURE_RESUME_REFUSED` diagnostic (names/sizes only), and defers the next
offer by a backoff: the detector's `resume_backoff_seconds` (default one quiet interval),
doubling per failure up to `resume_backoff_max_seconds` (default 8x base), and a re-pause
within `resume_flap_window_seconds` (default the quiet interval) of a successful resume starts
at twice the base so a reload that is itself the pressure cannot flap. `CapturePressureHost`
uses the same callback; its explicit `resume()` remains the app override and clears Paused.
The vendor-runtime release obligations behind `PauseAndRelease` are in
[`docs/guides/vendor-runtime-release.md`](../guides/vendor-runtime-release.md).

## 8. Cross-thread and bridge rules for large buffers

Restated from memory-model section 6 and [ADR-024](../../decisions/ADR-024-native-first-boundaries.md)
for the sizes involved; nothing here loosens them:

- Leases and handles cross threads; bytes do not. No UI object, scene node, or `rhi::Device`
  handle is touched by a producer or compute thread (compute-dataflow 4.2 rule 4).
- No per-frame serialization, JSON, or FFI copy of payloads. The seam between service and UI is
  a surface sink, a result mailbox, and small observables (compute-dataflow section 6) — the
  payload crosses only as a lease.
- **Redaction is absolute for payloads:** frame bytes, tensor contents, and audio samples never
  appear in logs, diagnostics, crash reports, or metrics. Sizes, formats, counts and names are
  the whole vocabulary (memory-model section 7; the diagnostics redaction of ADR-022's core).
  A diagnostic that needs a payload to be useful is a diagnostic that must not exist.
- Errors are values at every thread and library boundary; a vendor stage's failure is caught at
  its thread's outer frame and posted, never unwound through another thread (ADR-025).

## 9. Testing

Patterns named here already exist in the tree for framework code; a heavy service's tests reuse
them rather than inventing new ones:

- **Allocation-counter steady state:** after warm-up, a running pipeline allocates zero on every
  producer/compute path, proven with the observable test's allocation counter shape
  (`appfw_observable_*`, memory-model section 10) — extended to the fake device pipeline.
  **Landed** for the tracker, the registry's `relieve`, and the budgeted capture step
  (`tests/unit/heavy_memory_allocation.cpp`).
- **Teardown order:** one acceptance walk (reserve -> relieve -> stop) pins the boundary
  interaction: the sink is asked while the in-flight pair is still charged (a probe stage asks
  from inside `process()`; trim never drops the in-flight charge or lease), pool outstanding
  equals the tracker's lease count between steps, and the tracker drains only with the last
  lease return at close. **Landed** (`heavy_teardown_tests.cpp`).
- **Service-scope leak assertion:** a snapshot/compare test utility (`heavy_leak_support.hpp`,
  slice 2) captures the four seams' counters before a service starts and asserts, after its
  `TaskScope::close()` + reverse stop, that no lease, sink registration, watchdog registration
  or budget reservation survives. **Landed** (`heavy_leak_tests.cpp`: a clean budgeted stop
  returns to baseline; a held lease, surviving registrations and an unreleased reservation
  each trip the named seam).
- **Retention observability:** a registered retention hook on the owning seam names the retaining
  reservation/lease (field or lease id, slot, bytes - never payload): `HeavyBudgetTracker`
  reports every successful reserve/release movement, `FramePool` stamps each lease with a
  pool-unique monotonic id and reports acquire/return pairing on it. Allocation-free on the
  steady path (fn ptr + context, like the refusal hook). **Landed** (`heavy_retention_tests.cpp`,
  plus the hooked allocation proof in `heavy_memory_allocation.cpp`).
- **Lease accounting:** `outstanding_leases` returns to zero on clean stop, on device loss at a
  scripted frame, and on `Abandoned` (a stuck thread marks the service abandoned; its leases'
  pool core stays alive and late returns are dropped, never double-returned — compute-dataflow
  4.2 rule 2). A leak is a counter that refuses to reach zero.
  **Landed** for clean stop and the drop/close paths (`capture_pressure_host_tests.cpp`,
  `heavy_budget_tests.cpp`); device-loss-at-a-scripted-frame and `Abandoned` for a *budgeted*
  pipeline ride the capture contract suite's existing cases and are not re-asserted here.
- **Budget refusal:** a pool one slot short of the request refuses with the error value, the
  metric, and the diagnostic — and the pipeline keeps running on its drop policy.
  **Landed** as value + `allocations_rejected` counter + `last_refusal()` (+ the pipeline's
  `budget_exceeded` error code) + the detector's one `TESSERA_HEAVY_PRESSURE` line and
  `heavy.pressure.escalations` metric per escalation (`pressure_detector_tests.cpp` asserts
  exactly one record, names/sizes only).
- **Pressure response with fake pools:** a fake pool/service registers with the pressure seam;
  raising the level walks the ladder (trim → shrink-on-return → stage degrade) and asserts each
  rung's counter; in-flight leases survive every rung untouched.
  **Landed** (`pressure_registry_tests.cpp` fake pool + `capture_pressure_host_tests.cpp` ladder).
- **Pressure recovery:** a P3 sink resumes after de-escalation, never while the committed
  level is still in the pause zone, is retried only after a quiet interval when re-admission
  refuses (counted, one diagnostic), resumes in reverse relieve order one sink per tick, backs
  off after failure/flap up to the cap, and keeps the watchdog IdlePaused while Paused.
  **Landed** (`pressure_recovery_tests.cpp`, automatic callback and explicit override in
  `capture_pressure_host_tests.cpp`, allocation-free steady resume in
  `heavy_memory_allocation.cpp`; `appfw_heavy_memory`).
- **ASan/TSan:** the ring/pool code runs under the sanitizer lanes (memory-model section 10);
  the SPSC steady state is lock-free by construction and TSan is how that stays true.
  The tracker is atomic-only (no locks, no shared mutable state beyond the refusal diagnostic);
  sanitizer-lane coverage follows the existing lanes, not a new gate in this slice.

## 10. Enforcement status and open questions

Held by review until the primitives land: lease move-only typing, by-construction depth checks,
and the no-copy ring element are type- and test-enforced in the slots themselves; budget refusal
is now test-held (section 9). This table is the honesty record memory-model section 11 requires
of its companions.

| Rule | Held by |
|---|---|
| No payload copy across threads | review + `copies_per_frame` counter (recorded by `HeavyBudgetTracker::note_copies`; detection at stage call sites is the stage's, not asserted in pipeline tests yet) |
| Release by completion, never wait | review; retirement machinery exists for RHI resources (memory-model section 11) |
| Budget refusal as value + metric + diagnostic | `appfw_heavy_memory` (value + counter + `last_refusal()` + one detector diagnostic per escalation) |
| Automatic pressure detection (hint/refusal/alloc-failure -> level) | `appfw_heavy_memory` (escalation table, cooldown, queue marshalling, de-escalation, each OS-hint level); the leveled OS hint path end to end in `os_event` + `appfw_lifecycle` (fake HAL source) |
| GPU memory pressure signal (RHI alloc-failure seam, declared GPU budget threshold, driver budget corroboration) | `appfw_heavy_memory` (`gpu_pressure_tests.cpp` on the null RHI device, through the lifecycle sink); `image_texture_cache_tests` (cache records the seam only after evict-and-retry-once fails); `rhi_null` |
| Pressure recovery (`PressureSink::resume`, re-admission gate, backoff) | `appfw_heavy_memory` (`pressure_recovery_tests.cpp`, `capture_pressure_host_tests.cpp`, `heavy_memory_allocation.cpp`) |
| Stall watchdog (suspect -> cooperative cancel -> quarantine) | `appfw_heavy_memory` (`progress_watchdog_tests` ladder, idle honesty, stuck-`ServiceThread` quarantine + scope-slot accounting); capture consumer in `appfw_capture` |
| Pressure ladder never touches in-flight | `appfw_heavy_memory` (fake-pool + capture-host ladder); the `evict_idle` rule it mirrors is test-held for caches |
| Payload redaction | diagnostics core redaction (`src/diagnostics/`); payloads are never passed to it by construction; the refusal record carries sizes and names only |
| Retention observability (which handle/lease still holds bytes) | `appfw_heavy_memory` (tracker movement events field/amount/live_after; pool lease ids pairing acquire/return; zero-allocation proof with hooks registered) |

Closed by #1789: OS-hint level granularity. `MemoryPressure` carries `MemoryPressureLevel`
(Advisory default, additive on the v1 taxonomy); the per-platform mapping and the direct to
`PressureLevel` detector mapping are in [`os-events-v1.md`](os-events-v1.md) section 2.5.
Closed by #1790: GPU thresholds against `HeapBudgets` and RHI allocation-failure wiring.
`PressureDetector` keys GPU memory on the declared envelope with driver heap budgets as
corroboration only, and the RHI seam (`rhi::AllocationFailure` on `Device`) forwards to
`note_allocation_failure()`; see section 7.

Open questions (owner-review items, not decided here):

- Default soft/hard thresholds per platform (desktop vs embedded) — the same open question as
  memory-model section 12, now with service budgets to apply it to.
- Whether vendor self-reported bytes (4.2) may be sampled into a release-build metric or only
  debug diagnostics (memory-model section 12 asks the same of allocator metrics generally).
- UI-thread stall observability: the watchdog cannot fire from inside a blocked UI thread. The
  loop-tick heartbeat stamp (a separate host comparing stamp age) is the designed signal; wiring
  it into the window driver is a follow-up, as is any question of process-level response beyond
  DiagnoseOnly/CancelHeavyWork.
