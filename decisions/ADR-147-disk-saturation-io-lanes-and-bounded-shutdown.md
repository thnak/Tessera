# ADR-147: Responsiveness under disk saturation: bounded shutdown, cancellable I/O and I/O lanes

- Status: Accepted
- Date: 2026-12-18
- Area: runtime
- Issues: #1859
- Amends: ADR-021
- Evidence: I/O lanes and bounded shutdown are on `main`: [`io_task_executor.hpp`](../include/tessera/runtime/io_task_executor.hpp), [`worker_io_executor.hpp`](../include/tessera/runtime/worker_io_executor.hpp), [`worker_io_executor.cpp`](../src/runtime/worker_io_executor.cpp), [`worker_executor.hpp`](../include/tessera/runtime/worker_executor.hpp), [`worker_executor.cpp`](../src/runtime/worker_executor.cpp), [`manual_io_executor.cpp`](../src/runtime/manual_io_executor.cpp), [`storage_cache.cpp`](../src/appfw/storage_cache.cpp) (background lane); tests `worker_executor_tests`, `worker_io_executor_tests`, `appfw_storage_tests`, `cache_line_tests`. The UI-thread watchdog is on `main` too: [`ui_thread_watchdog.hpp`](../include/tessera/diagnostics/ui_thread_watchdog.hpp), [`ui_thread_watchdog.cpp`](../src/diagnostics/ui_thread_watchdog.cpp), [`window_device.cpp`](../src/app/window_device.cpp) (tick scope), and test `ui_thread_watchdog_tests`. Cancellable HAL file I/O is on `main`: [`filesystem.hpp`](../include/tessera/hal/filesystem.hpp) (`FileCancellation`, cancellable overloads), [`filesystem_posix.cpp`](../src/platform/linux/filesystem_posix.cpp) (bounded chunks), [`filesystem_win32.cpp`](../src/platform/windows/filesystem_win32.cpp) (overlapped + `CancelIoEx`), [`storage_cancel.cpp`](../src/appfw/storage_cancel.cpp), [`filesystem_fake.cpp`](../src/appfw/filesystem_fake.cpp) (block-until-cancelled), and test `appfw_storage_inflight_cancel_tests`. The Linux io_uring arm and manual Windows throttled-disk check, OS priority hints, async image/font loading, prefetch-on-resume and I/O-health back-pressure remain follow-up work recorded in [`disk-saturation.md`](../docs/design/disk-saturation.md).
- Related: [ADR-021](ADR-021-async-runtime.md) (async runtime; amended here), [ADR-022](ADR-022-diagnostics-and-profiling.md) (bounded structured diagnostics), [ADR-050](ADR-050/README.md) (storage module and `IoTaskExecutor`), [ADR-145](ADR-145-startup-caches-across-launches.md) (background-lane caches)
- Terms: **interactive lane** = I/O a user is waiting on; **background lane** = deferred writes, journals, caches and recording; **shutdown deadline** = the bounded wait for queued/running I/O to drain before the process exits; **abandonment** = detaching a worker still inside a blocking call after that deadline.

## Context

ADR-021 keeps explicit I/O off the UI thread: `hal::FileSystem` runs only on `IoTaskExecutor` workers, `WorkerIoExecutor` bounds in-flight jobs, and storage writes are temp + atomic replace. Under disk saturation an already-open app still stalls through paths those rules do not cover:

1. **Stuck workers hold the process.** A syscall on a slow or sleeping device blocks a worker forever: `CancellationToken` was checked only between whole operations, not inside a running call, and `shutdown()` drained and joined every worker with no deadline. Closing the window could therefore leave the process alive indefinitely.
2. **One pool for every kind of I/O.** Interactive work (settings saves, reads the UI must render) and background work (caches, journals, recording) shared one in-flight bound and one worker queue. A saturated background writer could reject or starve interactive work.
3. **No visibility per lane.** The executor reported one counter bag, so a post-mortem could not tell which lane saturated, dropped a completion or was abandoned.
4. **Other stalls remain.** Synchronous image decode and font file reads on the UI thread, hard page faults after a trim, global I/O health/back-pressure and prefetch on reactivation are the remaining halves of #1859.

The owner decisions recorded on #1859 (2026-12-16) accept one deliberate exception to ADR-021's "no detached tasks" rule and define the full direction. This ADR records that direction; its first landing covers the lane and bounded-shutdown parts.

## Decision

1. **Bounded shutdown.** Critical writes get a flush deadline (order 2-3 s, configurable; `WorkerIoExecutor::Config::shutdown_deadline_seconds` / `WorkerExecutor::Config::shutdown_deadline_seconds`, default 2.5 s). After it the process exits even if a worker is still in a syscall. Temp + atomic replace keeps every target complete-old or complete-new, so abandoning a worker cannot tear a document. This is the one exception to ADR-021 rule 3: a worker still inside a call after the shutdown deadline is **detached** rather than joined, and queued tasks are dropped. The outcome is reported as `ShutdownOutcome::Abandoned`; `Stats::abandoned_workers` and `Stats::abandoned_tasks` count it for diagnostics. A disabled/zero deadline abandons immediately without waiting.
2. **Real cancellation of in-flight I/O through the HAL.** `hal::FileSystem` gains cancellable operations: overlapped I/O + `CancelIoEx` on Windows; io_uring on Linux with a bounded-chunk fallback that checks the token between chunks. A `CancellationToken` cancels the running operation, not only the next step, and deadlines are expressed as cancellation. *(Landed in slice 3 as `hal::FileCancellation` + cancellable overloads, `storage_cancel.cpp` adapter, and the block-until-cancelled fake; POSIX uses the bounded-chunk fallback and Windows the overlapped + `CancelIoEx` path. The io_uring arm and the manual Windows throttled-disk check remain follow-up.)*
3. **Two I/O lanes with separate bounds and workers.** `IoTask::lane` selects `IoLane::Interactive` (the default for existing callers) or `IoLane::Background`. `WorkerIoExecutor` owns one bounded `WorkerExecutor` pool per lane with independent in-flight bounds, queue capacities, worker counts and completion priorities, so background saturation cannot reject or starve interactive work. Background worker threads/handles use OS priority hints (`THREAD_MODE_BACKGROUND_BEGIN` / `IoPriorityHintLow` on Windows, `ioprio_set` idle class on Linux). *(Lane separation landed; OS hints are follow-up.)*
4. **UI-thread hygiene and observability.** Add a UI-thread watchdog (heartbeat; a stall over the threshold records the page-fault delta from `GetProcessMemoryInfo` / `getrusage`, the stack where available and a tracer marker, with counters in diagnostics); move image decode and font loading to workers (paint shows the placeholder until the decode completes; fonts load in the background or come from the embedded bundle); prefetch hot code/asset ranges on reactivation (`PrefetchVirtualMemory`, `madvise(MADV_WILLNEED)`) and trim caches early on pressure. *(The watchdog landed in slice 2 as `diagnostics::UiThreadWatchdog`, wrapped around `WindowDevice::tick()`; image/font loading, prefetch and pressure trim remain follow-up.)*
5. **I/O health is observable and exerts back-pressure.** Pending operations per lane, age of the oldest, and a congestion state; continuous writers receive back-pressure and settings-style writes coalesce latest-wins. *(Per-lane in-flight/peak/rejected/completed/dropped counts landed in `Stats`; age/congestion/back-pressure/coalescing are follow-up.)*

The implemented lane and shutdown rules keep the rest of ADR-021 intact: `post()` never runs work inline, completions arrive through the `CompletionQueue`, and no task is detached except the process-exit shutdown exception above. A detached worker holds a shared reference to its executor state, so a late return from a blocked call releases its slot and bookkeeping without touching a destroyed object; a completion after abandonment is dropped and counted per lane instead of touching UI state.

## Consequences

- A window close / app exit returns within one configurable deadline even when a disk or driver call is wedged; the app reports `Abandoned` and the abandoned worker/task counts instead of hanging.
- Background work (notably `CacheStore` reads/writes, including the pipeline cache store) is isolated from interactive work; a saturated cache cannot reject a settings save or a read the UI is waiting on.
- Existing callers keep interactive semantics by default; only callers that opt into `IoLane::Background` change behaviour.
- `WorkerIoExecutor` counters move into shared, cache-line-separated per-lane groups owned by the executor's shared state, so an abandoned worker can finish bookkeeping safely; the security-review cache-line invariant still holds per lane.
- The detachment exception is observable, bounded and testable, but callers whose abandoned tasks captured borrowed UI-owned state must still exit the process promptly as the rule requires.
- Cancellable reads/writes now interrupt an in-flight call through the HAL adapter (token or `cancel_after` deadline), leave an atomic target unchanged and remove the temp file; metadata operations remain whole-step checks. The Linux io_uring arm, OS hints, async decode/fonts, prefetch and I/O health back-pressure remain to be landed. The UI-thread watchdog detects and reports stalls (page-fault delta, stack, trace marker, metrics and warning) but does not prevent them.

## Alternatives

- **Keep unbounded join.** Rejected: a worker wedged in a syscall keeps the process alive after the window closes; task manager termination is not a shutdown policy.
- **Kill threads.** Rejected: there is no safe way to unwind or terminate a thread stuck in a kernel call in-process (the same rationale as `ProgressWatchdog`'s quarantine rung).
- **One shared pool with priority queues only.** Rejected: a priority queue prevents rejection ordering but not worker starvation when every thread is blocked on the slow device, and it gives background work no independent bound.
- **Make every existing task background.** Rejected: it would starve user-visible work and change completion priorities for callers that rely on interactive ordering; explicit opt-in keeps the default stable.
- **Cancellable HAL I/O before any lane/shutdown work.** Rejected for sequencing: lanes and bounded shutdown are self-contained in layer 0 and stop the hang immediately; the HAL contract change (Win32 overlapped / Linux io_uring + fallback) lands as its own slice behind a fake file system that blocks until cancelled.

## Follow-up

- HAL: Linux io_uring arm for cancellable file I/O; Android/Web notes; manual Windows throttled-disk check (bounded-chunk fallback and Win32 overlapped + `CancelIoEx` landed with `appfw_storage_inflight_cancel_tests`).
- OS priority hints for background worker threads/handles.
- UI-thread watchdog: the threshold is exposed on `WindowOptions` / `WindowDeviceOptions`, and direct `WindowHost::pump_once()`, `WindowDevice::pump_windows_once()` and the live-resize callback are bracketed (landed). Remaining: async image decode in paint sinks; async font loading in `TextStack`.
- Prefetch on reactivation; I/O health age/congestion/back-pressure and latest-wins settings coalescing.
