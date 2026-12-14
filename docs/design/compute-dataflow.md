# Compute and device dataflow: cameras, audio, sensors and GPU compute in an app framework

Status: **accepted design** (ADR-102 Accepted 2026-12-14). Slices S1 (primitives) and S2
(capture pipeline skeleton) are implemented; S2b-S9 remain proposals in sections 5-9 unless
the text says **exists** and names a file. Companion to the
[gap survey](appfw-gap-survey.md). The behaviour contract for camera and microphone already exists as
a spec, [media-capture-v1.md](../specs/media-capture-v1.md); this note is the engineering design that sits
under it and under any other device or compute service. Statements about third-party APIs (Vulkan external
memory, compute SDKs, Media Foundation, V4L2, Android) are from memory and marked **(unverified)** where a wrong
detail would change the design; each must be checked against vendor documentation in the slice that uses it.

## 1. Question and short answer

How do apps that capture from a device and compute on it (GPU video filters, audio analysis, sensor fusion,
camera preview with live metrics) fit a framework whose UI is declared in TSX and compiled to C++?

**Short answer.** The data plane is C++ and lives in a **Service** that owns its device, its threads and its
buffers. The UI plane is TSX and sees only (a) a **NativeSurface** that the service's renderer fills, (b) a
few **small observables** (state, metrics, a stamp), and (c) **commands** (service methods). Frames never go
through TSX or through an observable. User-chosen compute libraries (CUDA is one example, with no special status) sit behind the service seam; vendor APIs are never core. TSX gets no compute
tier except, optionally, pure single-expression functions over small values, compiled to C++ and evaluated
only when their inputs change.

## 2. Constraints this design must keep (all existing rules)

| Rule | Source | Consequence here |
|---|---|---|
| Never block the UI thread; no detached tasks | AGENTS non-negotiable 12, ADR-021 | device and compute run on service-owned threads that are joined by the service's bounded stop; the UI thread only polls completions |
| Static UI idles: no presents, no busy loop | non-negotiable 11, ADR-019, [dirty-rendering.md](dirty-rendering.md) | no frames means no wakeups; a hidden preview stops the pipeline |
| No hidden allocation on frame paths | CLAUDE.md constraints | rings and buffer pools are sized at open; nothing allocates per frame |
| Native-first: no per-frame FFI, IPC or serialization; no UI objects across bridges | ADR-024 items 1-4 | frames are handles to native buffers, not serialized |
| No runtime shader compilation in production | ADR-011, ADR-028 consequences | kernels and shaders are compiled offline (SPIR-V or a library's precompiled form) |
| Static linking; MIT; permissive third-party only | ADR-012, ADR-013 | user compute libraries follow the generic rules of section 8 |
| RHI is the only GPU seam; one thread per Device until the render-thread work lands | [rhi.md](gpu/rhi.md) sections 1 and 6 | worker threads never touch `rhi::Device`; only the UI thread records and submits |
| Goldens come from lavapipe/CPU only | non-negotiable 6 | every GPU stage has a CPU reference; hardware output is never a golden |
| Windows and Linux are V1; mobile later | AGENTS V1 scope | mobile lifecycle is designed in, not built |

## 3. What exists, what does not

| Piece | State | Where |
|---|---|---|
| Service lifecycle, ordering, deadlines, `Abandoned` | **exists** | `include/tessera/appfw/service.hpp`, `service_runner.hpp` |
| `TaskScope` (coroutines on the completion queue, deadline-bounded close) | **exists** | `task_scope.hpp` |
| `WorkerExecutor` / `IoExecutor` (bounded job pools, completions on the UI queue) | **exists** | `runtime/worker_executor.hpp`, `io_executor.hpp` |
| `CompletionQueue` with a UI-thread wake once per empty-to-non-empty edge | **exists** | `runtime/async.hpp`, [async.md](async.md) section 5 |
| `Observable<T>` with coalesced flush; `useObservable` in TSX | **exists** | `appfw/observable.hpp`, [observable-render-read.md](observable-render-read.md) |
| `BackgroundCoordinator` (checkpoint on Hidden, cancel non-Continue scopes on Suspended) | **exists** | `appfw/background.hpp` |
| `PermissionService` (policy over a back end; fake only) | **exists, no real back end** | `appfw/permission_service.hpp` |
| `SurfaceRenderer` (offscreen composite through the RHI, no fence wait) | **exists, not hosted** | `rendering/gpu/surface_renderer.hpp` |
| RHI compute (1.16) and buffer-to-texture copy (1.17) | **exists** | `rhi/device.hpp`, [ADR-072](../../decisions/ADR-072-rhi-copy-buffer-to-texture.md) |
| Camera and microphone behaviour contract and fake-device test list | **exists as spec** | [media-capture-v1.md](../specs/media-capture-v1.md) |
| Long-running thread primitive, frame ring, latest-value mailbox, cross-thread observable publisher | **exists (S1)** | `appfw/service_thread.hpp`, `appfw/spsc_ring.hpp`, `appfw/latest_mailbox.hpp`, `appfw/observable_publisher.hpp` (section 4) |
| TSX `NativeSurface` intrinsic, surface host, redraw scheduling | **proposed (AF6 remainder)** | [native-render-surfaces.md](native-render-surfaces.md) |
| External memory import/export in the RHI | **proposed** | section 5.3 |
| Frame handle types (`ImageData`, `ImageHandle`, `ImageStore`, `FrameSource`) and `<Image>`/`<video>` sources | **proposed** | section 5.4 |

## 4. C++-first dataflow (proposal)

### 4.1 Roles

~~~text
 DeviceService (an appfw::Service, app or window scope)
 +-- Source      OS capture: Media Foundation, V4L2/PipeWire, Camera2, WASAPI, sensor API
 +-- Stage[]     compute: CPU reference, RHI compute, or a user-library stage
 +-- Rings       bounded queues between threads (4.3)
 +-- Sinks       SurfaceSink (pixels), ResultMailbox (data), MetricsCounters (atomics)
 +-- Control     MPSC command queue, applied between frames (4.6)
~~~

The service is the **only owner** of the device handle, the buffer pool and the threads. The UI side holds
non-owning references (the service interface, the `NativeSurfaceRef`). A stage is an internal class, not a
service: stages are wired in the service's constructor and are not resolvable by TSX.

### 4.2 Threads and ownership (new primitive: `ServiceThread`, proposal)

The framework has coroutines on a completion queue and bounded job pools. A capture or compute loop is
neither: it is a thread that runs for the life of an open device, blocks on its own wait object (a device
event, a compute-library stream, a ring), and must stop on request. Proposal:

~~~cpp
namespace tessera::appfw {                       // proposal, not in the tree
class ServiceThread {
public:
    // Starts fn(stop). stop is polled by fn and also wakes any wait the fn registered with it.
    static std::expected<ServiceThread, ServiceError> start(TaskScope& owner, ThreadConfig cfg,
                                                            void (*fn)(void*, StopToken), void* ctx);
    void request_stop() noexcept;                // idempotent; wakes registered waits
    [[nodiscard]] bool joined() const noexcept;  // poll; never joins on the UI thread
    runtime::Task<void> join(StopContext& ctx);  // awaitable on the completion queue, bounded by ctx
};
}
~~~

Rules (each mirrors an existing rule):

1. A thread is started only inside the service's `TaskScope` accounting (so "no detached tasks" stays
   structural) and counted against a small bounded budget per service.
2. `stop()` calls `request_stop()` on every thread, then awaits `join()` on the completion queue. Nothing joins on
   the UI thread. A thread that misses the stop deadline marks the service `Abandoned`; its state stays alive
   (reference-counted pipeline core) so late completions are dropped, never run against freed memory. This is the
   same trade-off `TaskScope` documents for a child that ignores its token.
3. Exceptions never leave a thread body. The body catches at its outer frame, converts to a
   `DeviceEvent{kind=Fault}` posted to the completion queue, and exits (ADR-025, ADR-050 section 4 item 5).
4. A thread may call only: its own rings, the device SDK, the compute library, OS APIs, atomics, and `CompletionQueue::post`.
   It must not touch the scene, services (no lookups: ADR-050 section 3 item 5), observables or the `rhi::Device`.

Threads of the camera example (section 9): a **capture** thread (usually owned by the OS callback, so possibly
not created by `ServiceThread` at all), a **compute** thread per GPU stream, and nothing else. Do not add a thread
for convenience: each costs a wake source and a stop path.

### 4.3 Bounded queues (new primitive: `FrameRing` and `LatestMailbox`, proposal)

Hot-path queues are single-producer single-consumer ([async.md](async.md) section 3: "no locks in the steady
state; use SPSC queues"). Two shapes cover every device case:

| Shape | Semantics | Use |
|---|---|---|
| `SpscRing<T,N>` | power-of-two capacity fixed at construction, wait-free push and pop, acquire/release only, a drop policy chosen at construction | frame handoff capture to compute, audio blocks, sensor samples |
| `LatestMailbox<T>` | one slot of "newest value"; the writer never blocks, the reader gets the newest and skips the rest (triple buffer or seqlock for small trivially-copyable T) | results for the UI, parameter snapshots, last frame for the surface |

**Drop policy (decided per ring, counted, never silent):**

| Policy | When the ring is full | Use |
|---|---|---|
| `DropOldest` | overwrite the oldest unconsumed element (the consumer then sees a gap in `sequence`) | live preview and live analysis: latency beats completeness |
| `DropNewest` | refuse the new element | a recording that prefers contiguous frames to freshness, when the source can tolerate it |
| `Reject` | return failure to the producer, which decides | producer owns its own thread and may pause or decimate (file or network source). Never used on an OS capture callback |

The producer on an OS callback **must not block**, so for cameras and microphones only `DropOldest` and
`DropNewest` are legal. A file or test source may use `Reject` and apply backpressure by pausing itself on its
own thread.

**Sizing rule.** Depth = frames the consumer may hold + one being produced + one of slack. For a camera into a
GPU stage into a surface: capture ring 3, GPU output ring 3 (producing, queued for the UI, held by the UI
render). A depth is a configuration field with that formula as its default and a debug assertion that the
buffer pool is at least the sum of the depths. **Counters** (atomics, read by the metrics publisher): pushed,
popped, dropped-oldest, dropped-newest, current depth, high-water mark.

**Audio** differs: an audio block is never dropped silently. The ring is sized in milliseconds
(for example 200 ms), an overrun is counted as an audible glitch and reported, and the audio thread never
waits on anything but the device.

### 4.4 Timestamps (proposal)

Every element carries one small header, copied by value:

~~~text
FrameMeta { uint64 sequence; int64 capture_ns; int64 enqueue_ns; int64 gpu_done_ns;
            int32 width, height; uint32 format; uint32 rotation; uint32 color_space; uint32 flags; }
~~~

1. `capture_ns` is the **device** timestamp converted once, at open, to the `runtime::Clock` domain: the source
   reports its own monotonic clock (Media Foundation sample time, V4L2 monotonic timestamp, Android sensor
   timestamp **(unverified per platform)**); the service estimates the offset at open and refreshes it slowly, and
   records the residual as a diagnostic. Nothing reads a wall clock.
2. Stage times are read from the same `Clock` (an injected interface, so tests use `ManualClock`). A GPU time
   comes from the stage's own event or timestamp query, converted the same way.
3. **Latency** = UI submit time minus `capture_ns` for the frame on screen; stage time = difference of the
   stamps. These feed the metrics record (section 6.2). They are the only per-frame statistics the UI ever
   sees, and only as aggregates.
4. Audio and video use one timebase so a recording or a visualisation can align them.
### 4.5 Zero-copy buffers and ownership

A frame is a **lease** on a buffer owned by a pool, not a copy:

~~~text
Free -> Filling (device writes) -> Ready (in a ring) -> Processing (stage) -> Ready' (next ring)
     -> Presenting (the UI's GPU submit reads it) -> Free (the submission completed)
~~~

- `FrameLease` is move-only RAII; destroying it returns the slot to the pool. A lease crosses threads only by
  moving through a ring. The pool outlives every lease (leases hold a reference to the pool core).
- **Release is by GPU completion, never by a wait.** When the UI thread submits a command list that samples an
  imported image, the lease's release is attached to that submission's completion value; the existing frames in
  flight retirement ([rhi.md](gpu/rhi.md) section 6: "resources referenced by in-flight frames retire after
  their completion value") returns it. The UI thread never calls a fence wait (non-negotiable 12).
- Buffer sources by platform (all **(unverified)** in detail; each is the slice-level check of section 10):

| Platform | Camera buffer | Import into Vulkan | Notes |
|---|---|---|---|
| Linux, V4L2 | dmabuf via buffer export (`VIDIOC_EXPBUF`) | `VK_EXT_external_memory_dma_buf` plus `VK_EXT_image_drm_format_modifier` | modifier and plane layout must be negotiated; a linear fallback is a copy |
| Linux, PipeWire | dmabuf or memfd in a stream buffer | same, plus a shared-memory CPU fallback | stream buffer count bounds the ring depth |
| Windows, Media Foundation | D3D11 texture through a DXGI device manager (a shared NT handle) | `VK_KHR_external_memory_win32` for a D3D11 texture handle type, plus an external semaphore or keyed-mutex sync | a software MF path yields system memory: CPU upload |
| Android | `AHardwareBuffer` from Camera2 `ImageReader` | `VK_ANDROID_external_memory_android_hardware_buffer` | `maxImages` bounds the ring; images must be closed promptly or the camera stalls |
| Any, no GPU interop | system memory | `Device::update_texture` rectangle upload (RHI 1.9) on the UI thread | the portable fallback, section 5.2 |
| User compute stage | the library's buffer or array (for CUDA, `cudaImportExternalMemory` and `cudaImportExternalSemaphore` **(unverified)**) | Vulkan allocates and **exports** memory and semaphores, the library **imports** them | direction matters: the library imports, the core exports, so the core never names a vendor |

A **format** the pool cannot hand to the next stage zero-copy (wrong tiling, wrong pixel format) is converted
by an explicit stage and counted (`copies_per_frame` in the metrics), so a silent copy is visible.

### 4.6 Control path (commands)

A command from TSX (`cam.open(...)`, `cam.set_gain(0.5)`) runs on the UI thread, validates, and pushes a small
POD `Command` into an MPSC bounded queue (UI thread is the only producer in practice, so SPSC suffices). The
compute thread applies commands **between frames**, so parameters are never changed mid-kernel. Parameters the
stage reads are one atomic versioned snapshot, so a frame uses a consistent set. A full command queue returns
an error value to the caller, not a block. Method return values are limited by the manifest to scalars
([services-manifest-v1.md](../specs/services-manifest-v1.md)); the outcome of a long operation arrives through
the state observable (section 6.1), not a return value.

## 5. How a frame reaches the UI

### 5.1 The pixel path

~~~text
compute thread                       UI thread (one tick)
--------------                       --------------------
output slot ready  --LatestMailbox-->  drain completion "frame_ready" (one pending flag, coalesced)
set pending flag, post completion      surface.request_redraw()           (dirty: render domain, surface rect only)
                                       frame pipeline: begin_frame(destination) -> record textured draw of the
                                         imported slot -> end_frame() (async submit, SlotBusy skips, never waits)
                                       attach lease release to the submission completion
~~~

- **At most one completion pending** per sink: the producer sets an atomic flag, posts once, and the UI
  clears the flag when it drains. A 240 fps camera on a 60 Hz display costs 60 UI-side events, not 240; the
  mailbox keeps only the newest frame and the older leases are returned (counted as `presented_skipped`).
- **Redraw policy is `onDemand`**. A new frame is a reason to redraw, exactly like a resize or a
  visibility change ([ADR-050 section 7 item 5](../../decisions/ADR-050/native-render-surfaces.md)). The surface's rectangle goes into damage like any node, so only
  that rectangle is redrawn. `continuous` is not needed and is not used.
- **Static idle holds**: no frames, no completions, no wake. A paused camera presents nothing.
- **Visibility**: the surface reports hidden, occluded or suspended; the host calls the sink's
  `set_consumer_visible(false)`; the service stops delivering to the UI, and after a grace period releases the
  device if no recording needs it (media-capture-v1 section 8). Hidden desktop apps follow the service's
  `BackgroundPolicy`.
- **Hosting gap (AF6)**: the TSX `NativeSurface`, its ref, and a host that calls the renderer from the frame
  pipeline do not exist yet ([survey](appfw-gap-survey.md) G12). Until they do, the only displayable path is a
  custom element ([ADR-028](../../decisions/ADR-028-custom-native-elements.md)) that does the same.

### 5.2 CPU upload fallback

When no import path exists (software capture, no interop extension, WebGPU), pixels travel capture thread, ring,
UI thread `Device::update_texture` (rectangle form, RHI 1.9). Costs, as arithmetic, not measurements: a 1080p RGBA
frame is 1920 x 1080 x 4 = 8.3 MB; at 30 fps that is about 250 MB/s of copy **on the UI thread**. Whether that
fits the frame budget is **to be measured** in slice S3 (a latency note, as [the 2026-11-09 measurements](../../decisions/ADR-050/appendix-measurements.md) did for
other paths). Mitigations, in order: preview at a reduced resolution; convert on the compute thread to the
surface format before the UI sees it; use buffer-to-texture copy from a persistently mapped staging buffer that a
worker fills **(open: the RHI must expose a mapped pointer for a Staging buffer that a non-UI thread may write
without touching the Device; verify in `device.hpp` before relying on it)**.

### 5.3 External image import (RHI extension, proposal)

The RHI has no import today ([survey](appfw-gap-survey.md) G11). Proposal, a minor RHI version under
[ADR-049](../../decisions/ADR-049-backend-extensibility.md) (capability-gated, so the null backend and WebGPU simply report
false):

~~~cpp
// proposal, rhi namespace; vendor-neutral, no compute-library, D3D or Android types in the public header
struct ExternalHandleDesc { ExternalHandleKind kind; /* Fd | Win32Nt | DmaBuf | AHardwareBuffer */
                            std::uint64_t value; std::uint64_t modifier; std::uint32_t planes; };
virtual bool supports_external_image_import() const;
virtual std::unique_ptr<Texture> import_external_image(const ExternalHandleDesc&, const TextureDesc&);
virtual std::unique_ptr<ExternalSync> import_external_semaphore(const ExternalHandleDesc&);
virtual ExternalHandleDesc export_image_memory(const Texture&);       // for any external consumer (a compute library, D3D12)
~~~

Ownership: the **importer** owns the new Vulkan object, the **exporter** owns the underlying memory and must keep
it alive until the importer's object retires through the frames-in-flight queue. Device loss: imported images
are dropped with the device and **re-imported** after restore; the service keeps the exporter side alive across
the restore. This is the only place a handle crosses into the RHI, as ADR-050 section 7 item 7 requires:
a per-backend extension, not a V1 core contract.

### 5.4 Handles and sources: the browser analogues (proposal)

TSX never holds bytes; it holds scalar ids, as a web page holds a `Blob` URL, an `ImageBitmap` or a `MediaStream` and
the browser holds the pixels. Proposed C++ types: `ImageData` (pixels, stride, format), `ImageHandle` (refcounted:
pixels or a GPU image, plus `FrameMeta`), `ImageStore` (id to handle, bounded) and `FrameSource` (a service-owned
producer with sinks). Three routes to the screen: (1) the fast path of 5.1, service to `NativeSurface`; (2) `<Image>`
accepting a service-published handle string instead of a URL, decoded and uploaded in C++, for stills; (3) `<video>`
fed by a `FrameSource` id once #1158 lands. Full design, lifetime rules and limits:
[frame-handles.md](frame-handles.md).

## 6. How the UI reads results

### 6.1 Observables: small, slow, stable

Rule: **an observable carries a value a human reads, at a rate a human can read.** Allowed: state, error text,
counters, a few floats, a short list. Not allowed: frames, spectra, point clouds, anything whose copy or
`operator==` is not trivially cheap (`Observable<T>` compares with `==` on every `set()` and delivers `const T&`).

~~~text
Observable<CaptureState>   { state: string, error: string, device: string }       on change only
Observable<CaptureMetrics> { fps: float, latencyMs: float, gpuMs: float, dropped: int, copies: int }  <= 4 Hz
Observable<list<DeviceInfo>>  device picker                                        on hot-plug
Observable<ResultStamp>    { sequence: int }                                       <= display rate, only for a native consumer
~~~

### 6.2 Cross-thread publish (new primitive: `ObservablePublisher<T>`, proposal)

`Observable::set()` is UI-thread only. A producer on another thread writes into a `LatestMailbox<T>` and the
publisher does the rest:

~~~cpp
template <class T> class ObservablePublisher {          // proposal
public:
    ObservablePublisher(Observable<T>& target, runtime::CompletionQueue& ui, PublishConfig cfg);
    void publish(const T& value) noexcept;   // any thread; wait-free; coalesces into the mailbox
    // On the UI thread, on completion drain or a timer tick: sets the observable once if the value changed
    // and at least cfg.min_interval passed (TimerQueue deadline, so an idle app parks).
};
~~~

At most one completion is pending (flag); `min_interval` defaults to 250 ms for metrics and 0 for state. The
timer joins the pacer deadline only while the service is running, so a stopped pipeline adds no wake.

### 6.3 Cost of a bound value

An `Observable` change costs one flush that marks only the nodes bound to it dirty (AF4, AF5): style, layout
and paint of those nodes, not of the page. The per-frame TSX cost of a **metrics** display at 4 Hz is four
small flushes per second. The cost model that matters is therefore *changes per second times bound nodes*,
not *frames per second*: this is why the rates in 6.1 are rules. Text that changes width relayouts; metrics
text should have a fixed width (tabular numerals, a min-width) so a flush is paint-only (see [dirty-rendering.md](dirty-rendering.md)
section 3 for classification).

### 6.4 Big results

Detections, histograms, waveforms and similar data stay in C++ as an **immutable snapshot**
(`shared_ptr<const Result>` or an indexed ring) published through the mailbox. Two consumers:

1. The surface renderer draws them natively (boxes over the frame) in the same `on_render` that draws the frame, so
   the overlay and the frame are always from the same sequence number.
2. A chart or custom element reads the snapshot on its own paint, and only a `ResultStamp` observable tells
   it to repaint. Chart series already use ring buffers with range damage
   ([dirty-rendering.md](dirty-rendering.md) section 8, [chart-node-v1.md](../specs/chart-node-v1.md)).

A list of **tens** of records (a "top results" table) may be a `list<T>` observable: TSX renders it with the
existing list template (windowed past the run-time threshold), at the rate of 6.1.

## 7. What TSX can and cannot do

### 7.1 Can (verified in the specs, with the limit)

| Capability | Source | Limit |
|---|---|---|
| `useService<Interface>()` for an interface in `ui/services.json` | [services-manifest-v1.md](../specs/services-manifest-v1.md) | interface only; resolved once at mount |
| Call a listed method in a **handler or effect** | same, section 3 item 2 | IR-typed arguments (scalars, string, optional, declared record); scalar or void return; no overloads; not in render |
| Read `useObservable(svc.member)` | [observable-render-read.md](observable-render-read.md), [ir-v1-expr.md](../specs/ir-v1-expr.md) 4.5 | scalar, record, list, optional, keyed; read-only; a subscription fixed at mount |
| Render a list from an observable | [ir-v1-expr.md](../specs/ir-v1-expr.md) section 5 | list reference or a filter/slice of one; key required; nesting depth 2; windowed when large |
| Display a native surface | [native-render-surfaces.md](native-render-surfaces.md) | **design only** (S3); TSX declares, C++ draws |
| Pure functions of the table | [ir-v1-expr.md](../specs/ir-v1-expr.md) 4.2 | `min max clamp abs floor ceil round toInt toFloat length formatNumber parseIntOr parseFloatOr`; no `Math.*` |

### 7.2 Cannot (and why)

| Cannot | Reason |
|---|---|
| Run per frame or from a timer | no `requestAnimationFrame`, timer animation or per-frame app hook ([ADR-090](../../decisions/ADR-090-no-imperative-animation-apis.md)); per-frame drawing is a custom native element |
| Loop over big data to compute | a `loop` repeats **nodes** over a list reference; there is no value-producing loop, `reduce` or user function body in the expression language ([jsx-subset-v1.md](../specs/jsx-subset-v1.md) section 8.3: array and object literals are restricted to a few places, no computed values) |
| Hold arrays or buffers as values | arrays are accepted as `useState` initial literals; records have literal field values; no blob or handle type ([survey](appfw-gap-survey.md) G13) |
| Call a service in render | a method result is not reactive (ADR-050 section 3.1 item 4); read an observable instead |
| Await a result | no async service call in the evaluator ([ADR-055](../../decisions/ADR-055-studio-mock-services.md) decision 3); results arrive through observables |
| Write effect bodies in TSX | effect bodies stay native (`bind::` members of the developer class, [service-injection.md](services/service-injection.md) 11.6 item 4) |
| Draw | TSX cannot draw into a surface; the developer class attaches a renderer in C++ |

The escape hatch for compute **is** the developer class (ADR-040): C++ in the generated base's `bind::` members.
It runs on the UI thread, so it follows the same rule as any handler: small and bounded. Heavy work goes to a
service.

### 7.3 A thin "TSX compute" tier (proposal, with explicit limits)

The owner question is whether TSX should be allowed to compute at all. Options, smallest first:

| Tier | What | Verdict |
|---|---|---|
| T0 | the existing pure-function table | **exists**. Enough for display formatting (`formatNumber(m.fps, 1)`), clamping, int/float conversion |
| T1 | **user pure functions**: a top-level `function f(a: float, b: float): float { return expr; }`, a single return expression over parameters, the T0 table and other T1 functions | **proposed**. Inlined at compile time into the expression (the mechanism of custom hooks, [ADR-065](../../decisions/ADR-065-custom-hooks-by-compile-time-inlining.md)); no runtime function, no call, C++ output is the expression. Evaluator and codegen share one definition |
| T2 | bounded aggregates (`sum`, `min`, `max`, `count`, `mean`) over a manifest-declared `list<number>` observable with a `maxLength` | **proposed, deferred**: O(n) at change time, n at most 256, rate-capped like 6.1. Prefer the service computing the aggregate; admit T2 only if two real apps compute the same one in TSX |
| T3 | a general interpreter, JS, loops, or a Wasm add-on runtime in production | **rejected** for compute: ADR-024 items 1-3, ADR-082 section 6 (runtime add-ons stay a spike, never on a frame path) |

T1 limits (all enforced by the compiler, each a named diagnostic):

1. one expression, no statements, no recursion, no mutual recursion (a call graph that is acyclic);
2. arguments and result are scalars, strings through the existing string functions, or declared records;
3. total expression size after inlining at most 64 nodes (so a function cannot become a program);
4. total, deterministic, no locale, time, randomness or environment (the rule of [ir-v1-expr.md](../specs/ir-v1-expr.md) 4.2);
5. evaluated only when a dependency changes (the existing binding dependency masks, [ADR-056](../../decisions/ADR-056-update-dependency-masks-and-scheduled-children.md)),
   never per frame, never in a loop template per row beyond the loop's own depth rules;
6. may not read an observable inside the function body; the call site passes values in.

Everything beyond T1 is a service method. This keeps the production rule (no scripting runtime) and gives
authors a place to put a little arithmetic without a C++ round trip.

## 8. User-supplied compute libraries (CUDA is only an example)

The framework does not pick a compute stack. A service may use any library the app developer chooses (CUDA,
OpenCL, SYCL, DirectML, a vendor SDK, ONNX Runtime, a hand-written SIMD kernel). The framework's contribution is the
**seam**, not an integration:

- **One stage interface, many implementations.** A stage is an internal class behind the service. The reference
  implementations in the tree are a CPU stage (always built, the test oracle) and an RHI-compute stage (portable,
  `supports_compute()`). Any other stage lives in the app or in an **add-on** ([ADR-082](../../decisions/ADR-082-add-on-packages-and-extension-api.md)
  tier 1) and is selected at the composition root by a capability probe. TSX names the service interface only.
- **Interop is vendor neutral.** The core offers external memory and semaphore export/import (section 5.3), which a
  CUDA, D3D12, OpenCL or other consumer can sit on; the core never names a vendor type, includes a vendor header
  or builds a vendor step. A library that cannot interoperate uses the CPU upload path (section 5.2).
- **Optional by construction.** An absent library or driver is a reported stage (`stage=cpu|rhi|user` in the metrics
  record), never a launch failure; on a Wasm preview the service is a fake (section 9.2).
- **Goldens** come from the CPU reference only (non-negotiable 6). A user stage's contract suite compares with
  the CPU reference within a stated tolerance on a hardware lane that is advisory, not gating
  ([CI policy](../../AGENTS.md#v1-platform-scope-and-ci-policy)).

**Generic notes for user-supplied compute libraries** (they restate existing rules; they are not a special case):

| Topic | Rule |
|---|---|
| License | the repository carries no third-party compute SDK. A library an add-on or app uses must be permissive and statically linkable, or be a **system component** supplied by the OS or GPU driver and loaded dynamically like the Vulkan loader (AGENTS non-negotiables 9 and 10); its license is named in the add-on manifest and in `THIRD_PARTY_NOTICES`. Redistribution terms of a proprietary SDK are the app developer's to verify **(unverified, per product)** |
| No runtime shader compilation | kernels are compiled offline and embedded (SPIR-V, or the library's own precompiled binary form). A library that compiles source text at run time (for example NVRTC or OpenCL source builds) is **not allowed in production** under ADR-011 and ADR-028. Whether a driver compiling an embedded intermediate form at load (for example PTX) is acceptable is an owner question (Q3) |
| Build, link | an optional library never enters the default presets or required CI lanes; no LGPL/GPL is linked, so LGPL camera stacks stay out of core **(unverified)** |

## 9. Permission, lifecycle, device loss

### 9.1 Permission model

`Permission::Camera` and `Permission::Microphone` exist; `PermissionService` implements the policy (never prompts when
granted or permanently denied, coalesces concurrent requests, rejects an undeclared permission). Flow for a
device service:

1. The project declares the permission in `tessera.json` ([permissions-v1.md](../specs/permissions-v1.md) section 7);
   undeclared is `NotDeclared` before the platform is asked.
2. The service **starts without hardware** (cheap, `required=false`). `open()` is a command; the service resolves
   `PermissionService` in its own `start()` (the only legal place besides mount) and requests just in time.
3. Outcomes map to the `CaptureState` observable: `needs_permission`, `denied`, `denied_permanently` (TSX shows
   a button that opens settings through the shell service), `restricted`, `ready`. **No platform back end exists
   today** ([survey](appfw-gap-survey.md) G7): the first slice that opens real hardware must ship the Windows
   back end, and the state must be an observable so TSX can render it.
4. A capture service never prompts by itself and never opens hardware before `Granted` (media-capture-v1 section 7).
5. Linux desktop is `Granted` without a prompt unless a portal gates the device (permissions-v1 section 8).

### 9.2 Device lost, hot-unplug, driver faults

~~~text
Ready -> (capture error: device removed)         -> DeviceLost  -> (devices_changed) -> app reopens
Ready -> (compute fault: library error, TDR)     -> StageFailed -> fallback stage or Failed
Ready -> (Vulkan DeviceLost from SurfaceRenderer)-> SurfaceLost -> rebind() after restore, re-import images
~~~

- Every fault is caught at the thread's outer frame and posted as a value (ADR-025). The service moves to the
  matching state, **drains** its rings (leases return to the pool), stops its threads cooperatively, and keeps the
  last presented frame or a placeholder so the UI does not flash.
- **Hot-unplug**: the OS reports removal on the capture thread or through a devices-changed event; pending
  calls complete with `device_lost` (media-capture-v1 section 9); the service never reopens by itself, the app
  decides (the camera indicator must follow a user action, media-capture section 8).
- **GPU stage lost**: a library error may be sticky for its context; the stage destroys the context, reports
  `StageFailed`, and the service may reselect a stage from the chain (section 8). It never retries in a loop.
- **Vulkan device lost**: `SurfaceCompositeStatus::DeviceLost` already exists; imported images are re-imported after
  the device restore; exporters persist (section 5.3).
- Everything above is scripted by the **fake capture device**: a replay with an injected clock that can raise a
  loss at frame M and an interruption at frame N (media-capture-v1 section 11); the same fake drives CI and Studio.

### 9.3 Lifecycle, desktop and mobile

| State | Desktop | Mobile (post-V1, designed in) |
|---|---|---|
| Visible, Active | run | run |
| `Hidden` | service `BackgroundPolicy` decides; for a camera default `Pause`: stop delivering, release the device after a grace period | release the camera (the platform requires it) |
| `Suspended` | n/a (desktop does not suspend) | cancel scopes whose policy is not `Continue`; threads stop through the stop path; the app reopens on return |
| Termination | stop within the service deadline; threads joined or `Abandoned` | same, with the platform grace period |

A background-audio app declares `Continue` for its audio service only. Sensors follow the same table. OS-scheduled
headless capture is out ([background-work.md](background-work.md) section 6).

## 10. Worked example: camera, compute filter, UI surface and metrics

### 10.1 The pieces

~~~tsx
// CameraPage.tsx  (UI plane; useRef<NativeSurface> is design only until S3)
export function CameraPage() {
  const cam = useService<CameraPipeline>();
  const state = useObservable(cam.state);
  const m = useObservable(cam.metrics);
  const devices = useObservable(cam.devices);
  const view = useRef<NativeSurface>(null);
  useEffect(bind::attach_view, []);                      // C++: attaches the surface renderer
  return (
    <View className="page">
      <NativeSurface ref={view} redraw="onDemand" className="preview" />
      <Text className="metrics">{formatNumber(m.fps, 1)} fps  {formatNumber(m.latencyMs, 1)} ms  stage {m.stage}</Text>
      {devices.map(d => (<Button key={d.id} onClick={() => cam.open(d.id, 1920, 1080, 30)}>{d.label}</Button>))}
      {state.state == "denied_permanently" ? <Button onClick={() => cam.open_settings()}>Open settings</Button> : null}
    </View>
  );
}
~~~

~~~json
{ "version": 1, "services": [ { "id": "demo.camera", "name": "CameraPipeline",
  "cpp": { "type": "demo::CameraPipeline", "header": "demo/camera_pipeline.hpp" },
  "methods": [
    { "name": "open", "params": [ {"name":"device","type":"string"}, {"name":"w","type":"int"}, {"name":"h","type":"int"}, {"name":"fps","type":"int"} ], "returns": "void" },
    { "name": "close", "params": [], "returns": "void" },
    { "name": "set_gain", "params": [ {"name":"value","type":"float"} ], "returns": "void" },
    { "name": "open_settings", "params": [], "returns": "void" } ],
  "observables": [ { "name": "state", "type": "CaptureState" }, { "name": "metrics", "type": "CaptureMetrics" },
                   { "name": "devices", "type": "list<DeviceInfo>" } ] } ] }
~~~

~~~cpp
// C++ plane (developer-owned). The interface is what TSX names; the implementation owns everything else.
class CameraPipeline {                                  // abstract, kServiceId = "demo.camera"
public:
    static constexpr tessera::appfw::ServiceId kServiceId = tessera::appfw::service_id("demo.camera");
    virtual void open(std::string_view device, int w, int h, int fps) = 0;   // UI thread, returns at once
    virtual void close() = 0;
    virtual void set_gain(float value) = 0;
    virtual void open_settings() = 0;
    virtual tessera::appfw::Observable<CaptureState>&   state() = 0;
    virtual tessera::appfw::Observable<CaptureMetrics>& metrics() = 0;
    virtual tessera::appfw::Observable<std::vector<DeviceInfo>>& devices() = 0;
    virtual void attach_surface(SurfaceSink& sink) = 0;                       // called from bind::attach_view
protected: ~CameraPipeline() = default;
};
~~~

### 10.2 Thread diagram

~~~text
 OS capture thread          compute thread (ServiceThread)         UI thread                 timer (UI, 4 Hz)
 -----------------          ------------------------------         ---------                 ----------------
 MF/V4L2 callback           pop(ring A)  <---- DropOldest depth 3
   stamp capture_ns           import dmabuf/NT handle (cached)
   FrameLease -> push A       lib stream: wait ext semaphore
   (no alloc, no wait)        kernel: denoise + sobel (offline-built)
                              signal ext semaphore
                              out slot (ring B, depth 3) --LatestMailbox--+
                              counters (atomics)                          |
                              set frame_ready flag, post completion ----> drain completions (budgeted)
                                                                          surface.request_redraw()
                                                                          pipeline: begin_frame / textured draw of
                                                                            imported slot / end_frame (async submit)
                                                                          release lease at submit completion --> ring B slot Free
                                                                                                   publisher.tick: read atomics,
                                                                                                   Observable<CaptureMetrics>.set()
 command queue (UI -> compute): open/close/set_gain, applied between frames
~~~

### 10.3 One frame, in order

1. Camera completes a buffer; the OS callback stamps `capture_ns`, wraps the buffer in a `FrameLease` and pushes it
   into ring A (`DropOldest`, depth 3). Cost: a few atomics.
2. The compute thread pops, imports the buffer once per pool slot (cached by buffer id), waits the external
   semaphore on the library's stream (GPU-side, not a CPU wait), runs the kernels into a Vulkan-exported image from
   ring B, signals the semaphore and writes the output slot into the latest mailbox.
3. It sets the pending flag and posts one completion if none is pending. If the flag was already set, nothing posts.
4. The UI thread drains the completion within its per-tick budget, calls `request_redraw()` if the surface is
   visible and `Active`, and the frame pipeline draws the quad sampling the imported image, waiting on the
   semaphore **in the GPU submission**. The release of ring B's slot is bound to that submission's completion.
5. The metrics timer, 4 Hz, reads the counters and publishes one `CaptureMetrics` if it changed.
6. If the user hides the window: the surface reports hidden; the sink stops posting; after the grace period the
   service closes the device, the pipeline drains, the process is idle.

### 10.4 Tests (headless, deterministic)

Fake capture device with `ManualClock` and a generated pattern; CPU-reference stage; asserts: ring policies and
counters (property tests), a frame is presented once per tick at most, hidden surface causes zero submissions,
device loss at frame M drains the rings and returns every lease, stop meets its deadline with a stuck thread
(marks `Abandoned`, no use after free), allocation counter zero in steady state, `ObservablePublisher` posts at most
one completion per interval. User-stage CI: output within tolerance of the CPU reference on an advisory lane.

## 11. Phased slices and open owner questions

### 11.1 Slices (each: behaviour, tests, docs; headless first)

| Slice | Work | Acceptance |
|---|---|---|
| S1 primitives | `SpscRing`, `LatestMailbox`, `ServiceThread`, `ObservablePublisher` in `tessera_appfw_core` | property tests under `ManualClock`; allocation counter; stop deadline with a stuck thread; TSAN-clean on the Linux lane |
| S2 fake device and service skeleton | `FakeCaptureDevice` (spec section 11), a reference `CapturePipeline` service with CPU stage, state and metrics observables | contract tests 1-13 of media-capture-v1 section 12 against the fake; services manifest and `services.d.ts` for it |
| S2b frame handles | `ImageData`, `ImageHandle`, `ImageStore`, `FrameSource` with the fake device as source; no TSX yet | bounded store and eviction tests; stale id resolves to none; lease returns to pool |
| S3 surface in TSX | `NativeSurface` intrinsic, ref lowering, surface host in the app layer, CPU upload path, `request_redraw` and visibility | null RHI records draws; idle surface presents nothing; lavapipe golden of a composited frame; **UI-thread upload cost note** |
| S4 service ergonomics | survey gaps G3, G4, G6 (command result convention, optional service, error observable) and G1/G2 (manifest-first interface generation, declarative root) as manifest fields | compiler tests; one sample uses them |
| S5 Windows device | Media Foundation source, the Windows `PermissionBackend`, `Permission` state as an observable | opt-in manual lane with hardware; fake covers CI |
| S6 external image import | RHI extension under ADR-049 (Vulkan win32/fd; null and WebGPU report false) | conformance entry; import of a producer-exported image; device-loss re-import |
| S7 compute stages | RHI-compute filter stage, then the interop contract proven with one user library (any) | add-on conformance; CPU-oracle comparison; advisory hardware lane |
| S8 Linux device | V4L2 and PipeWire sources, dmabuf import | Linux lane with a loopback/virtual device |
| S9b handle sources in TSX | `Image src` handle scheme (needs #1300 URL sources first), `<video source>` with #1158 | paint-sink resolution test; rate diagnostic; golden of a handle image on lavapipe |
| S9 TSX T1 | user pure functions (section 7.3) | compiler + evaluator + codegen parity tests |
| later | audio and sensors on the same primitives; Android and iOS sources; worker-rendered surfaces after the render-thread work | per spec |

S1 and S2 need no GPU and no OS API; they can start immediately and unblock the rest.

**S2 implementation status (2026-12-14, branch `feat/compute-service`).** The fake device and the
reference service exist in `tessera_appfw_capture` (`src/appfw/CMakeLists.txt`): `FakeCaptureDevice`
(`include/tessera/appfw/capture_fake.hpp`, spec section 11 - scripted device list, generated pattern
frames, `ManualClock` pacing, interruption at frame N, device loss at frame M, call recording) behind
the `CaptureBackend` seam (`capture_backend.hpp`), and `CapturePipelineService`
(`capture_pipeline.hpp`) with the CPU stage oracle (`capture_stage.hpp`), the bounded frame pool
(`capture_pool.hpp`, design 4.5 simplified to CPU leases), the DropOldest ring and MPSC command queue
(design 4.3/4.6), the permission gate on `PermissionService::status(Permission::Camera)` (never open
before `Granted`), state/metrics/devices/error/level observables (design 6.1/6.2, with a hand-rolled
coalescing publisher as the interim `ObservablePublisher` replacement point), and device-loss drain
(design 9.2). The compute loop runs on an interim member thread joined in `stop()`
(`capture_pipeline_thread.cpp`); S1's `ServiceThread` replaces it without touching the seam, and the
ring/publisher are likewise marked S1 replacement points. Contract tests 1-13 of
[media-capture-v1.md](../specs/media-capture-v1.md) section 12 run against the fake in
`tests/unit/capture_contract_tests.cpp` (ctest `appfw_capture`), with tests 5, 6 and 7 in their
simplified CPU shapes (still result shape + busy, metering coalescing, bounded drop-counted pool/ring)
and test 4's rotation re-apply proven as "no reopen" rather than pixel rotation. The services manifest
and `services.d.ts` for the pipeline are **not** in this slice (S4 ergonomics); ADR-102 stays Proposed.

### 11.2 Owner questions

1. **Scope of V1.** Is a camera/compute app a V1 target, or does V1 stop at the primitives (S1, S2) and the
   surface (S3)? The platform scope says Windows and Linux; the media specs say "Big Step F".
2. **Thread primitive placement.** `ServiceThread` in `tessera_appfw_core` (proposed), or in layer 1 next to `TaskScope`?
3. **PTX.** Is driver compilation of embedded PTX acceptable under the "no runtime shader compilation" rule
   (section 8), or must the library ship only precompiled binaries for a fixed list of targets?
4. **User-library add-ons.** Does the framework ship any first-party add-on around a vendor compute SDK, or only the seam (RHI extension plus the stage interface) with libraries left to apps and community add-ons?
5. **First GPU stage.** Should it be the RHI-compute filter (portable) so that vendor libraries are an
   optimisation, or is a specific vendor the first target?
6. **Observable rate rule.** Make the 6.1 rule mechanical (a manifest `maxRateHz` on an observable, enforced by the
   publisher), or keep it guidance?
7. **T1 user functions.** Accept the tier of 7.3 (single-expression, 64 nodes), accept only T0, or defer?
8. **Optional services in TSX.** Syntax for G4: a manifest `optional: true` plus an availability field, or a built-in
   `available` observable on every service?
9. **Handles in TSX.** Accept the `tessera-image:<id>.<gen>` string scheme for `Image src` (5.4 path 2) and a `source` id string for `<video>` (path 3), or require a dedicated prop type once #1300 defines URL sources?
10. **Preview.** Should Studio show the surface from a recorded clip (a fake source) by default?
11. **Audio.** Is real-time audio (device callback thread, ring sized in ms) in scope of the same primitives, or its own ADR?

## 12. Documents to update when accepted
[ADR-050 roadmap](../../decisions/ADR-050/roadmap-questions-and-follow-up.md) (an AF9 line), [services/](services/README.md), [native-render-surfaces.md](native-render-surfaces.md) section 10.4, [media-capture-v1.md](../specs/media-capture-v1.md), [rhi.md](gpu/rhi.md) when S6 starts.
