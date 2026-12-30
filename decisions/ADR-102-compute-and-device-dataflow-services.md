# ADR-102: Device and compute apps are C++ services with bounded dataflow; frames reach the UI as handles, never as TSX values

- Status: Accepted
- Date: 2026-12-08
- Area: runtime
- Issues: none
- Evidence: Accepted (S1/S2 landed, S2b handle types partly landed (#1837), S3-S9 future): [capture_pipeline.cpp](../src/appfw/capture_pipeline.cpp) and the device/compute service modules implement the first dataflow slices.
- Related: [ADR-050](ADR-050/README.md) (services, task scopes, observables, native surfaces),
  [ADR-028](ADR-028-custom-native-elements.md) (custom elements, no runtime shader compilation),
  [ADR-049](ADR-049-backend-extensibility.md) (RHI versioning), [ADR-082](ADR-082-add-on-packages-and-extension-api.md) (add-ons),
  [ADR-024](ADR-024-native-first-boundaries.md) (no per-frame bridges), [ADR-021](ADR-021-async-runtime.md) (never block the UI thread),
  [ADR-019](ADR-019-power-aware-runtime.md) (power), [ADR-072](ADR-072-rhi-copy-buffer-to-texture.md),
  [media-capture-v1.md](../docs/specs/media-capture-v1.md),
  [compute-dataflow.md](../docs/design/compute-dataflow.md) (the design), [frame-handles.md](../docs/design/frame-handles.md),
  [appfw-gap-survey.md](../docs/design/appfw-gap-survey.md) (the gaps this answers)
- Terms: **device service** = an ADR-050 Service that owns a capture device, its threads, buffer pool and optional compute
  stages. **Ring** = a bounded single-producer single-consumer queue with a declared drop policy. **Handle** = a
  reference-counted, move-cheap name for pixels (CPU or GPU) held in C++; TSX holds only its scalar id.
  **Stage** = one compute step behind the service seam, implemented by the CPU reference, the RHI, or a user library.
- History: Accepted (2026-12-14, owner-approved processing order). Promoted from Proposed once slices S1 (compute primitives) and S2 (capture pipeline skeleton with fake device) landed green; slices S2b-S9 remain future work under this decision.

## Context

Apps that capture from a camera, microphone or sensor and compute on the data (GPU filters, analysis, live metrics) fit
neither the expression language of TSX nor the coroutine-on-completion-queue model of ADR-050 as it stands. The
[survey](../docs/design/appfw-gap-survey.md) found the service, scope, observable and surface foundations in place and
named the missing pieces: a long-running thread primitive (G8), a cross-thread publish helper (G9), a frame ring (G10),
external image import in the RHI (G11), the TSX surface and its host (G12), a permission back end and reactive permission
state (G7). The owner also asked for the web's handle model (Blob URLs, ImageBitmap, VideoFrame, MediaStream) for pixels,
and for compute libraries to be the user's choice (CUDA is only an example).

## Decision

1. **The data plane is C++ inside a Service.** A device service owns the device, its threads, buffers and stages; it
   starts without hardware, opens on a command, and follows the ADR-050 lifecycle and the Hidden/Suspended policy.
2. **Three small primitives in the app framework** (proposal): `ServiceThread` (owned, cooperative stop, joined by the
   awaitable bounded stop, never on the UI thread), `SpscRing` / `LatestMailbox` (fixed capacity, wait-free, declared
   drop policy: DropOldest, DropNewest, Reject; never block an OS callback; counted), `ObservablePublisher` (cross-thread,
   one pending completion, minimum interval).
3. **Pixels reach the UI as handles, by three routes**: service to `NativeSurface` (fast path: one coalesced
   `request_redraw()` per new frame, static idle), `<Image>` given a service-published handle string (stills, decoded in
   C++), and `<video>` fed by a `FrameSource` id (not built; ADR-138 does not decide it). TSX never holds bytes; the IR gets no blob type.
4. **Results reach the UI as small, slow observables** (state, error, metrics at most 4 Hz, a stamp); large results stay in
   C++ as immutable snapshots read by native consumers. A rate rule bounds changes per second.
5. **Zero-copy is a vendor-neutral RHI extension** (external image and semaphore import/export, capability-gated, ADR-049
   minor version). The core never names a vendor compute API. Release of a leased buffer is bound to GPU submission
   completion, never a wait. A CPU upload path is the portable fallback.
6. **Compute libraries are the user's choice.** The seam is the stage interface plus the RHI interop. The tree ships a
   CPU reference and an RHI-compute stage. Any other library lives in the app or an ADR-082 add-on and must obey the existing
   rules: permissive and statically linkable or a system component, no run-time source compilation (offline-built
   kernels only), goldens from the CPU reference only, optional builds never in required CI.
7. **TSX stays declarative.** It binds observables, calls service methods and shows a surface or a handle. A compute tier
   beyond today's pure-function table is limited to **T1** (proposed): single-expression user functions inlined at
   compile time, at most 64 nodes after inlining, no recursion, evaluated only on dependency change. Aggregates over lists
   (T2) are deferred; a general interpreter is rejected.
8. **Permission and faults use existing services.** `PermissionService` gates open; the first real-hardware slice ships a
   platform back end and exposes state as an observable. Faults are values caught at the thread's outer frame; device
   loss drains rings, returns leases and never reopens by itself.

## Consequences

Positive: one pattern for camera, audio, sensors and compute; the UI thread does no pixel work on the fast path; TSX cost is
bounded by changes per second; vendor lock-in stays out of core; every stage is testable with a fake device and a manual clock.
Negative: three new primitives and an RHI extension to maintain; thread ownership adds an Abandoned-with-live-thread case
(mitigated by a reference-counted pipeline core); the UI-thread upload fallback costs memory bandwidth (to be measured);
the handle string scheme for `Image` needs the #1300 URL-source decision first.

## Alternatives considered

- **Frames as TSX or observable values.** Rejected: copies, `operator==` cost, ADR-024 serialization.
- **Coroutine-only pipelines on the completion queue.** Rejected for per-frame loops: wake and allocation costs, and blocking
  device waits need a thread.
- **A general TSX scripting or Wasm compute tier.** Rejected for production (ADR-024, ADR-082 section 6).
- **A first-class CUDA integration in core.** Rejected: vendor lock, license, build cost; the vendor-neutral interop covers it.
- **Worker-thread rendering.** Out of scope; waits for the render-thread work ([rhi.md](../docs/design/gpu/rhi.md) section 6).

## Open questions

Listed in [compute-dataflow.md](../docs/design/compute-dataflow.md) section 11.2 (V1 scope, primitive placement, driver
compilation of embedded intermediate code, first-party add-ons, first GPU stage, rate rule, T1, optional services, handle
strings, preview source, audio).

## Follow-up

Slices S1 to S9b in [compute-dataflow.md](../docs/design/compute-dataflow.md) section 11.1; an AF9 line in the ADR-050 roadmap
and a note in [native-render-surfaces.md](../docs/design/native-render-surfaces.md) section 10.4 when accepted.
