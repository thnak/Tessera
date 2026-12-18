# Responsiveness under disk saturation

Status: the I/O-lane and bounded-shutdown slice of [#1859](https://github.com/thnak/Tessera/issues/1859) is implemented; the remaining parts of the decision are listed in section 5. Normative record: [ADR-147](../../decisions/ADR-147-disk-saturation-io-lanes-and-bounded-shutdown.md), which amends [ADR-021](../../decisions/ADR-021-async-runtime.md) ("never block the UI thread"). Related: [`async.md`](async.md), [`storage-module.md`](storage-module.md), [`services/storage.md`](services/storage.md).

## 1. Problem

ADR-021 keeps explicit I/O off the UI thread, but disk saturation still hurts an open app through paths the original rules did not bound:

- a worker stuck in a blocking syscall has no timeout, and `CancellationToken` is checked only between whole operations;
- `shutdown()` drains and joins, so a stuck worker keeps the process alive after the window closes;
- interactive and background work shared one in-flight bound and one worker queue, so a saturated cache or journal could reject or starve user-visible work;
- diagnostics could not tell which lane saturated, dropped a completion or was abandoned.

The owner decisions of 2026-12-16 (recorded in ADR-147) accept a bounded shutdown with one process-exit exception to the no-detached-tasks rule, cancellable HAL I/O, two I/O lanes with separate bounds and workers, and UI-thread hygiene/observability (watchdog, async decode/fonts, prefetch, I/O health). This note covers the slice that landed first and what remains.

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

## 3. Bounded shutdown (implemented)

`WorkerExecutor` ([`worker_executor.hpp`](../../include/tessera/runtime/worker_executor.hpp)) owns its thread state through a shared `Core`, captured by every worker loop. That is what makes abandonment safe: a detached worker that eventually returns from a blocking call still holds the state it needs to decrement counters and exit, and never touches a destroyed executor.

- `Config::shutdown_deadline_seconds` defaults to 2.5 s (`0` abandons immediately; non-finite is treated as `0`).
- `ShutdownOutcome shutdown()` / `shutdown_for(seconds)` stop accepting work, wake the pool to drain queued tasks and running tasks, and wait up to the budget. If every worker exits in time, they are joined and the outcome is `Drained`. If the budget expires, still-busy workers are detached, still-queued tasks are dropped and counted (`abandoned_tasks`), the number of unfinished workers is counted (`abandoned_workers`), and the outcome is `Abandoned`. The first call's outcome is sticky; later calls (including the destructor) return it without waiting.
- `WorkerIoExecutor::shutdown()` marks both lanes stopping, gives the interactive pool the shared budget, gives the background pool whatever remains of the same budget (measured from the same start), and returns `Abandoned` if either lane abandoned. The abandoned lane marks its shared state so a late completion is dropped and counted instead of posting to a queue that may be going away.
- The destructor path is the same bounded call, so a window close / process exit returns within the deadline even when a disk or driver call is wedged. Temp + atomic replace keeps every storage target complete-old or complete-new.

This is the single exception to ADR-021's no-detached-tasks rule: it is reserved for process exit after the deadline and is observable in `Stats`/`ShutdownOutcome`. Callers must still exit promptly on `Abandoned`; tasks captured against borrowed objects that outlive the executor are not made safe by detaching the worker.

## 4. Test map

| Test | Proves |
|---|---|
| `worker_executor_tests` | drained shutdown joins and reports `Drained`; a latch-blocked worker is abandoned at the deadline, its queued task is dropped and never runs, the outcome is idempotent, the stuck task still returns safely after release |
| `worker_io_executor_tests` | manual per-lane bounds/stats and interactive-first drain; production background saturation rejects only background and an interactive job runs on its own worker while background is blocked; stuck background worker abandoned at the shared deadline drops its queued task and late completion, releases its slot, and rejects new work |
| `appfw_storage_tests` | storage/cache round trips and cancellation still work through `ManualIoExecutor` with `CacheStore` on the background lane; the suite also covers the manual executor capacity bound and a throwing body |
| `cache_line_tests` | each worker I/O lane keeps UI, worker and shared counters on separate sharing lines |

No test uses a wall clock for an assertion: the blocked tasks wait on latches/promises, and the deadline outcome is deterministic because the latch is released only after `shutdown()` returns. The production seam tests use bounded `wait_for` guards only against hangs.

## 5. Remaining scope (not yet on `main`)

| Item | Status | Where it lands |
|---|---|---|
| Cancellable `hal::FileSystem` (Win32 overlapped + `CancelIoEx`; Linux io_uring with bounded-chunk token fallback; Android/Web documented) and a fake file system that blocks until cancelled | open | HAL seam and platform TUs; storage passes tokens into reads/writes so cancellation interrupts the running call, not only the next step |
| Deadline-as-cancellation in storage/cache operations with fault-injection tests | open | after the HAL contract |
| OS priority hints for background I/O (Windows `THREAD_MODE_BACKGROUND_BEGIN` / `IoPriorityHintLow`, Linux `ioprio_set` idle class) | open | background worker creation / handles |
| UI-thread watchdog: heartbeat, stall report with page-fault delta (`GetProcessMemoryInfo` / `getrusage`), stack and tracer marker; `ManualClock` test | open | runtime/app host diagnostics |
| Async image decode in paint sinks (placeholder until decode completes) and async font loading in `TextStack` | open | rendering/text sinks |
| Prefetch on reactivation and early cache trim on memory pressure | open | platform/runtime |
| I/O health: age of oldest pending task, congestion state, back-pressure for continuous writers, latest-wins settings coalescing | open | executor health + appfw storage |

The acceptance list in #1859 stays open until the fault-injection, watchdog, no-UI-decode/font-read and manual throttled-disk checks pass.
