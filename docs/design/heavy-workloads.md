# Heavy workloads: simulation, parallel stages, GPU interop, memory, determinism, isolation, add-on ABI, profiling

Status: **design map** (2026-12-14), companion to
[ADR-102](../../decisions/ADR-102-compute-and-device-dataflow-services.md) (Accepted 2026-12-14; slices S1/S2 landed),
[compute-dataflow.md](compute-dataflow.md) (the service/dataflow design and its sections 3-11),
[ADR-137](../../decisions/ADR-137-gpu-external-memory-interop.md) (Proposed, GPU interop),
[heavy-memory-v1.md](../specs/heavy-memory-v1.md) (Proposed, large-buffer memory contract), and
the [gap survey](appfw-gap-survey.md) (gaps G8-G14). This note is the map, not the territory:
normative rules live in the linked specs and ADRs, and this file states only the problem, what
exists, who owns what, the proposed primitive, and the opening slice for each of the eight gaps
an owner review raised. **Exists** always names a file; everything else is proposal.

Processing order (owner, 2026-12-14): (1) promote ADR-102 once S1/S2 land, (2) this map,
(3) ADR-137, (4) heavy-memory-v1. Items (3) and (4) are priority because large-resource
applications are blocked on them.

## 1. The stance, in one paragraph

Tessera does not ship or manage CUDA, ROCm, TensorRT, or any vendor compute SDK. The developer
writes their own C++ **Service** (camera, compute, sensor, simulation), owns its threads,
queues, buffers, and vendor stage behind the service seam, and plugs the vendor library in
there. The framework provides the lifecycle, the bounded primitives, the observables, and the
vendor-neutral RHI interop contract
([ADR-137](../../decisions/ADR-137-gpu-external-memory-interop.md)). Everything below is an
application of that stance to one gap.

## 2. Gap 1 — Simulation framework: double-buffered state and replay

**Problem.** A simulation (physics, particles, a fluid grid, a sensor-fusion state) mutates
large state every tick while the UI renders from it. Single-buffered state tears: the renderer
can read half-step values. And a simulation that cannot replay its inputs cannot be debugged,
goldened, or bisected deterministically.

**Exists today.** The fixed-step accumulator and deterministic clock
(`src/runtime/fixed_step.*`, `src/runtime/clock.*` — see
[CLAUDE.md](../../CLAUDE.md) status) give tick discipline; `ManualClock` makes tests
deterministic. Chart series already run a retained ring with range damage as a *display*
pattern ([chart-node-v1.md](../specs/chart-node-v1.md),
[dirty-rendering.md](dirty-rendering.md) section 8). There is no simulation state primitive:
no double buffer, no input journal, no replay harness for services.

**Ownership.** Framework provides the primitive and the journal *seam*; the simulation itself
(its step function, its state layout) is developer-owned C++ inside a service. The framework
must not grow a physics or solver API — that road ends in a framework that pretends to be every
app's domain library.

**Proposed primitive.** A `DoubleBuffer<T>` (or triple-buffer where the consumer may hold a
snapshot across a tick) owned by the service: the step writes the back buffer, publishes by
pointer/index swap through the same `LatestMailbox` shape as compute-dataflow 4.3, and the
renderer reads the front buffer for exactly one frame. State layout is the developer's; the
swap, the publication counter (a sequence stamp), and the "reader never sees a half-step"
guarantee are the framework's. Replay is an input journal the *service* records (commands and
seeded inputs with tick stamps, recorded through the existing control path of compute-dataflow
4.6) and a fake/replay source that feeds it back under `ManualClock`, in the pattern of the
`FakeCaptureDevice` ([media-capture-v1.md](../specs/media-capture-v1.md) section 11).

**Opening slice.** Headless: `DoubleBuffer` + a journal type beside the S1 primitives
(`SpscRing`, `LatestMailbox`), with a property test that a reader across N swaps never observes
a torn state, and a replay test over the fake capture pipeline (S2) re-running a scripted
command sequence to the same final stamp.

## 3. Gap 2 — Parallel job graph beyond `WorkerExecutor` FIFO

**Problem.** A heavy pipeline is a graph: capture → denoise → detect → track, with branches
that can run concurrently and joins that must wait for all inputs of a frame. `WorkerExecutor`
is a bounded FIFO pool ([`worker_executor.hpp`](../../include/tessera/runtime/worker_executor.hpp));
`IoExecutor` caps in-flight count
([`io_executor.hpp`](../../include/tessera/runtime/io_executor.hpp)). Neither expresses
"stage B may start when frame N's A finishes, and stage C needs both B-out and D-out of the
same frame". Hand-wiring that per service is exactly the bespoke thread plumbing compute-dataflow
4.2-4.3 exists to remove.

**Exists today.** Bounded pools with completions on the `CompletionQueue`
([async.md](async.md) sections 2.1, 3), `when_all`/`when_any` combinators over `Task`
(`runtime/combinators.hpp`, async.md 2.1), and `TaskScope` structured cancellation
([background-work.md](background-work.md)). No dataflow graph, no per-frame join, no named
stages.

**Ownership.** Framework provides a small graph only if it stays at the service's own scale;
the graph *topology* (which stages, which libraries) is the developer's. A general task-graph
framework (work-stealing scheduler, dynamic discovery) is explicitly not proposed — it would
fight the bounded, cancel-scoped model of [async.md](async.md).

**Proposed primitive.** Not a scheduler: a **stage chain** inside the service. Each stage is a
class with a typed lease-in/lease-out step, run either on the service's compute thread
(streaming stages — sequential by construction, zero graph cost) or posted to the worker pool
(embarrassingly parallel per-frame work, joined by the existing combinators). Branches are two
rings and a join that pops both, with frame sequence stamps (`FrameMeta.sequence`, compute-dataflow
4.4) proving the join matched one frame's outputs. Naming stages (`stage=cpu|rhi|user` in the
metrics record, compute-dataflow section 8) makes the chain observable without a graph UI.

**Opening slice.** With S1/S2: the reference `CapturePipeline` service implements its CPU stage
as a two-step chain (convert → analyse) on one compute thread, and one test posts the analyse
step to the worker pool and joins it, asserting stamp pairing. A second branch is added only
when a real consumer needs it (the two-apps rule, compute-dataflow 7.3 T2 precedent).

## 4. Gap 3 — GPU interop

**Problem.** A vendor compute stage needs zero-copy access to GPU memory the UI will sample.
Solved by [ADR-137](../../decisions/ADR-137-gpu-external-memory-interop.md): core exports,
developer imports, capability-gated RHI minor.

**Exists today.** RHI compute (1.16), `compute_capabilities()` (1.18), `copy_buffer_to_texture`
(1.17) in [`device.hpp`](../../include/tessera/rendering/rhi/device.hpp); the null backend
records compute without executing it (`src/rendering/null/null_compute.cpp`). No external
memory path (gap G11 of the survey).

**Ownership.** Framework: the export surface, capabilities, synchronization contract, charging.
Developer: the vendor import, the kernel, the SDK, the license notices.

**Proposed primitive/spec.** [ADR-137](../../decisions/ADR-137-gpu-external-memory-interop.md)
Decisions 1-6; sequenced as slices S6/S7 in section 10 below.

**Opening slice.** Null-backend record tests for the ADR-137 surface at the next RHI minor,
before any Vulkan export code.

## 5. Gap 4 — Memory for heavy workloads

**Problem.** Pools sized by hand per service drift: no shared budget language, no refusal
contract, no pressure protocol a service can answer. Solved (as a spec) by
[heavy-memory-v1.md](../specs/heavy-memory-v1.md).

**Exists today.** [memory-model-v1.md](../specs/memory-model-v1.md) (ownership classes, GPU
categories, eviction order) and its implementation seams: `MemoryCategory` charging (RHI 1.14),
per-heap budgets ([`heap_budget.hpp`](../../include/tessera/rendering/rhi/heap_budget.hpp),
RHI 1.23), the pressure policy ([memory-pressure.md](memory-pressure.md)), and the allocation/
budget gates the spec's section 11 cites. No lease, pool, or budget type for services exists.

**Ownership.** Framework: the lease/pool contract, counter shapes, pressure seam, refusal
semantics. Developer: the sizes, the pools, the vendor allocations (self-reported, heavy-memory
4.2).

**Proposed primitive/spec.** [heavy-memory-v1.md](../specs/heavy-memory-v1.md) sections 2-9;
the `FrameLease`/pool types arrive with compute-dataflow S1/S2b.

**Opening slice.** With S1: pool + lease types and the outstanding-lease counter; refusal and
pressure tests land with the fake pool of heavy-memory section 9.

## 6. Gap 5 — Determinism and record/replay for heavy services

**Problem.** A heavy service that reads a wall clock, races its threads, or depends on GPU
completion order cannot be tested headlessly, goldened, or replayed from a bug report. The
framework's whole test posture (deterministic, lavapipe/CPU goldens, non-negotiable 6) assumes
determinism is achievable — for services it has to be *designed in*, not hoped for.

**Exists today.** `ManualClock` and the fixed-step loop (`src/runtime/clock.*`,
`src/runtime/fixed_step.*`); deterministic golden rules
([golden-tests-v1.md](../specs/golden-tests-v1.md)); the fake-device pattern
([media-capture-v1.md](../specs/media-capture-v1.md) section 11); allocation-counter tests in
the observable suite ([observable.md](observable.md)). No record/replay for services: no input
journal, no completion-order discipline stated for service threads.

**Ownership.** Framework: the clock seam (already the rule — nothing reads a wall clock,
compute-dataflow 4.4), the journal seam, and the rule that service outputs offered as goldens
come from the CPU-reference stage only. Developer: recording enough of *their* inputs (commands,
seeds, device frames) to replay; the framework cannot know which inputs matter.

**Proposed primitive.** (a) Every service thread reads time only from the injected `Clock`;
(a) every cross-thread handoff goes through a ring/mailbox whose order is the test's order;
(c) an optional **journal sink** on the control path: POD commands with tick stamps appended to
a bounded in-memory journal the service can dump under a debug flag; (d) replay = the fake
source pattern generalised: a `ReplaySource` that re-emits a recorded frame/command sequence
under `ManualClock`, asserting identical stamps and metrics. GPU stages replay against their
CPU reference within tolerance (ADR-137 Verification item 2); the replay itself never depends
on a real GPU.

**Opening slice.** With S2: the fake capture pipeline records its command journal and a replay
test drives it to the same final `CaptureState`/metrics. The journal type is S1-sized; its
persistence (file format, versioning) is deferred until a second consumer exists.

## 7. Gap 6 — Failure isolation

**Problem.** A vendor library faulting in-process (bad pointer, driver reset, an abort inside
a proprietary runtime) takes the host process with it. Containing that matters differently
from containing a C++ exception, and pretending otherwise would be dishonest.

**Exists today.** Structured containment for *values*: exceptions are caught at thread outer
frames and posted as faults ([compute-dataflow.md](compute-dataflow.md) 4.2 rule 3, 9.2);
`Abandoned` services keep state alive via reference-counted cores; device loss is a typed
state with an RHI recovery path (`Device::status()`/`recover()`,
[`device.hpp`](../../include/tessera/rendering/rhi/device.hpp)); error boundaries catch at the
component/service edge ([error-boundaries-v1.md](../specs/error-boundaries-v1.md)). Nothing
contains a native crash, and nothing in this repo claims to.

**Ownership and the honest line.** C++ faults, library error codes (sticky CUDA errors, HIP
status returns), timeouts, and device loss: framework-contained, by the patterns above — a
faulting stage is destroyed, reported `StageFailed`, and the chain reselects (compute-dataflow
9.2). A **native crash** (SEGV/abort inside vendor code) is **unrecoverable in-process**:
catching SIGSEGV-class faults reliably enough to resume is not a thing this framework will
promise. The process-isolation option (vendor stage in a helper process, payloads' *handles*
crossing a versioned protocol) is real but **out of scope unless a future ADR admits it**: it
amends [ADR-024](../../decisions/ADR-024-native-first-boundaries.md)'s bridge rules and
static-linking stance, and it trades the zero-copy path for IPC on every frame. It is recorded
here so the refusal is a decision, not an oversight.

**Proposed primitive.** None new: the discipline is "every stage boundary converts to values"
(heavy-memory section 8), plus two cheap additions in the service skeleton — a watchdog on the
stop deadline (already ADR-102/S1) and a **vendor-fault drill** in tests: a fake stage that
returns errors, hangs past its deadline, and corrupts its outputs, proving the service degrades
to the next stage instead of wedging. Crash-injection (a child-process test harness that kills
the test binary's stage thread) is a test-only tool, explicitly not a product feature.

**Hang/cancel ladder (landed).** `appfw::ProgressWatchdog` (heavy-memory-v1 section 7's tail)
watches each heavy registration's atomic progress stamps and walks one ladder per stall episode:
silence past the threshold **suspects** (diagnostic + counter), silence past the grace
**cooperatively cancels** (the registration's cancel action plus its linked source with the new
`CancelReason::Watchdog`), and silence past the stop grace **abandons** — quarantine, not a kill:
the registration, its core and its scope slot stay accounted until the work actually exits, and
late completions are dropped by generation. The boundary is loud because it matters: a native
thread wedged inside a vendor call cannot be safely unwound in-process, so no framework code will
ever force-terminate it, and pressure degrading (which never kills a service) stays a separate
act by a separate type. The capture pipeline is the reference consumer (progress per processed
frame, idle-pause while parked, cancel through its stop path).

**Opening slice.** With S2's service skeleton: `StageFailed` → reselect CPU stage, rings
drained, leases returned, last frame retained — asserted under the fake device's scripted
losses.

## 8. Gap 7 — Add-on ABI and versioning for compute libraries

**Problem.** A compute library arrives as an add-on: native sources, a service contribution, a
proprietary runtime. Which headers may it rely on, how is it versioned, and what happens when
its SDK is absent on the build machine?

**Exists today.** [ADR-082](../../decisions/ADR-082-add-on-packages-and-extension-api.md):
tier-1 build-time add-ons (static linking, manifest `contributes`, `native` sources,
`requires.extensionApi`), source-level compatibility, capabilities as an audit aid.
[ADR-049](../../decisions/ADR-049-backend-extensibility.md) carries the same pattern for RHI
backends. No compute-specific contribution kind exists; ADR-082 section 3's kinds are
components/stylesheets/elements/services/shaders/assets.

**Ownership.** Framework: the Extension API version contract and the rule that an absent
library is a reported stage, never a build or launch failure. Developer/add-on author: the
library, its license entry (ADR-137 Decision 6), its build integration, and its conformance
run.

**Proposed primitive.** No new ABI. A compute add-on is an ordinary ADR-082 add-on that
contributes a `services` entry (the stage's service interface) plus `native` sources, declares
`requires.extensionApi`, and gates its vendor step behind a capability probe at service start
(compute-dataflow section 8: selected at the composition root by probe; TSX names the interface
only). Two rules are specific enough to state here: (1) the add-on's CMake must build — degraded
to the CPU stage, at full fidelity of the interface — when the vendor SDK is absent; a hard
configure error for a missing optional library is non-conforming. (2) The conformance claim of
ADR-082 section 5 extends to compute: the add-on ships the tolerance comparison against the CPU
reference on an advisory lane (compute-dataflow section 8). Runtime-loaded compute add-ons stay
behind ADR-082 tier 3 (not decided, its spike dropped for V1); process isolation stays behind gap 6's future ADR.

**Opening slice.** The S7 conformance kernel (ADR-137) packaged once as a fixture add-on —
service contribution + native sources + absent-SDK degraded build — proving the shape before it
is documented as guidance.

## 9. Gap 8 — Profiling stages and GPU timestamps for developer stages

**Problem.** When a pipeline is slow, "the service is slow" is useless: which stage, CPU or
GPU, on which frame? Developers need per-stage timings they can trust, including GPU-side time
for their own kernels, without the framework polling anything per frame.

**Exists today.** The RHI timestamp probe is the only authority on GPU time:
`GpuTimestampCapability` + `CommandList::begin_gpu_timestamps`/`gpu_frame_time_ms`
([`timestamp.hpp`](../../include/tessera/rendering/rhi/timestamp.hpp),
[`device.hpp`](../../include/tessera/rendering/rhi/device.hpp) CommandList section) — a bounded
ring, slot reuse gated on completion, honest false when unusable. Stage times feed metrics as
aggregates only (compute-dataflow 4.4 rule 3; 6.1's ≤4 Hz rule). Structured diagnostics exist
(`src/diagnostics/`: bounded logger with redaction, atomic metrics registry).

**Ownership.** Framework: the probe, the ring, the rule that timestamps never block or wait.
Developer: calling the timestamp pair around their own stage work — for an RHI-compute stage
that is a submission bracket; for a vendor stage it is the vendor's event API converted through
the same clock-domain rule (compute-dataflow 4.4), reported as `gpu_ms` aggregates. The
framework never reaches into a vendor stream.

**Proposed primitive.** A `StageTimer` seam in the service: `begin(stage, sequence)` /
`end(stage, sequence)` writing into a bounded per-service ring of intervals (CPU stamps from the
injected `Clock`; GPU stamps when the stage supplies them), read at metrics-publish cadence into
the existing `CaptureMetrics`-shape record (`gpuMs`, plus per-stage fields as the record grows).
Ring overflow drops oldest and counts — profiling must never be able to stall the pipeline it
measures. Per-frame spans for traces (async.md section 8) attach by sequence stamp, so a slow
frame can be reconstructed after the fact.

**Opening slice.** With S2/S3: CPU stage timers on the fake pipeline (deterministic under
`ManualClock`, so tests assert exact interval arithmetic); the GPU bracket joins with the S7
RHI-compute stage, where the probe already exists.

## 10. Ordered slices

The compute-dataflow S1-S9 sequence
([compute-dataflow section 11.1](compute-dataflow.md)), with this docs lane inserted at its
owner-decided position. ADR-102 promotion is gated on S2; ADR-137 and heavy-memory-v1 are
priority documents, already written, taking effect when their slices land.

| Order | Slice | Content | Depends on |
|---|---|---|---|
| 1 | S1 primitives | `SpscRing`, `LatestMailbox`, `ServiceThread`, `ObservablePublisher`; pool/lease types + counters (gap 5); `DoubleBuffer` + journal type (gap 1) | — |
| 2 | S2 fake device + service skeleton | `FakeCaptureDevice`, reference service with CPU stage as a stage chain (gap 2), stage-failure drill (gap 6), CPU stage timers (gap 8), record/replay test (gap 5) | S1 |
| 3 | promotion gate | ADR-102 Accepted after S1/S2 (owner order step 1) | S2 |
| 4 | docs (this set) | ADR-137, heavy-memory-v1, this map — written now, effective with their slices | — (done) |
| 5 | S2b frame handles | `ImageData`/`ImageHandle`/`ImageStore`/`FrameSource` over the fake device | S2 |
| 6 | S3 surface in TSX | `NativeSurface` intrinsic + host, CPU upload path, redraw/visibility | S2 |
| 7 | S4 service ergonomics | survey G1-G4, G6 manifest fields | S2 |
| 8 | S5 Windows device | Media Foundation source, permission back end | S2 |
| 9 | S6 interop (export first, ADR-137) | RHI minor surface, null records, Vulkan export; conformance kernel with one user library (S7 in compute-dataflow's numbering) | ADR-137 accepted; S1 |
| 10 | S8 Linux device | V4L2/PipeWire sources, dmabuf (import direction if admitted, ADR-137 Decision 1) | S6 |
| 11 | S9/S9b handles + TSX tier | `<Image>`/`<video>` handle sources; TSX T1 pure functions | S3, #1300 |
| later | audio, sensors, mobile sources; import direction; GPU-stage brackets | per gap 8/ADR-137 criteria | above |

## 11. Open owner questions

Carried from [compute-dataflow section 11.2](compute-dataflow.md) (numbering preserved; this
lane decides none of them):

- **Q1 Scope of V1.** Camera/compute app as a V1 target, or V1 stops at S1-S3 primitives and
  surface? (Gates gaps 1-8's urgency.)
- **Q2 Thread primitive placement.** `ServiceThread` in `tessera_appfw_core` or layer 1?
- **Q3 PTX.** Driver compilation of embedded PTX acceptable, or precompiled binaries only?
  ADR-137 Decision 6 records the recommendation (precompiled only) without deciding.
- **Q4 First-party add-ons.** Any framework-shipped add-on around a vendor SDK, or seam only?
  (Gap 7 assumes seam only until answered.)
- **Q5 First GPU stage.** RHI-compute filter first (portable), or a specific vendor first?
- **Q6 Observable rate rule.** Mechanical (`maxRateHz` enforced by the publisher) or guidance?
- **Q7 TSX T1 functions.** Accept the tier, T0 only, or defer?
- **Q8 Optional services in TSX.** Manifest `optional: true` + availability field, or a
  built-in `available` observable?
- **Q9 Handles in TSX.** `tessera-image:<id>.<gen>` string scheme now, or a dedicated prop
  type after #1300?
- **Q10 Preview.** Studio shows the surface from a recorded clip by default?
- **Q11 Audio.** Real-time audio in the same primitives, or its own ADR?

**New from this map** (marked new; none silently decided):

- **NEW-1 (gap 3).** Export-first vs import-first slice order. ADR-137 proposes export first
  (no OS-producer dependency); compute-dataflow S6 currently names import first. Owner to
  confirm which the S6 slice implements.
- **NEW-2 (gap 6).** Process isolation for vendor stages: confirm it stays out of scope until
  a dedicated ADR, knowing the cost is that a vendor crash remains fatal and unrecoverable
  in-process. The alternative — deciding now — needs the ADR-024 amendment discussion.
- **NEW-3 (gap 2).** Stage-chain ceiling: is the two-shape model (same-thread chain +
  pool-posted steps joined by combinators) enough, or is there a named second consumer that
  needs a real graph? Proposed answer recorded in gap 2 (two-apps rule); owner confirmation
  wanted before any graph primitive is designed.
- **NEW-4 (gap 5).** Journal persistence: in-memory only (proposed) vs a versioned on-disk
  format a bug report can attach. Format versioning would need its own spec; deferred until a
  consumer exists.

## 12. Documents to update when slices land

[compute-dataflow.md](compute-dataflow.md) section 11.1 (S6 reworded to export-first if NEW-1 is
confirmed), [rhi.md](gpu/rhi.md) at the ADR-137 RHI minor, [native-render-surfaces.md](native-render-surfaces.md)
at S3, [media-capture-v1.md](../specs/media-capture-v1.md) sections it already names, and the
[docs index](../README.md) entries this lane adds. ADR-102's status flips only at the promotion
gate in section 10.
