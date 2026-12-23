# Responsiveness under disk saturation

Status: the I/O-lane, bounded-shutdown, cancellable-file-I/O (including the Linux io_uring arm),
UI-thread-watchdog, off-thread image-decode, prefetch-on-reactivation, OS-priority-hint,
I/O-health/back-pressure and host health-publication slices of [#1859](https://github.com/thnak/Tessera/issues/1859)
are implemented; the remaining parts of the decision are listed in section 5. Normative record:
[ADR-147](../../decisions/ADR-147-disk-saturation-io-lanes-and-bounded-shutdown.md), which amends
[ADR-021](../../decisions/ADR-021-async-runtime.md) ("never block the UI thread"). Related:
[`async.md`](async.md), [`storage-module.md`](storage-module.md), [`services/storage.md`](services/storage.md).

## 1. Problem

ADR-021 keeps explicit I/O off the UI thread, but disk saturation still hurts an open app through paths the original rules did not bound:

- a worker stuck in a blocking syscall has no timeout, and `CancellationToken` is checked only between whole operations;
- `shutdown()` drains and joins, so a stuck worker keeps the process alive after the window closes;
- interactive and background work shared one in-flight bound and one worker queue, so a saturated cache or journal could reject or starve user-visible work;
- diagnostics could not tell which lane saturated, dropped a completion or was abandoned.

The owner decisions of 2026-12-16 (recorded in ADR-147) accept a bounded shutdown with one process-exit exception to the no-detached-tasks rule, cancellable HAL I/O, two I/O lanes with separate bounds and workers, and UI-thread hygiene/observability (watchdog, async decode/fonts, prefetch, I/O health). This note covers the slices that have landed and what remains.

## 2. I/O lanes (implemented)

The seam is [`io_task_executor.hpp`](../../include/tessera/runtime/io_task_executor.hpp):

- `IoLane` has `Interactive` (a user is waiting) and `Background` (deferred writes, journals, caches, recording). `IoTask::lane` defaults to `Interactive`, so existing callers keep their meaning and opt into `Background` explicitly.
- `IoLaneStats` reports `posted`, `started`, `completed`, `failed`, `rejected`, `in_flight`, `peak_in_flight`, `completions_dropped` and `capacity` for one lane.
- `IoTaskExecutor::capacity(IoLane)` returns that lane's queue+run bound; `capacity()` returns the total across both lanes.

Production (`WorkerIoExecutor`, [`worker_io_executor.hpp`](../../include/tessera/runtime/worker_io_executor.hpp)):

- two owned `WorkerExecutor` pools, one per lane, with independent `max_in_flight` / `background_max_in_flight`, `workers` / `background_workers`, `queue_capacity` / `background_queue_capacity`, completion priority (`Visible` vs `Background`) and a shared `shutdown_deadline_seconds`;
- each lane reserves its own in-flight slot before hand-off and releases it when the body finishes (before the completion is posted); a slot guard releases it when an abandoned shutdown drops a queued wrapper without running it;
- `Stats` keeps the aggregate fields for existing readers and adds `interactive`, `background`, `abandoned_workers` and `abandoned_tasks`;
- per-lane counter groups remain cache-line separated (security review finding C1); because the state is shared with workers so an abandoned worker can finish safely, the group type is `detail::WorkerIoExecutorLaneCounters` and `cache_line_tests` asserts its separation.

Deterministic tests (`ManualIoExecutor`, [`manual_io_executor.hpp`](../../include/tessera/runtime/manual_io_executor.hpp)):

- each lane has its own FIFO and capacity bound (`ManualIoExecutor(capacity, background_capacity)`, 0 reuses the interactive bound);
- `run_one()` drains the interactive FIFO before the background one, modelling interactive priority;
- `posted`/`executed`/`failed`/`rejected`/`completions` stay as totals, with `interactive`/`background` lane stats beside them.

Callers: `CacheStore` (including the pipeline cache store that shares it) posts its reads/writes/scans/clears on `IoLane::Background`. `Storage` settings and documents remain interactive by default. Net image loading keeps its network work interactive and its disk cache writes background.

## 2.1 Cancellable file I/O and in-flight cancellation (implemented)

`hal::FileCancellation` ([`filesystem.hpp`](../../include/tessera/hal/filesystem.hpp)) is the HAL-local cancellation view: `cancelled()` plus an optional single `set_cancel_callback(context, callback)` / `clear_cancel_callback()` pair, so the leaf file-system library needs no `runtime` dependency. `FileSystem` adds cancellable overloads for `read`, `write`, `write_no_follow`, `append`, `write_at`, `read_at`, `flush` and `flush_directory`; the base implementations check `cancelled()` before and after the non-cancellable call (existing fakes keep working), and `FileErrorCode::Cancelled` reports an interrupted operation.

- **POSIX** ([`filesystem_posix.cpp`](../../src/platform/linux/filesystem_posix.cpp),
  [`io_uring_file.cpp`](../../src/platform/linux/io_uring_file.cpp)): on Linux the transfer runs
  through a raw-syscall io_uring ring (no liburing dependency). One bounded chunk is one
  `IORING_OP_READ`/`WRITE`; the cancellation callback submits `IORING_OP_ASYNC_CANCEL` for the
  submitted SQE's `user_data` under the ring's submission lock, which wakes the worker waiting in
  `io_uring_enter(GETEVENTS)` and posts `-ECANCELED`. Cancellation therefore interrupts the running
  call, not only the next chunk, and a deadline is the same callback. A lazy, cached runtime probe
  (ring setup + close) keeps a kernel or seccomp policy without io_uring on the 1 MiB bounded-chunk
  `pread`/`pwrite`/`write` fallback, which is counted
  (`detail::io_uring_stats().fallbacks`) and never fatal. Append uses `O_APPEND` with a sequential
  write, `NoFollow` keeps `O_NOFOLLOW` and reports `AccessDenied`, and `Patch` requires existing
  bytes. Android and Emscripten do not compile the io_uring arm (`TESSERA_HAS_IO_URING` is Linux
  only) and keep the fallback, so the arm is not applicable there.
- **Windows** ([`filesystem_win32.cpp`](../../src/platform/windows/filesystem_win32.cpp)): the same operations open with `FILE_FLAG_OVERLAPPED`; each chunk is an overlapped `ReadFile`/`WriteFile`. A pending chunk arms the cancellation callback, whose `CancelIoEx(handle, &overlapped)` wakes it; `ERROR_OPERATION_ABORTED` or a requested cancel returns `Cancelled`, and the callback is cleared (waiting for any running callback) before the chunk's event and `OVERLAPPED` leave scope. `NoFollow` keeps `FILE_FLAG_OPEN_REPARSE_POINT` plus the reparse-tag check. `flush` / `FlushFileBuffers` are not overlapped and still return `Cancelled` if cancellation fires around them.
- **Storage wiring**: [`storage_cancel.hpp`](../../src/appfw/storage_cancel.hpp) bridges `runtime::CancellationToken` to `hal::FileCancellation` (`on_cancel` registration with RAII unregister). `Storage`, `CacheStore`, streaming `append`/`write_at`/`read_at` and plain-file `read_file` pass the adapter into each running FS call; `FileErrorCode::Cancelled` maps to `StorageErrorCode::Cancelled` with step `cancelled`, a failed/cancelled atomic write removes its temp file, and a deadline is an ordinary `CancellationSource::cancel_after(clock, timers, seconds)` on the same token. `read`/`write` cancellation is observable while the call is inside the file system, not only at the next step boundary.
- **FakeFileSystem fault injection** ([`filesystem_fake.hpp`](../../include/tessera/appfw/filesystem_fake.hpp)): `set_block_until_cancelled(FailStep)` makes the named cancellable operation block on a condition variable until its cancellation callback fires, then return `Cancelled` without changing files; `wait_until_blocked(timeout)` is the test's deterministic handshake before cancelling.
- **Scope notes**: metadata operations (`replace`, `remove`, `create_directory`, `exists`, `size`, `list`) are short and remain checked between storage steps rather than interrupted in flight; Windows-overlapped and chunk-fallback paths share the same chunk size and error mapping.

## 2.2 OS priority hints for the background lane (implemented)

The background pool runs at OS background priority so deferred work (cache writes, journals,
recording, decode) yields to a save the user is waiting on:

- `hal::IoPriorityHints` ([`io_priority.hpp`](../../include/tessera/hal/io_priority.hpp)) is the
  injectable seam. `WorkerExecutor::Config::on_worker_start` runs once per thread; the background
  pool's hook calls `set_thread_class(Background)`. The interactive pool gets no hook, so a test can
  assert it was never asked.
- Linux (`src/hal/io_priority/io_priority.cpp`): `ioprio_set(IOPRIO_WHO_PROCESS, 0,
  IOPRIO_CLASS_IDLE)` plus a best-effort `setpriority(PRIO_PROCESS, 0, 19)` for CPU share. The
  kernel applies a thread's I/O class to the synchronous I/O it issues, so no per-handle arm is
  needed (`apply_file_io_priority` is a POSIX no-op).
- Windows: `THREAD_MODE_BACKGROUND_BEGIN` on the worker; the file-system backend calls
  `apply_file_io_priority(handle)` after each open, which sets `FileIoPriorityHintInfo` to the
  very-low hint while the calling thread is in the background class.
- Best effort throughout: a refused hint is counted in `IoLaneStats::priority_hint_failures` (and
  `Stats::priority_hint_failures`) and never fails the work. `Config::use_native_background_priority`
  opts the production call sites in; it defaults off so a deterministic unit test with an injected
  fake never calls the OS.

## 2.3 I/O health, back-pressure and latest-wins settings (implemented)

`IoTaskExecutor::health()` ([`io_health.hpp`](../../include/tessera/runtime/io_health.hpp)) reports,
per lane, the pending count, the age of the oldest pending task and a congestion state:

- `classify_io_congestion` is pure: Normal, Elevated at half the lane's in-flight bound or the
  elevated age (default 1 s), Saturated at the bound or the saturated age (default 5 s). Thresholds
  are `WorkerIoExecutor::Config::congestion_thresholds`; a `health_clock` (a `ManualClock` in tests)
  makes every transition deterministic.
- `WorkerIoExecutor` records each admitted task's post time and removes it when its slot is released
  (completions can be out of order, so the lane scans rather than popping); `ManualIoExecutor` keeps
  a FIFO beside its work queue.
- Back-pressure is visible, not silent: a refused `post()` is counted per lane
  (`IoLaneStats::rejected`) and `lane_stats()` reports the cumulative counters. A continuous writer
  reads `health()`/`lane_stats()` and backs off instead of spinning.
- Completion drops are visible too: a full `CompletionQueue` increments
  `IoLaneStats::completions_dropped` (the body already ran), so the "saving" state cannot vanish
  without a counter moving.
- `runtime::IoHealthMetrics` ([`diagnostics.hpp`](../../include/tessera/runtime/diagnostics.hpp))
  registers `io.<lane>.pending`, `.oldest_ms`, `.congestion`, `.rejected`, `.completions_dropped`
  and `.priority_hint_failures` once, then `publish(executor)` is a few relaxed stores a host may run
  per tick.
- `appfw::SettingsSaveCoalescer` ([`settings_coalescer.hpp`](../../include/tessera/appfw/settings_coalescer.hpp))
  keeps one settings write in flight per entry and replaces the pending value latest-wins; every
  caller's completion runs exactly once (with the outcome of the write that carried or replaced its
  value, or `Busy`/`Cancelled` when the submission was refused), and the intermediate values are
  never written.
- `runtime::IoBackPressurePolicy` ([`io_backpressure.hpp`](../../include/tessera/runtime/io_backpressure.hpp))
  is the reusable decision a continuous writer consults before it writes. Normal posts; Elevated
  coalesces an idempotent value beside the in-flight/hold value (latest-wins) instead of queueing a
  second write; Saturated holds the newest value (`Defer`, or `Reject` when configured) and every
  decision moves one of `posted`/`coalesced`/`deferred`/`rejected`, with `released` counting a held
  value that later posted. `max_consecutive_deferrals` bounds a lane that never recovers. The policy
  owns no queue, allocates nothing and is opt-in: a one-shot document write that never names it
  behaves exactly as before.
- The app host publishes health once per tick. `RuntimeLoop::set_io_health` takes the registry's
  `IoHealthMetrics` and one borrowed executor; `tick()` publishes after its own completion/timer
  drain. `WindowDevice` attaches the image stack's decode/prefetch pool when presentation is built
  and detaches it before the pool dies, so the `io.<lane>.*` series reflects the group's real lane
  without a second timer. The publication is a bounded set of relaxed stores and allocates nothing.

## 3. Bounded shutdown (implemented)

`WorkerExecutor` ([`worker_executor.hpp`](../../include/tessera/runtime/worker_executor.hpp)) owns its thread state through a shared `Core`, captured by every worker loop. That is what makes abandonment safe: a detached worker that eventually returns from a blocking call still holds the state it needs to decrement counters and exit, and never touches a destroyed executor.

- `Config::shutdown_deadline_seconds` defaults to 2.5 s (`0` abandons immediately; non-finite is treated as `0`).
- `ShutdownOutcome shutdown()` / `shutdown_for(seconds)` stop accepting work, wake the pool to drain queued tasks and running tasks, and wait up to the budget. If every worker exits in time, they are joined and the outcome is `Drained`. If the budget expires, still-busy workers are detached, still-queued tasks are dropped and counted (`abandoned_tasks`), the number of unfinished workers is counted (`abandoned_workers`), and the outcome is `Abandoned`. The first call's outcome is sticky; later calls (including the destructor) return it without waiting.
- `WorkerIoExecutor::shutdown()` marks both lanes stopping, gives the interactive pool the shared budget, gives the background pool whatever remains of the same budget (measured from the same start), and returns `Abandoned` if either lane abandoned. The abandoned lane marks its shared state so a late completion is dropped and counted instead of posting to a queue that may be going away.
- The destructor path is the same bounded call, so a window close / process exit returns within the deadline even when a disk or driver call is wedged. Temp + atomic replace keeps every storage target complete-old or complete-new.

This is the single exception to ADR-021's no-detached-tasks rule: it is reserved for process exit after the deadline and is observable in `Stats`/`ShutdownOutcome`. Callers must still exit promptly on `Abandoned`; tasks captured against borrowed objects that outlive the executor are not made safe by detaching the worker.

## 3.1 UI-thread watchdog (implemented)

The watchdog is `diagnostics::UiThreadWatchdog` ([`ui_thread_watchdog.hpp`](../../include/tessera/diagnostics/ui_thread_watchdog.hpp)):

- Callers bracket active UI work with `begin_tick()` / `end_tick()` or the RAII `TickScope`, so idle parking between ticks is not measured. The window driver brackets `WindowDevice::tick()`, a direct `WindowDevice::pump_windows_once()`, the single-window `WindowHost::pump_once()` automation seam and the live-resize callback. A nested `TickScope` (a live-resize callback inside a group tick) is a no-op, so one iteration samples once and the outer scope owns the measurement.
- `WindowDeviceOptions::ui_stall_threshold_seconds` sets the group threshold (default 0.5 s); the single-window host forwards `WindowOptions::ui_stall_threshold_seconds`. A caller-provided shared group keeps its own value. A tick longer than the threshold (non-finite or non-positive values use the default) records one `UiThreadStallReport` per stall episode; a healthy tick closes the episode so the next stall reports again.
- The report carries the tick duration, threshold, beat number, total and major page-fault counters at the end boundary, their deltas across the tick, and up to 16 stack frames where the platform supports it. Page faults come from `getrusage(RUSAGE_SELF)` on POSIX and `GetProcessMemoryInfo` on Windows through `sample_process_page_faults()` (no heap allocation); Windows exposes only the combined `PageFaultCount`, so major is 0 there, and Emscripten reports invalid counters and no stack. Counters are process-wide (`RUSAGE_SELF` / process), so another thread's faults during the same tick are included.
- On a report, the watchdog calls an optional report sink, logs a `Warn` record on `LogCategory::App` when enabled, increments `app.ui_thread.stalls` / `app.ui_thread.beats` and sets `app.ui_thread.last_stall_ms` / `app.ui_thread.last_page_fault_delta`, and writes the `ui_thread_stall` trace marker when tracing is compiled in. Sink and logger failures are caught at this boundary so diagnostics never unwind the UI tick.
- Both the page-fault source and the stack source are injectable for deterministic tests; the native stack capture uses `backtrace` on POSIX and `RtlCaptureStackBackTrace` on Windows; Android captures none (bionic has no `backtrace` below API 33).

## 3.2 Async image decode (implemented)

Paint sinks no longer decode raster images on the UI thread. `ui::paint::AsyncImageDecoder`
([`async_image_decode.hpp`](../../include/tessera/ui/paint/async_image_decode.hpp)) sits between the
sink and the decode cache:

- The sink consults `ImageDecodeCache::lookup()` (a hit-only, stats-neutral query that applies the
  caller's limits and touches the LRU) and, on a miss, calls `request(bytes, limits, target)`.
  `request()` copies the encoded bytes once and posts an `IoTask` on `IoLane::Background`; the draw
  paints its placeholder and the frame ends. It never decodes inline.
- The completion runs on the thread that drains the executor's `CompletionQueue` (the UI thread),
  stores the decode with `ImageDecodeCache::store()` under the key `acquire()` would use, and wakes
  one frame, so the next paint draws it. The cache stays single-threaded; the worker returns a
  `DecodedImage`, only the completion inserts it.
- Bounds: `Config::max_pending` (4) caps queued+running decodes and a request past it is `rejected`
  (placeholder, retried next frame), so a paint loop cannot grow the queue. Requests dedup by
  (content hash, decode target), and deterministic failures are remembered in a bounded negative
  cache (`max_failures`, 64) so a repaint does not decode corrupt bytes again. The executor's own
  bound also applies; a refused post is `rejected`.
- Cancellation: `cancel()` (also the destructor) cancels the token and drops pending requests; a
  decode still running stops at the provider's next token check. A completion that arrives after
  the decoder was destroyed locks a `weak_ptr` to its state and does nothing, so it never touches a
  destroyed sink, cache or wake callback.
- Wiring: `WindowDevice` owns one bounded `WorkerIoExecutor` over the group's completion queue and
  passes it to `ImageStack`, whose decoder the sink's `ImagePaintConfig::async` points at. The
  completion's wake calls `RuntimeLoop::request_frame()`, so a render-on-demand host paints while
  idle. The windowless frame capture and a build without the executor keep the synchronous decode.

## 3.3 Prefetch on reactivation (implemented)

A window that resumes after an occlusion or minimize may find the OS has paged out the embedded
assets it is built from, so the first post-resume frames pay those faults one at a time. The resume
edge now warms them on a worker instead:

- `runtime::prefetch_pages` ([`page_prefetch.hpp`](../../include/tessera/runtime/page_prefetch.hpp))
  is the platform hint: `madvise(MADV_WILLNEED)` on POSIX and `PrefetchVirtualMemory` on Windows.
  It rounds the range **inward** (only pages fully contained in it), so it never asks the kernel to
  touch a page outside the caller's mapping; an empty, sub-page, overflowing, unsupported or
  refused range answers false. It returns without waiting for the pages.
- `runtime::ReactivationPrefetcher`
  ([`reactivation_prefetch.hpp`](../../include/tessera/runtime/reactivation_prefetch.hpp)) bounds
  the caller: at most 16 registered ranges / 128 MiB (a duplicate or over-bound range is refused,
  not truncated), and at most one job queued or running. A `request()` while one is in flight is
  coalesced and counted, never queued behind it. The job runs on `IoLane::Background`; the
  executor's own bound can still refuse the post (`rejected`).
- Teardown cancels through a `CancellationToken`: a queued job checks it before the first range and
  a running job checks it between ranges, and a completion that arrives after the prefetcher is
  destroyed locks a `weak_ptr` and touches nothing. The registered ranges are borrowed, so their
  owners cancel before releasing them: `TextStack`'s pool joins before its font buffers die, and
  `ImageStack`'s prefetcher is declared after the pool it posts to.
- Wiring: `detail::prefetch_on_resume()`
  ([`window_prefetch.cpp`](../../src/app/window_prefetch.cpp)) asks the image stack to warm the
  embedded image bundle's static blob and the text stack to warm its font buffers.
  `WindowHost::Impl` calls it on the pause -> resume edge, next to the full-repaint request. A
  prefetch changes no pixel, so it deliberately never wakes a frame (ADR-019): a resumed but static
  scene still presents nothing.

## 3.4 Fonts from memory and abandonment in diagnostics (implemented)

- `WindowOptions::font_data` (and `CaptureOptions::font_data`) takes faces already in memory,
  primary first, typically bytes embedded in the binary. A non-empty list replaces `font_path` and
  `extra_font_paths`, so creating the window reads no font file. The spans are borrowed until the
  window group dies. Faces from memory are loaded on the caller's thread: there is no file I/O.
- `runtime::abandonment_totals()`
  ([`worker_executor.hpp`](../../include/tessera/runtime/worker_executor.hpp)) counts, process-wide,
  the workers and queued tasks every abandoned shutdown left behind. `~WindowDevice` compares it with
  the value at construction after its own pools (image decode, glyph scale, net images, pipeline
  cache) are gone, adds `io.shutdown.abandoned_workers` / `io.shutdown.abandoned_tasks` and logs one
  `Warn`. An app pool destroyed while the group lives is included; one destroyed after it is only in
  the process totals, and two groups that overlap in time each see both.

## 3.5 Font paths off the UI thread (implemented)

Owner decision of 2026-12-23: a window whose faces come from `font_path` / `extra_font_paths` holds
its first frame until they are loaded. There are no placeholder metrics, so nothing reflows.

- The group (`detail::GroupFonts`, [`font_load.hpp`](../../src/app/font_load.hpp)) reads and parses
  the faces as one `IoTask` on the interactive lane of a private one-worker `WorkerIoExecutor`, or
  of `WindowDeviceOptions::font_executor`. The completion wakes the platform's park.
- A group that names `WindowDeviceOptions::font_path` starts loading at construction and every
  window uses those faces; otherwise the first window's own font options name them.
- While loading, events, input, timers, completions, behavior deadlines and device-loss recovery
  run. No layout, paint or present happens, and the park ignores the pacer and the loop's render
  request, so a waiting window does not spin. The host's layout measurer is a forwarding one until
  the faces arrive; an explicit `text_measurer` is kept, and the frame still waits, because paint
  needs the faces.
- The loaded faces stay with the group, so a device replacement rebuilds the text stack without
  reading a file again.
- A missing or bad face throws the same `std::runtime_error` text as before, once, from the driver
  call that observes it (`run`, `run_windows`, `pump_once`, `run_once`, `pump_windows_once`); a
  run ends first, so nothing unwinds through the platform loop. The group's windows become
  unavailable and a later window of the group throws in its constructor. An empty path still
  throws at construction.
- Closing during a load cancels it. A worker stuck in a read is abandoned at the executor's
  shutdown deadline (section 3) and counted like any other abandonment.
- Synchronous loaders: `font_data` (no file), windowless capture (`capture_frame`), the web driver
  (single-threaded), and any window or group with `blocking_font_load`, which a headless or test
  driver sets when its first iteration must present.

## 4. Test map

| Test | Proves |
|---|---|
| `app_window_font_load` | `ManualIoExecutor`: nothing is laid out or presented before the completion, input and a timer are handled meanwhile, the group park and a group run do not spin, the first frame is one full repaint with the real face, a missing face throws from `pump_once` and from a later constructor, and a window closed with the load pending is safe; on the real worker `run` wakes and presents, throws for a missing face, and a window closes mid-load |
| `worker_executor_tests` | drained shutdown joins and reports `Drained`; a latch-blocked worker is abandoned at the deadline, its queued task is dropped and never runs, the outcome is idempotent, the stuck task still returns safely after release |
| `worker_io_executor_tests` | manual per-lane bounds/stats and interactive-first drain; production background saturation rejects only background and an interactive job runs on its own worker while background is blocked; stuck background worker abandoned at the shared deadline drops its queued task and late completion, releases its slot, and rejects new work |
| `appfw_storage_tests` | storage/cache round trips and cancellation still work through `ManualIoExecutor` with `CacheStore` on the background lane; the suite also covers the manual executor capacity bound and a throwing body |
| `appfw_storage_inflight_cancel_tests` | native chunk fallback: pre-cancelled read is refused before open, a write cancelled between chunks reports `Cancelled` and leaves a bounded partial temp, a read cancelled between chunks reports `Cancelled`, a live token reads the full payload; production workers: the blocking fake holds a `Storage::load` read and a `Storage::save` temp write until cancelled, the completion is `Cancelled` with the target unchanged and no temp file, and a `ManualClock` `cancel_after` deadline fires `Timeout` cancellation into the blocked read; a background read blocked inside the fake does not reject or starve an interactive save on the same executor |
| `hal_filesystem_io_uring_tests` | Linux io_uring arm: a forced probe-off run proves every read/write/append/patch increments the counted fallback and keeps its semantics; on a host with io_uring the same native operations run through the ring (2 MiB round-trip, append, patch, `NoFollow` symlink refusal); a FIFO read blocked in the kernel is cancelled in flight, a 2 MiB FIFO write's blocked second chunk is cancelled in flight (the arm count proves the SQE was submitted), and a `ManualClock` `cancel_after` deadline drives the same callback into a blocked read; each io_uring case skips when the runtime probe says the host cannot use it |
| `io_health_tests` | `ManualIoExecutor` + `ManualClock`: a lane moves Normal -> Elevated (1 s) -> Saturated (5 s) by age, is Saturated by count at its bound, and returns to Normal when it drains; the injected priority-hint fake sees one call per background worker and none on the interactive pool, and a refused hint is counted; a full `CompletionQueue` drops a completion, increments `io.background.completions_dropped` through `IoHealthMetrics`, and a continuous writer is refused at the bound with `io.background.rejected` and the Saturated gauge published |
| `settings_coalescer_tests` | three saves with one write in flight collapse to two storage writes and the latest value is stored; every completion runs once; a refused submit completes as `Busy`, an already-cancelled token as `Cancelled`, both counted |
| `runtime_loop` | its I/O-health case drives `ManualIoExecutor` + `ManualClock` behind a counting `IoTaskExecutor`: `tick()` publishes the hand-driven pending/oldest/congestion/background values exactly once per tick, a clock advance moves `oldest_ms`, detaching freezes publication, reattaching catches up, and the tick allocates nothing |
| `io_health_backpressure` | `ManualIoExecutor` + `ManualClock`: Normal posts; Elevated coalesces only idempotent work and defers ordered work holding a value; Saturated defers (or rejects when configured) with a counter, its deferral cap refuses after the run, and a drained lane releases the held value; the background lane's saturation never refuses an interactive writer; a throwing body changes no decision |
| `cache_line_tests` | each worker I/O lane keeps UI, worker and shared counters on separate sharing lines |
| `ui_thread_watchdog_tests` | `ManualClock` ticks: one stalled tick emits exactly one report with the page-fault delta (770), major delta, stack frames and beat; healthy ticks and a continued slow tick stay silent; a healthy tick closes the episode; `TickScope` closes the heartbeat; a nested `TickScope` neither double-counts nor restarts the sample; a configured 0.25 s threshold splits healthy from stalled; invalid counters still report without claiming a delta; `capture_stack=false` skips capture; an invalid threshold falls back; the warning, `app.ui_thread.*` metrics and `ui_thread_stall` trace marker are emitted |
| `app_window_watchdog` | the 0.5 s default on both option structs, a device option reaching the group watchdog, and each direct group pump counting exactly one heartbeat |
| `async_image_decode_tests` | `ManualIoExecutor`: a cache miss is queued and returns `pending` with nothing executed or decoded on the calling thread; a repeated request dedups; the completion stores the decode in the cache without an `acquire()` decode, wakes exactly one frame, and the next request and a synchronous `acquire()` hit it; undecodable bytes fail once and are remembered without a second submit; `max_pending` rejects instead of queueing and the retry succeeds after the slot frees; `cancel()` drops the pending request, a queued body/completion that still run store and wake nothing after the decoder is destroyed, and a cancelled decoder refuses work. The `Batched2DSink` case paints the placeholder on the first paint of a ready network image and draws it on the repaint after the completion |
| `reactivation_prefetch_tests` | `ManualIoExecutor` with an injected prefetch arm: an empty request posts nothing; a request posts one background job and prefetches nothing inline, then the completion applies the worker's counts; a second request while one is in flight is coalesced; the executor's bound refuses a post without a pending state and a later edge retries; the range-count, byte and duplicate bounds refuse without truncating; a refused range is counted while the rest are warmed; cancellation and destruction with a job still queued advise nothing and a late completion touches no destroyed state; `prefetch_pages` refuses an empty/sub-page range and advises two contained pages where the platform supports it |

`app_window_watchdog` (GPU test directory, null backend) also covers section 3.4: a group counts
an abandoned worker and dropped task in its metrics, and a window with `font_data` opens and pumps
while its font paths name files that do not exist. `worker_executor_tests` covers the totals.

No test uses a wall clock for an assertion: the blocked tasks wait on latches/promises, and the deadline outcome is deterministic because the latch is released only after `shutdown()` returns. The production seam tests use bounded `wait_for` guards only against hangs.

## 5. Remaining scope (not yet on `main`)

| Item | Status | Where it lands |
|---|---|---|
| Linux io_uring arm for cancellable file I/O; Android/Web notes | landed (`io_uring_file.cpp` ring + `IORING_OP_ASYNC_CANCEL` in-flight cancellation + lazy probe and counted chunk fallback, test `hal_filesystem_io_uring_tests`); Android and Emscripten keep the fallback by construction, so the arm is not applicable there | HAL platform TUs |
| Manual Windows throttled-disk check | open (Win32 overlapped + `CancelIoEx` landed with `appfw_storage_inflight_cancel_tests`) | HAL platform TUs |
| Async image decode in paint sinks (placeholder until decode completes) and async font loading in `TextStack` | image decode landed (`AsyncImageDecoder` + `ImageDecodeCache::lookup`/`store` + `ImagePaintConfig::async`, test `async_image_decode_tests`); fonts from memory (section 3.4) and font paths off the UI thread (section 3.5) landed | rendering/text sinks |
| Prefetch on reactivation and early cache trim on memory pressure | prefetch landed (`ReactivationPrefetcher` + `prefetch_pages`, wired on the window resume edge for the image bundle blob and font buffers, test `reactivation_prefetch_tests`); on a pressure hint the settled window releases its offscreen targets, image textures and free heap pages without presenting (`window_offscreen.cpp`, test `app_window_memory_pressure`); decoded pixels, glyph atlas and path textures are kept | platform/runtime |
| Host wiring of `IoHealthMetrics::publish()` (and an executor's `Stats`) into the app's per-tick diagnostics | landed (`RuntimeLoop::set_io_health`, attached to the window device's image decode/prefetch pool, test `runtime_loop`) | app host |
| Continuous-writer back-pressure adopted by concrete journals/recording writers | policy landed (`IoBackPressurePolicy`, test `io_health_backpressure`); each writer adopts it when its module lands (#1834) | appfw/media |

The acceptance list in #1859 stays open until the fault-injection, watchdog, no-UI-font-read, no-UI-decode and manual throttled-disk checks pass.
