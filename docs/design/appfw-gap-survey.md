# App framework gap survey (AF1-AF8, open questions, C++ services in TSX)

Status: survey of the code and documents at commit a5005aa8 (2026-12-08). It decides nothing; the
proposals it points at live in [compute-dataflow.md](compute-dataflow.md) and
[ADR-102](../../decisions/ADR-102-compute-and-device-dataflow-services.md) (Proposed). Everything
below that says implemented cites a file that exists in the tree; "design only" means a document
describes it and no code does. Statements about third-party systems are marked **(unverified)**.

Inputs: [ADR-050](../../decisions/ADR-050/README.md) (all parts),
[app-framework-open-questions.md](app-framework-open-questions.md),
[services/](services/README.md), [async.md](async.md), [background-work.md](background-work.md),
[services-manifest-v1.md](../specs/services-manifest-v1.md),
[native-render-surfaces.md](native-render-surfaces.md), ADR-028, ADR-049, ADR-082, and the headers under
`include/tessera/appfw/`.

## 1. Legend

| Mark | Meaning |
|---|---|
| Implemented | code, tests and the document agree; a contract fake exists where the ADR asks for one |
| Partial | the core contract exists; named pieces are missing |
| Design only | spec or design text, no code |
| Missing | nothing in code or documents |

## 2. The AF1-AF8 roadmap, slice by slice

ADR-050 [roadmap](../../decisions/ADR-050/roadmap-questions-and-follow-up.md) lists the slices and their
acceptance lines.

| Slice | Verdict | Evidence | What is missing |
|---|---|---|---|
| AF1 services | Implemented | `service_id.hpp`, `service_context.hpp` (frozen registry, parent chain, in-frame lookup audit), `service.hpp` (state machine, `ServiceRegistration` with `depends_on` and `required`), `service_runner.hpp` with `src/appfw/service_runner*.cpp`; tests `appfw_service_context_tests`, `appfw_service_tests`, `appfw_service_runner_tests` | `StartPhase` (P1/P3/P5) and `BackgroundPolicy` are not fields of `ServiceRegistration`; `ServiceRunner` runs one sequence (its header defers concurrent starts and phases to AF3) |
| AF2 task scopes, timers | Implemented | `task_scope.hpp` (bounded children, deadline-bounded `close()`), `runtime/timer_queue.hpp`, design [background-work.md](background-work.md); tests `appfw_task_scope_*` | none for the ADR acceptance line. A scope can hold coroutines only; there is no helper for a long-running OS thread (section 5, gap G8) |
| AF3 lifecycle | Implemented, one rung open | `lifecycle.hpp`, `lifecycle_script.hpp`, `application.hpp`, `window_registry.hpp`, `background.hpp` (`BackgroundCoordinator`: checkpoint on Hidden, cancel non-Continue scopes on Suspended), `src/app/window_lifecycle*.cpp`; tests `appfw_lifecycle_*`, `appfw_background_tests`, `appfw_window_registry_tests` | the [open-questions](app-framework-open-questions.md) section 3 single-loop/shared-device refactor (one `RuntimeLoop` and one `rhi::Device` per `Application`) is not evidenced in the tree: `WindowRegistry` states it owns no window, device or scene |
| AF4 observables | Implemented | `observable.hpp` (coalesced per flush, allocation-free `set()`, RAII `Subscription`), design [observable.md](observable.md); tests `appfw_observable_*` incl. an allocation counter | the debug change trace of open-questions section 6.1 is not present in `observable.hpp` |
| AF5 codegen and TSX injection | Implemented | `src/compiler/services/` (manifest reader, `services.d.ts` typings), IR `CallService` action (`compiler/ir/action.hpp`), evaluator `ServiceCallSink`, codegen `emit_expr_actions.cpp`, `useObservable` ([observable-render-read.md](observable-render-read.md)), `find_missing_services` in `service_requirements.hpp`; tests `services_*`, `codegen_services_*`, `appfw_service_requirements`; sample `samples/notes` | designer UI still needs to read `ui/services.json` from the open project and drive the preview (section 4, G5) |
| AF6 native surfaces | Partial | `rendering/gpu/surface_renderer.hpp` + `src/rendering/gpu/surface_renderer.cpp` (offscreen composite through the RHI, `SlotBusy` instead of a fence wait, `rebind()` after resize/restore), `hal/surface.hpp` (`hal::NativeSurface`: borrowed, non-owning, weakly observed); tests `tests/gpu/surfaces/native_surface_*`, `tests/unit/hal/native_surface_tests.cpp` | design [native-render-surfaces.md](native-render-surfaces.md) section 10.4 says it plainly: the TSX `NativeSurface` intrinsic and `useRef` lowering, the `NativeSurfaceRef` (node id + generation), the ADR-028 hook set (attach/resize/visibility/render/input/device-lost/detach), redraw scheduling and damage, and `inline` composition do not exist. `SurfaceRenderer` is referenced only by tests and `rendering/gpu`, not by `src/app` or `src/ui` |
| AF7 storage | Implemented | `storage.hpp`, `storage_atomic.cpp`, `storage_migration.cpp`, `filesystem_fake.hpp`; tests `appfw_storage_*` | none for the acceptance line |
| AF8+ modules | Partial, by module | table below | platform back ends |

AF8+ modules:

| Module | Verdict | Evidence | Missing |
|---|---|---|---|
| navigation, restore | Implemented | `navigation_*.hpp`, `saved_state.hpp`, `router_service.hpp` | none noted |
| i18n | Implemented | `i18n_*.hpp`, `message_format*.cpp`, `plural_rules.cpp` | none noted |
| net (HTTP) | Partial | `net_client.hpp`, `net_fake.hpp`, WinHTTP (`src/appfw/windows`), libcurl (`src/appfw/curl`) | browser `fetch`, Apple, Android back ends |
| sql | Implemented | `sql.hpp`, `src/appfw/sqlite/` | Wasm durability (open-questions section 4) |
| secret store | Partial | `secret_store.hpp`, Credential Manager, Secret Service | Apple, Android |
| shell (clipboard, dialogs, open URL, drop) | Partial | `shell*.hpp`, Win32 and portal back ends, Android tests | tray item owner module; see [tray-apps.md](tray-apps.md) |
| permissions | Partial | `permission.hpp` (`Camera`, `Microphone`, `Location`, `Notifications`, `PhotoLibrary`, `FileAccess`), `permission_service.hpp` (state table, coalescing, declaration check, cancellation, per-permission state/name/usable observables published from the seed, request answers and `refresh()`), `permission_fake.hpp`; tests `permissions_*` | **no platform back end**: the fake is the only one that ships. Reactive state landed (G7 closed for state publication); the TSX manifest entry for the keyed cells is a later slice |
| notifications | Partial | `notification_service.hpp`, `notification_fake.hpp` | platform back ends, push |
| OS-scheduled background jobs | Partial | `background_job.hpp` (`JobScheduler` seam, `JobContext`), `background_job_host.hpp` (`HeadlessJobHost`), `background_job_fake.hpp` | WorkManager/BGTaskScheduler adapters (Big Step F), after V1 (#1043) |
| media capture | Partial | [media-capture-v1.md](../specs/media-capture-v1.md), [media-components-v1.md](../specs/media-components-v1.md), `media_capture_service.hpp`, `capture_backend.hpp`, `capture_pipeline.hpp`, `capture_fake.hpp` (`FakeCaptureDevice`); tests `appfw_media_capture`, `appfw_capture` | real OS back ends (Media Foundation, V4L2/PipeWire, Camera2, AVFoundation) and the `CameraPreview` node/surface host |
| sensors / geolocation | Partial | `sensor.hpp` (seam), `sensor_ring.hpp`, `sensor_fake.hpp`, `sensor_hub.hpp` (`SensorHub`/`SensorBackendHub`: latest + stream modes, refcounted power, `Suspended` pause, geolocation permission gate, TSX scalar builtin); tests `sensor_*` in `appfw_sensor`; spec [sensors-v1.md](../specs/sensors-v1.md) | no platform back end (the fake is the only one that ships); motion streams are C++-only in TSX (scalar fix cells only) |
| updates | not surveyed | | |

## 3. The nine open questions

All nine were accepted on 2026-11-12 ([answers](app-framework-open-questions.md)). Status of the code behind
each answer:

| # | Answer | State |
|---|---|---|
| 1 | tray apps V1, OS-scheduled work later with seams | Seams landed (`HeadlessJobHost`, `JobScheduler`, zero-window `Application`); no OS adapter. `BackgroundTask` is realised as `BackgroundJob` |
| 2 | app and window scopes, parent chain | Implemented (`ServiceContext` parent pointer) |
| 3 | N windows on desktop | Registry and aggregation implemented; single loop and device refactor not evidenced |
| 4 | opt-in SQLite | Implemented (`src/appfw/sqlite`) |
| 5 | platform HTTP stacks | WinHTTP and libcurl implemented; others not |
| 6 | observables plus `useObservable` in render | `useObservable` implemented, including list, optional and keyed observables; debug trace absent |
| 7 | `Application` owns P1-P5, `AppLifecycle` service | `Application` implemented; whether the JSX `AppLifecycle` service is wired was not verified |
| 8 | default modules | storage, navigation, restore, i18n implemented |
| 9 | no worker rendering or OS sub-surfaces in V1 | holds: [rhi.md](gpu/rhi.md) section 6 still says one thread per device until the render-thread work lands; the `on_render` restriction ("own resources and the context only") is a documented rule with no enforcing code since no host exists |

Document drift noticed: [services/README.md](services/README.md) still calls `src/services/*` placeholders and
[threading-and-memory.md](threading-and-memory.md) section 1 puts custom-element `on_render` on a render
thread, while ADR-050 section 7 item 4 renders on the UI thread in V1. Neither blocks this work; both
should be reconciled when AF6 completes.

## 4. Backend services written in C++ and injected into TSX

### 4.1 The path that exists today

1. The developer writes an abstract interface with `static constexpr ServiceId kServiceId` and a concrete
   implementation (`samples/notes/src/notes_service.hpp` pattern).
2. The developer hand-writes `ui/services.json` ([services-manifest-v1.md](../specs/services-manifest-v1.md)): id,
   TSX name, C++ type and header, methods with IR-typed parameters, and `observables` (scalar, record, list,
   optional, keyed). An add-on package may contribute the same file (ADR-082, implemented per
   [add-on-manifest-v1.md](../specs/add-on-manifest-v1.md)).
3. TSX calls `useService<Name>()` and `svc.method(args)` in handlers, and `useObservable(svc.member)` in render.
   The compiler type-checks against the manifest and emits `services.d.ts`; codegen emits a typed pointer cached
   at mount and a `static_assert` on the id.
4. The composition root creates the service, calls `provide<Interface>(impl)` on a `ServiceContext`, registers
   it with the `ServiceRunner`, hands the union of `required_services()` to `Application::require_services`, and
   launch fails before P4 with every missing provider listed.
5. Tests build a fresh context with fakes under the same ids (`*_fake.hpp` pattern).

### 4.2 Gaps

Severity: **B** blocks a device or compute app, **H** high friction, **M** medium, **L** low.

| # | Gap | Sev | Evidence and detail |
|---|---|---|---|
| G1 | **Manifest and C++ interface drift.** `services.json` is hand-written; the compiler reads the manifest, never the header. Only the id is checked (`static_assert`). A signature mismatch surfaces later as a C++ error inside generated code | H | [services-manifest-v1.md](../specs/services-manifest-v1.md) section 3 item 5. No generator, no checker |
| G2 | **No declarative composition root.** Which implementation provides which interface, its dependencies, `required` flag and start phase are C++ only (`app_root.cpp` in the notes sample). A TSX-centric developer cannot declare a service end to end | H | `ServiceRegistration` has no phase or policy fields; manifest has no `cpp.impl` |
| G3 | **No asynchronous command result.** A manifest method returns a scalar or `void` synchronously, called from a handler. ADR-055 decision 3 says no async service call exists in the evaluator. A command such as "open camera" has no typed completion in TSX except by convention (an observable the service updates) | H | [ir-v1.md](../specs/ir-v1.md) `CallService`; ADR-055 |
| G4 | **No optional service in TSX.** `useService` requirements are validated at startup and a missing one refuses launch. A service that may be absent on a platform (no camera, no CUDA) has no `useService` form, and a failed optional service leaves `find<T>()` null only in C++ | H | ADR-050 sections 3 item 6 and 4 item 5; [services-manifest-v1.md](../specs/services-manifest-v1.md) has no optional marker |
| G5 | **Preview and mock path incomplete.** The mock sandbox, transpiler, trace and console exist ([studio-mock-services-v1.md](../specs/studio-mock-services-v1.md) section 15) but ADR-055 decision 9 (iii) (a service call path in the preview) has not landed: "no surface may claim a mock changes a previewed frame". The mock spec does not mention observables at all, so a mock cannot drive `useObservable` values; the Wasm preview has no per-interface recording fake wired to observables | B for Studio | ADR-055; ADR-050 section 3.1 item 6 |
| G6 | **Error path is by convention.** Methods cannot return errors; exceptions stop at the service boundary and a failed required service goes to the root boundary. Nothing standardises a per-service error/state observable that TSX can show, and ADR-025's async-errors-as-values route targets component boundaries, not a service | H | `service.hpp` (`Failed`); [error-boundaries-v1.md](../specs/error-boundaries-v1.md) |
| G7 | **Permission has no platform back end; reactive state landed.** `PermissionService` is complete policy over a fake and now publishes per-permission `Observable<PermissionState>` cells (with the string-name and usable scalar cells TSX binds) from every state transition, so "permanently denied — open Settings" renders without a hand-written wrapper. What remains is the platform back end itself and the manifest entry | B for camera | `permission_service.hpp` |
| G8 | **No long-running thread primitive.** `TaskScope` owns coroutines on the completion queue; `WorkerExecutor` and `IoExecutor` are bounded job pools. A capture or compute loop needs a thread of its own with cooperative stop, join inside the stop deadline, and an owner. Nothing offers it, so each service would invent one | B | `task_scope.hpp`, `worker_executor.hpp`, `io_executor.hpp` |
| G9 | **No cross-thread publish helper.** `Observable::set()` is UI-thread only; the supported route is a hand-written completion post. A producer at 30-1000 Hz needs a coalescing mailbox plus one pending completion, not one post per sample | B | `observable.hpp` header comment; [async.md](async.md) section 5 |
| G10 | **No bounded frame queue / ring in the framework.** The only ring-buffer text is for chart series ([dirty-rendering.md](dirty-rendering.md) section 8) | B | no header |
| G11 | **No external texture import in the RHI.** Searched `include/tessera/rendering/rhi/`: upload paths (`update_texture` rectangle, `copy_buffer_to_texture` from a staging/storage buffer, RHI 1.16 compute) exist; import of dmabuf, DXGI/NT handles, AHardwareBuffer or CUDA-shared memory does not. ADR-050 section 7 item 7 files raw handle interop under ADR-049 as "not V1" | B for zero copy | `device.hpp`, `version.hpp` |
| G12 | **No NativeSurface in TSX and no surface host in the app layer** (AF6 remainder, table in section 2) | B for preview | native-render-surfaces.md section 10.4 |
| G13 | **Service interface surface is thin for data.** Manifest types are IR types: scalars, optional, declared record, list for observables. There is no blob or handle type, so a service that wants to hand a frame, a model or a detection list to a native element has no typed path except a side channel in C++ | M | [ir-v1.md](../specs/ir-v1.md) section 3 |
| G14 | **No contract suite for user services.** The contract-suite policy (ADR-050 section 9) covers in-tree module interfaces and their fakes; a user-declared service has no template for a fake plus a suite | M | ADR-050 section 9 |
| G15 | **No observable debug trace and no devtools read of services** | L | open-questions section 6.1 |
| G16 | **Registration order and phase gaps** (`StartPhase` not modelled): a device service that should open lazily after first frame has no phase to say so | M | see G2 |

### 4.3 What already works for a device service, so we do not re-invent it

- Lifecycle, ordering, deadlines, `Abandoned` and the exception-at-boundary rule (AF1).
- Structured cancellation and bounded close (AF2) and the Hidden/Suspended policy (`BackgroundCoordinator`).
- UI reads through `Observable<T>` with one notification per flush, subscribed at mount, never per frame (AF4, AF5).
- Zero lookups in the frame path, enforced by a counter (AF1, `codegen_services_runtime`).
- `SurfaceRenderer` composites a GPU texture without waiting on a fence (AF6 core).
- `CompletionQueue` wakes a parked UI thread once per empty-to-non-empty edge, with a per-tick budget
  ([async.md](async.md) section 5).
- RHI compute (1.16) and buffer-to-texture copy (1.17, [ADR-072](../../decisions/ADR-072-rhi-copy-buffer-to-texture.md)) give a portable GPU filter path with no vendor dependency.
- Permission policy, the fake, and the [media-capture-v1.md](../specs/media-capture-v1.md) behaviour contract.

## 5. Ranking of what to build first

1. G8, G9, G10 (thread, publish, ring): three small headless-testable primitives; every device app needs them.
2. G4, G3, G6 (optional service, command result, error observable): a manifest-level convention plus one
   additive manifest field; compiler work with existing test patterns.
3. G12 and G7 (surface in TSX, permission back end and reactive state): the first visible slice.
4. G1 and G2 (generator and declarative root): remove the largest source of day-to-day friction.
5. G11 (external texture import): an ADR-049 RHI extension; only after a CPU-upload version works end to end.
6. G5 (preview): the Studio view of the same service via recorded or scripted fakes.
