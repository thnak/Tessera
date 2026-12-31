# Async/await runtime and non-blocking rules

Status: implementation started for Big Step B2 (runtime slice) and design for B3 (window/swapchain
path); both are defined in [AGENTS.md Big Steps](../../AGENTS.md#big-steps-group-work-dont-micro-step).
`ui/runtime/async.hpp` provides cancellation tokens/sources and a bounded deterministic
`ManualExecutor` FIFO with stats, plus a bounded thread-safe `CompletionQueue` with
visible/layout/background priorities and a per-tick task budget. Cancellation tokens/sources also
support once-only `on_cancel` callbacks (immediate when already cancelled). `WorkerExecutor`
(`runtime/worker_executor.hpp`) owns a bounded pool of worker threads, rejects work after
`shutdown()`, drains queued tasks up to a configurable deadline, joins workers that finish and
abandons any still blocked in a call (ADR-147), and can post completions back to the
`CompletionQueue` by priority. `IoTaskExecutor` (`runtime/io_task_executor.hpp`) adds the
two-lane blocking-I/O seam (`Interactive` / `Background`), with `WorkerIoExecutor` for production
and `ManualIoExecutor` for tests. `RuntimeLoop` drains the queue at the tick boundary, reports
the completion count, and keeps a wake pending until the queue is empty. The coroutine slice
(`runtime/task.hpp`) adds a lazy `Task<T>`/`Task<void>` that resumes only through a
`CompletionQueue`, propagates results and exceptions at the `co_await` boundary, and checks
cancellation before every resume. The exact implemented
subset and its limitations are in [section 2.1](#21-implemented-coroutine-subset-b2). Normative
decision:
[ADR-021](../../decisions/ADR-021-async-runtime.md) (async runtime; no UI-thread blocking). Terms: tick =
one fixed-step update of the runtime loop ([`game-loop.md`](game-loop.md)); golden = deterministic
reference image; V1 = first release, V1.1 = the release after V1 (as defined in
[`stylesheet-v1.md`](../specs/stylesheet-v1.md) line 8); see also
[`glossary.md`](../reference/glossary.md). Resource loading lifecycle:
[`resource-lifecycle-v1.md`](../specs/resource-lifecycle-v1.md).

## 1. Goals

- The UI thread never blocks on I/O, decoding, network, GPU waits, swapchain acquire/present, or
  a synchronous cross-thread call.
- Async work is structured, cancellable, observable, and deterministic in tests.
- Completions become **wake sources** for the fixed-step loop; no arbitrary-thread UI mutation.
- CPU-light work stays synchronous; async is not a default for everything.

## 2. Model

C++20 coroutines with an explicit executor/affinity model. The B2 slice implements the `Task` half
plus the queue/worker scheduling primitives; the named executors below are target design for B3+:

```cpp
template <typename T>
class Task;                      // lazy, single-consumer (implemented)

class Executor;                  // post/invoke (CompletionQueue today)
class MainThreadExecutor;        // resumes on the UI thread (target)
class WorkerPool;                // CPU-heavy work (WorkerExecutor today)
class IoExecutor;                // bounded blocking-I/O front end (B2)

Task<Image> load_image(TaskContext ctx, Path path);
Task<void>   upload(TaskContext ctx, Image image);

Task<void> load_card(TaskContext ctx, Card& card) {
    auto image = co_await load_image(ctx, card.path);
    co_await upload(ctx, std::move(image));
    card.mark_dirty();            // queue-drained continuation
}
```

Rules:

- `co_await` must resume on the declared executor; UI-affine continuations use
  `MainThreadExecutor` (in B2, the `CompletionQueue` drained by `RuntimeLoop`).
- No detached fire-and-forget tasks. Every task has an owner/cancel scope.
- `sync_wait`/`future::get` are allowed only in tests/tools, never on the UI thread.
- Do not use `std::async`/`std::future` as the primary model: no cancellation, no affinity,
  blocking waits.
- `when_all`, `when_any`, `timeout`, and cancellation are first-class.
- Errors propagate as `Result<T, Error>` or a documented exception boundary ([`error-boundaries-v1.md`](../specs/error-boundaries-v1.md)); no exceptions across
  a C ABI or platform callback.
- Task names/ids are captured for tracing.

### 2.1 Implemented coroutine subset (B2)

`include/tessera/runtime/task.hpp` + `src/runtime/task.cpp` implement the following subset:

- **Lazy.** Calling a task coroutine creates the frame and returns a `Task<T>`/`Task<void>`; nothing
  runs until `start()` posts the first resume or another task `co_await`s it.
- **Context.** Every task coroutine takes `TaskContext` as its first parameter (completion queue,
  priority, cancellation token). A task without one does not compile; the queue and token must
  outlive the task.
- **Queue-only resumption.** `start()` and every continuation post the task's resume to its
  `CompletionQueue` at the priority from its context. A continuation is posted to the *awaiting*
  task's queue/priority, so completion never resumes inline and no thread is created, detached, or
  joined.
- **Task resumes are never dropped (issue #843).** A resume goes on an unbounded *continuation
  lane* rather than the bounded fire-and-forget queue, so a full plain-completion queue can no
  longer drop a resume and hang its task forever. There is one lane per priority, and it drains
  before plain completions at the same priority, so a task is never starved behind a burst of
  fire-and-forget work. The lane's size is bounded by the number of live tasks (which `TaskScope`
  already caps), and the link is threaded through the task state, so a continuation post is
  allocation-free: no `std::function` wrapper is created. Fire-and-forget completions keep the
  bounded capacity and the `Stats::dropped` counter; `Stats::pending_continuations` and
  `Stats::continuations_executed` report the lane.
  A queue destroyed with resumes still pending releases each queued task's keep-alive in its
  destructor (issue #846); otherwise the self-reference leaks the frame, which the ASan lane found.
- **Results and errors.** `co_await` yields the value (or void) and rethrows the child's exception
  at the await point. An exception that leaves a task body is stored in the task state, so a root
  task fails without terminating.
- **Combinators (`include/tessera/runtime/combinators.hpp`, issue #844).** `when_all(ctx, tasks...)`
  resolves to the values as a tuple in argument order (a `Task<void>` child contributes
  `std::monostate`); `when_all_range(ctx, std::span<Task<T>>)` resolves to a `std::vector<T>` in
  span order, and an empty span resolves to an empty vector without suspending. A failing child
  never cancels its siblings: every child runs to completion under a small driver task, and the
  gate wakes the awaiting parent once, when the last child is done. `when_any(ctx, tasks...)` and
  `when_any_range` resolve to the index of the first child to finish, by completion order; a
  winner that finished with an exception or through cancellation counts as finished and its
  exception is rethrown at the await (the race owns the child tasks, so an index alone would drop
  the failure), and `when_any_value(ctx, child)` is the single-type convenience that returns the
  winner's value. Losers are never cancelled; abandoned children keep running under their drivers
  and the queue still drains to empty.
- **Aggregate errors.** When at least one `when_all` child failed, the await throws
  `TaskAggregateError`, which carries every child failure in argument order
  (`failures()`, null for successful children) and the first one (`first()`), so no failure is
  lost. The one exception to the wrapper rule keeps cancellation recognizable: when the first
  failure in argument order is a `TaskCancelled` - normally the awaiting task's own cancellation
  flowing to the children - the original `TaskCancelled` is rethrown directly, so
  `catch (const TaskCancelled&)` keeps working at the cancellation boundary; a later
  cancellation still travels inside the aggregate.
- **Time helpers (`include/tessera/runtime/task_time.hpp`, issue #844).** `delay(ctx, seconds)`
  resolves after the deadline on the context's `Clock` over the context's `TimerQueue`, or throws
  `TaskCancelled` promptly when the task's token is cancelled while waiting (the timer is
  removed; nothing fires late). `timeout(ctx, task, child_source, seconds)` races the child
  against that deadline and resolves to `std::expected<T, TimedOut>`: on timeout the child is
  cancelled with `CancelReason::Timeout` and the helper waits for the child to observe the
  cancellation and finish (the drain) before returning `std::unexpected(TimedOut{})`, so no task
  is left live and the timeout result fires after the drain; when the child wins, its value comes
  back and the armed deadline is disarmed (`CancellationSource::cancel_deadline`). A child that
  fails with a real exception propagates that exception, because a failure is not a timeout.
  Both helpers resolve to `std::unexpected(TaskTimeError::...)` when the context carries no
  clock/timer seams or the duration is invalid. The storage `Task` overloads and the
  `service.hpp` example are the named follow-up: they need a callback-to-coroutine bridge and
  are deliberately not in this slice.
- **Cancellation.** Checked inside the queued resume: before the first resume and before every
  later resume, including resumptions of the awaiting task. A cancelled task never runs its body
  (or the part after the await) and finishes with `TaskCancelled`; the awaiter sees it rethrown at
  `co_await`.
- **Single consumer.** A `Task` is awaited at most once; a second `co_await` throws
  `std::logic_error`. A second `start()` returns `false` and does not double-resume.
- **Lifetime.** An internal shared state owns the coroutine frame; an awaiting task keeps the
  frame alive while suspended, and the frame is destroyed exactly once, when the result is
  consumed or the last `Task`/awaiter is dropped.
- **Bounded blocking-I/O front end.** `IoExecutor` (`runtime/io_executor.hpp`) accepts a job and
  an optional completion, caps the number of running/queued jobs with `max_in_flight`, runs the
  job on `WorkerExecutor`, and posts the completion to the `CompletionQueue` at the requested
  priority. A token cancelled before submission is rejected; cancellation while queued skips the
  body but still releases the slot. It counts submitted/completed/failed/cancelled/rejected and
  peak in-flight work. It does not own the worker pool and does not interrupt a blocking call that
  has already started.

Limitations of this slice:

- **No file/network I/O API and no thread affinity beyond the queue.** `IoExecutor` only runs
  caller-supplied blocking jobs on the worker pool; there is no async file/network handle, and a
  resume runs on whichever thread drains the `CompletionQueue` (the UI thread in `RuntimeLoop`).
  Nothing migrates or pins a task to a thread, and a worker thread must not touch UI state. One
  task graph must be pumped by one thread at a time: the queue is thread-safe, but task state
  assumes a single drainer.
- No `sync_wait`, task names/ids, or coroutine-frame allocator hooks yet (see
  [section 10](#10-open-questions)); `when_all`, `when_any`, `delay` and `timeout` are implemented
  as combinators over `Task` (see the list above), not as scheduler primitives.
- Cancellation is observed eagerly at every child-await boundary and checked at resume
  boundaries: a task suspended on a child registers an `on_cancel` wakeup that posts its resume
  (issue #844), so a cancelled parent finishes with `TaskCancelled` promptly even when the child
  it waits on never completes; a child is not cancelled by that (cancelling the parent is not
  fail-fast), and a task that has not started yet keeps the plain start-time check. A task
  suspended on an arbitrary awaitable that posts nothing and registers no hook (not a child task,
  not `delay`) is still only observed at its next resume.
- Dropping the last `Task` handle does not cancel or detach a graph: a started task still runs to
  its next completion on the queue, and a parent suspended on a child keeps both states alive until
  the child finishes (the reference cycle breaks at that point). Cancel the token to stop work. The
  one exception is a child parked on an awaitable that declares it will never resume it
  ([ADR-069](../../decisions/ADR-069-awaitable-declares-no-resume.md)): that child drops its reference
  to the parent, so the pair is freed at the parent's owner instead of never.
- A full *fire-and-forget* queue still refuses a plain `post` and counts it in
  `CompletionQueue::Stats::dropped`; the caller sizes that queue and the per-tick budget. A task
  resume never takes that path: it goes on the unbounded continuation lane and is never dropped
  (issue #843).
- One `shared_ptr` control block per task frame; no frame pool yet.

### 2.2 Cancellation (issue #845)

`CancellationSource` / `CancellationToken` carry the .NET shape. `cancel(reason)` is a one-shot
atomic flip; the first reason wins and `token.reason()` returns it. `TaskCancelled` carries the same
reason, so an awaiter tells a user abort (`Requested`) from a `Timeout` from a `Shutdown` from a
linked `Parent` without a side channel.

- **RAII registration.** `on_cancel` returns a move-only `CancellationRegistration`; destroying it
  or calling `reset()` unregisters, so a long-lived token does not accumulate one callback per
  request. Unregistering is O(1) over a stable slot list and allocates nothing. A registration
  destroyed on another thread while `cancel()` runs that callback waits for it to return (.NET's
  `Dispose` guarantee), except when the callback unregisters itself, which must not deadlock.
- **Linked sources.** `CancellationSource::linked(parents...)` is cancelled when any parent is
  cancelled (reason `Parent`) and holds the parent registrations, so destroying the child
  unregisters from every parent. `TaskScope` nests through it.
- **Deadlines.** `source.cancel_after(clock, timers, seconds)` schedules a `TimerQueue` one-shot, so
  a `ManualClock` fires it deterministically; re-arming moves the deadline, it is a no-op after
  `cancel()`, and destroying the last handle removes the timer.
- **Thread rule (kept from .NET).** Callbacks run synchronously on the thread that calls `cancel()`.
  A callback that must touch UI-owned state hands the work to the `CompletionQueue` itself; it NEVER
  mutates the scene graph from a worker thread.

## 3. Executors and threading

| Executor | Runs | Examples |
|---|---|---|
| Main/UI | input, style, layout, scene mutation | completion continuations, `mark_dirty` |
| Worker pool | CPU-heavy, no UI state | image decode, text shaping (not in V1; see section 10), compression |
| I/O | file/socket waits | asset read, network request |
| GPU scheduler | command submission/fence wait | upload queue, target recreation (state machine) |

- UI state is UI-thread-owned. Workers receive immutable snapshots or owned buffers and return
  results; they never mutate the scene graph.
- A render thread is not part of V1 (see section 10); if added, it owns command recording; resource creation is posted to it.
- No locks in the steady-state hot path; use SPSC queues and message passing.
- Bounded queues: apply backpressure, coalesce, or cancel; never grow without limit.

### 3.1 I/O lanes and bounded shutdown (issue #1859)

The normative record is [ADR-147](../../decisions/ADR-147-disk-saturation-io-lanes-and-bounded-shutdown.md)
(amends ADR-021); rationale and the remaining disk-saturation work are in
[`disk-saturation.md`](disk-saturation.md).

- **Two lanes.** `IoTask::lane` selects `IoLane::Interactive` (default; a user is waiting) or
  `IoLane::Background` (deferred writes, journals, caches, recording). `WorkerIoExecutor` owns one
  bounded `WorkerExecutor` pool per lane with independent in-flight bounds, queue capacities,
  worker counts and completion priorities, so background saturation cannot reject or starve
  interactive work. `ManualIoExecutor(capacity, background_capacity)` has per-lane FIFOs and drains
  interactive first. `IoLaneStats` and `WorkerIoExecutor::Stats` report both lanes separately;
  `CacheStore` posts on the background lane and storage settings/documents stay interactive.
- **Bounded shutdown.** `WorkerExecutor::shutdown()` / `shutdown_for(seconds)` waits for the pool to
  drain up to `Config::shutdown_deadline_seconds` (default 2.5 s; 0 abandons immediately) and joins
  finished workers. On expiry it detaches still-busy workers (the single ADR-021 exception, reserved
  for process exit), drops queued tasks, and returns `ShutdownOutcome::Abandoned` with
  `abandoned_workers`/`abandoned_tasks` counted. `WorkerIoExecutor::shutdown()` shares one budget
  across both lanes and drops a late completion from an abandoned lane instead of posting it. A
  detached worker holds a shared reference to the executor state, so a late return from a blocking
  call releases its slot and bookkeeping safely.
- **UI-thread watchdog.** `diagnostics::UiThreadWatchdog`
  ([`ui_thread_watchdog.hpp`](../../include/tessera/diagnostics/ui_thread_watchdog.hpp)) brackets
  active UI ticks (`WindowDevice::tick()` holds a `TickScope`), reports one `UiThreadStallReport`
  per stall episode over the threshold with the tick's page-fault delta, stack frames where
  available and a beat number, and publishes the `app.ui_thread.*` metrics, an App warning and the
  `ui_thread_stall` trace marker. Tests drive it under `ManualClock` with injected fault and stack
  sources.
- **Cancellable file I/O.** `hal::FileSystem`'s cancellable overloads take a `hal::FileCancellation`
  (`cancelled()` plus an optional cancel callback); `storage` supplies the adapter over
  `runtime::CancellationToken`, so cancelling (or a `cancel_after` deadline) interrupts a running
  read/write. On Linux a probed io_uring ring executes the transfer and a cancel callback submits
  `IORING_OP_ASYNC_CANCEL` for the submitted SQE, so the call is interrupted in flight; a kernel or
  seccomp policy without io_uring falls back to the counted 1 MiB bounded-chunk loop. Windows uses
  overlapped I/O and `CancelIoEx`. The blocking `FakeFileSystem` proves in-flight cancellation and
  the storage error mapping; see [`disk-saturation.md`](disk-saturation.md) section 2.1.
- **Priority hints.** The background pool applies an OS background class once per worker through
  `hal::IoPriorityHints` (Linux `ioprio_set` idle class, Windows `THREAD_MODE_BACKGROUND_BEGIN`), and
  the Windows file backend gives handles opened on such a thread the very-low `FileIoPriorityHintInfo`
  hint. A refusal is counted, never fatal; the seam is injectable so tests never call the OS.
- **I/O health and back-pressure.** `IoTaskExecutor::health()` reports per-lane pending, the age of
  the oldest pending task and a Normal/Elevated/Saturated congestion state (pure classification, so
  a `ManualClock` makes the transitions deterministic); `lane_stats()` carries the cumulative
  rejected/dropped counters, and `runtime::IoHealthMetrics` publishes both into the diagnostics
  registry. A refused `post()` and a full-`CompletionQueue` completion drop are therefore visible,
  not silent. `appfw::SettingsSaveCoalescer` coalesces settings writes latest-wins, completing every
  caller exactly once. `runtime::IoBackPressurePolicy` gives the other continuous writers
  (journals, recording) the same decision without owning a queue: post at Normal, coalesce an
  idempotent value at Elevated, and hold (or refuse, when configured) at Saturated with every
  outcome counted. The app host publishes the executor's health once per tick through
  `RuntimeLoop::set_io_health`, so the `io.<lane>.*` series reaches the registry with no second
  timer.
- **Remaining.** Early cache trim on pressure follows in later slices; the
  manual Windows throttled-disk check is still open. Android and Emscripten keep the bounded-chunk
  fallback, so the io_uring arm is not applicable there. See
  [`disk-saturation.md`](disk-saturation.md) section 5.

## 4. What is async, what is not

| Work | Model | Why |
|---|---|---|
| File read/write | `Task` on I/O | may block |
| Image/font decode | `Task` on worker | CPU-heavy |
| Network | `Task` on I/O | may block |
| Shader compile (offline) | build step | not runtime |
| GPU upload | queue + scheduler event | no blocking wait |
| GPU fence/timeline wait | scheduler event | no UI-thread wait |
| Swapchain acquire/present | bounded state machine | may block/timeout |
| Window resize | event + state machine | compositor-driven |
| Style resolution | synchronous UI | small, deterministic |
| Layout | synchronous UI in V1 | the old engine is CPU-bound; async layout from a snapshot is not planned for V1 |
| Paint/draw-list build | synchronous UI in V1 | cacheable |
| Animation | fixed tick | deterministic |
| Dialogs | `Task` | user wait |

Async/await is not a substitute for a state machine. Resize/swapchain/device-loss paths are
event-driven state machines with explicit states, not a coroutine that parks the UI thread.

## 5. Integration with the loop

```text
tick:
  drain platform input queue
  drain async completions -> main-thread queue (bounded)
  apply UI mutations / mark dirty
  update -> style -> layout -> paint
  render if dirty/continuous
  request wake for pending async
```

- Async completion posts a message to the main queue; the loop drains it at a tick boundary.
- A completion posted from a worker wakes a parked UI thread through the host's `hal::WakeSource`
  (issue #842), once per empty -> non-empty edge, so a burst of posts is one wake. The wake only
  ends the park: the drain still happens at the tick boundary, on the UI thread.
- A pending task is a wake source only when it can produce visible work; background cancellations
  do not force frames.
- Per-tick main-thread completion budget (`asyncMainThreadBudgetMs`, default 2.0 ms in
  [`runtime-config-v1.md`](../specs/runtime-config-v1.md)); excess continuations are deferred to
  the next tick, with priority order:
  1. input/visible resources
  2. layout/paint-critical data
  3. background prefetch
- Cancellation is checked at await points and before committing results.
- **Handler tasks ([ADR-124](../../decisions/ADR-124-promise-style-handler-apis.md)).** An `async` handler arrow or a
  `.then`/`.catch`/`.finally` chain over an async service method compiles to a member coroutine `handler_N_run` and a
  starter `handler_N` with the ordinary handler signature. The starter takes the component's `AsyncEffectSlot`, calls
  `AsyncEffectHost::begin` (which cancels the previous run, so latest wins) and spawns the coroutine under the lent
  `TaskScope`; the handler returns before any step runs and the first step is a completion at the next drain. A
  non-idempotent method (manifest `"idempotent"` absent) is not replaced: `busy` is true while its run is in flight and a
  second start is ignored and counted (`ignored()`). The run ends with `finish(slot, generation)`, so a stale generation
  never frees a newer run. A refused spawn is `refuse()`: the slot is freed and a `Budget` failure is counted. Unmount
  cancels every handler slot. Several writes in one segment end with one `apply_state(); schedule_update();`. The
  tests (`codegen_async_chain_tsx_runtime`) drive it on the manual clock with a fake service.
- **Joins (ADR-124 slice 6).** `Promise.all/race/allSettled([a(), b()])` over service calls and
  `fetch` body reads (`appfw::fetch_json` / `fetch_text`, one child task each) is one `join` action and one step of the
  handler task. The generated coroutine creates the child service calls together with the run's `TaskContext` and
  awaits `appfw::join_all` (`runtime::when_all` that rejects with the first failure itself; `all`) or `runtime::when_all` (`allSettled`) or `runtime::when_any_value` (`race`), so the children are the
  run's children: a cancelled run cancels them, and the continuation never runs for a cancelled run.
  `allSettled` wraps each child in `appfw::settle`, which turns a failure into a value (cancellation still passes
  through). A `race` gives its children a `JoinScope` token linked to the run's, cancelled when the winner resolved
  and on any exit of the step, so the losers stop and the run's token is untouched. `appfw/async_join.hpp` is included
  by `async_effect_host.hpp`. The tests (`codegen_async_join_tsx_runtime`) drive all five forms on the manual clock.
- **Suspended app (ADR-124 decision 4).** A generated run `co_await`s `AsyncEffectHost::deliver()` after each
  step, and after a failed one, before anything writes state. While `set_suspended(true)` the run waits in the
  host's `DeliveryGate`; the request itself completes. At most `kParkedCompletions` (32) runs wait per host (the
  parked app or surface). One more drops the oldest, counted in `parked_dropped()`: it ends without a clause, and
  frees its slot. `set_suspended(false)` posts the waiting runs in the order their steps completed, so they drain
  under the per-tick budget. `BackgroundCoordinator::attach(host)` passes `Suspended` on. No window driver wires
  a coordinator by itself, as for its timer queue. A parked *row* is not this: its instances are unmounted and
  their runs cancelled.
- **Stale resource key (ADR-124 decision 1.7).** For a task whose call arguments read a `useResource` key
  (`ir::resources_read_by`), the generated run keeps the key it was started with and drops itself when the key
  differs after a step; `eval::TaskRunner` does the same at design time. The rule is
  [async-data-v1](../specs/async-data-v1.md) section 8.2.
- **Parameters.** The starter keeps the handler's usual signature and passes the run its own copy of each value:
  the list captures and the parameters by value, and the text a payload record borrows (`e.value`) as
  `std::string`s the copy is pointed back at. `eval::TaskRunner` keeps them with the run at design time.
- **Task-local await (ADR-104 slice 5).** An `async` service call bound with `const pending = api.load(id)` lives in
  the generated coroutine as a lazy `runtime::Task<T>` (`CreateTask`); `await pending` moves and awaits it once
  (`Await` of `method` `task`). The task carries the run's `TaskContext`, so a replaced or unmounted run cancels it
  with the rest of its steps; the analyzer and validator reject an unawaited, double-awaited or value-read local.
- **Design time.** The evaluator treats `await`, `try` and a join as no-ops, so the preview session and the GenUi
  sandbox host one `eval::TaskRunner` for async effects and handler tasks alike. A service is a synchronous fake
  (`Options::service_request`, the sandbox broker), `race` resolves to the first child, and `await sleep` is the only
  suspension, resumed by `advance()`; inside a `try` it is refused by name. A second start follows the manifest's
  `idempotent` flag, and a run whose instance left the tree is dropped. The GenUi broker resolves services of the
  root component only.
- **Async effect host (ADR-104).** `WindowDevice` owns a completion queue, a `TaskScope` and an `AsyncEffectHost`
  over the same clock and timer queue as its `TimerHost` and provides them in `services()`; `TestApp` provides the
  same three over a `ManualClock`. The group loop drains the device queue (and drains it explicitly per tick when a
  host attached another loop queue). An uncaught failure routes through the host's sink, which the device points at
  the diagnostics logger (`Async` category) and the `async.effect.failures` counter; an app root replaces it with
  `ui::boundary::AsyncEffectFailureRoute`, which turns the value into `BoundaryTable::report_async`. The tests
  (`app_window_services`, `appfw_async_effect_host`, `boundary_async_effect_route`) drive both paths.
- Shutdown cancels scopes, drains bounded queues, and waits with a timeout; no infinite join (worker pools return a `ShutdownOutcome`; see section 3.1).

## 6. GPU waits and present

- Never call `vkWaitForFences`/`vkDeviceWaitIdle`/blocking acquire/present on the UI thread.
- The frame scheduler owns fences/timeline semaphores. An async GPU task awaits a scheduler event
  that is resolved when the device signals completion.
- Acquire/present use timeouts and explicit states:
  `Acquire -> Record -> Submit -> Present -> Retire`.
- Out-of-date/suboptimal/device-lost transitions are handled by the same state machine as resize.
- Readback is for tests/tools only, on a worker, never in the frame loop.

## 7. Determinism and tests

- Deterministic tests use a manual executor with a stable FIFO order and simulated time.
- Tasks resume only from the queue, so a test pumps `CompletionQueue::run` and asserts the exact
  execution order and step count (`tests/unit/task_tests.cpp`); nothing runs on a timer or thread.
- Golden mode performs all required resource loads before the first tick, or uses a deterministic
  scheduler; no background thread may reorder visible work.
- Task completion order is part of the test contract.
- Traces include task ids/spans so a slow or blocked task is visible.
- Fuzz/soak tests: cancel storms, queue overflow, shutdown during load, device loss during upload.

## 8. Diagnostics

- Task counters: created/completed/cancelled/failed, queue depth, wait time, run time.
- Trace spans for task start/end/await/resume; correlation with frame/tick ids.
- Main-thread blocking detector (debug): asserts no blocking wait on the UI thread.
- Leak detector: outstanding tasks/scopes at shutdown.
- See [`diagnostics.md`](diagnostics.md).

## 9. Anti-patterns

- `future.get()`/`std::async` on the UI thread.
- Detached tasks mutating UI state from a worker.
- Unbounded task queues or "async everything".
- Blocking acquire/present/device waits in the frame loop.
- Using a coroutine to hide a state machine that needs explicit cancellation/rollback.
- Async layout/paint without immutable snapshots and generation checks.

## 10. Open questions

- Lazy vs eager `Task`: settled as lazy (B2); the coroutine-frame allocator/pool strategy is still
  open.
- Whether text shaping moves to the worker pool in V1.1 (no decision yet; see [`text.md`](text.md)).
- Render-thread ownership and command recording.
- Priority inversion between UI completions and background prefetch.
- Structured-concurrency library vs a small in-house implementation.
