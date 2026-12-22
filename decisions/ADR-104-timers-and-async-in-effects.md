# ADR-104: Timers and async work inside `useEffect`

- Status: Implemented
- Date: 2026-12-08
- Area: runtime
- Issues: #1524, #1526
- Evidence: [async_effect_host.cpp](../src/appfw/async_effect_host.cpp), [timer_host.cpp](../src/appfw/timer_host.cpp) and [forms_async_tests.cpp](../tests/unit/forms_async_tests.cpp) implement timers and async effects.
- Related: [ADR-050](ADR-050/README.md) (`TaskScope`, the timer wake source), [ADR-090](ADR-090-no-imperative-animation-apis.md)
  (no imperative animation), [ADR-069](ADR-069-awaitable-declares-no-resume.md), [ADR-021](ADR-021-async-runtime.md)
  (never block the UI thread), [async.md](../docs/design/async.md), [jsx-subset-v1-jsx.md](../docs/specs/jsx-subset-v1-jsx.md)
  section 12.1, [ir-v1.md](../docs/specs/ir-v1.md) sections 2 and 2.1, issues #1524 and #1526
- History: **Accepted** for timers (implemented); async effects **implemented in a constrained form** (`await sleep(ms)`, awaiting an `async` manifest service method, task-local `await` of another `Task<T>`, `try/catch/finally`, the `useEffect(() => { void run(); async function run() { ... } })` spelling, an `onError` callback, the `WindowDevice` host and diagnostics failure routing; see "Implemented slice" 1-5)

## Context

A port assessment of a large React admin app found two things that no component can express today without a
native `bind::` body: **timers** (`setTimeout` / `setInterval` / debounce, the commonest effect in such an app)
and **`await`** (any effect that loads something). The subset rejects `async`/`await` outright
(`TESSERA_JSX_SUBSET_ASYNC`) and accepts only setter, dispatch and service calls in an effect that has no native
region (#1228, #1235). Both needs have a runtime already: `runtime::TimerQueue` is the loop's wake source and
`appfw::TaskScope` is the structured-cancellation scope of ADR-050. What was missing is a lowering that ties their
lifetime to the effect, so that the React bugs these patterns invite (a leaked interval, a stale response writing
state after the dependency changed) are unrepresentable.

## Decision 1: timers (implemented)

1. **Forms.** In a `useEffect` body (and only there) with no `bind::` annotation, a top-level statement may be
   `setTimeout(cb, ms[, { keepAlive: true }])` or `setInterval(cb, ms[, { keepAlive: true }])`, optionally stored as
   `const t = setTimeout(...)`, and `clearTimeout(t)` / `clearInterval(t)` on a handle the **same effect** stored (in
   its body or its cleanup). `cb` is a parameterless arrow of setter, dispatch and service calls, or the name of a
   declared inline handler: the inline-handler subset of jsx-subset-v1.md section 9.2, so a callback needs no native
   region. `ms` is a pure expression. The optional third argument is exactly `{ keepAlive: true }` or
   `{ keepAlive: false }` (one boolean literal, no spread) and opts the call out of the surface pause below; any other
   option shape is `TESSERA_IR_UNSUPPORTED`. A component symbol of the same name shadows the global. Anything else (a
   native `bind::` callback, a clear of an unknown handle, a timer in an event handler or in a timer callback) leaves
   the effect needing a `bind::` region, exactly as before. The handle is never a value: it only names the call site,
   so `clearTimeout` is allowed only on a handle stored in the same effect and no id is exposed.
2. **Ownership is the effect's.** The timers an effect starts end with the run that started them: its cleanup, a
   change of its dependencies and unmount all cancel them, before the cleanup of the next run starts them again.
   `return () => clearTimeout(t)` is therefore redundant but accepted, since React code writes it.
3. **IR.** Two additive action kinds, valid only in an effect's handler or cleanup: `startTimer` (`target`
   `timer::<n>`, a pure `value` delay in ms, `method` `timeout`|`interval`, `callback` a parameterless `handler::N`)
   and `clearTimer` (`target`). The validator enforces the shape, that each call site starts once, that a clear names
   a site the same effect started, and that no other handler starts a timer. A component without a timer writes
   the bytes it wrote before.
4. **Runtime.** `tessera::appfw::TimerHost` (service id `tessera.timers`) arms one `TimerSlot` per call site on the
   loop's `TimerQueue`, measured on the injected `Clock` (a `ManualClock` in tests; no wall clock is read). Lowering
   adds the implicit requirement `svc::timer_host`, so the generated component resolves the host once at mount like
   any service, startup validation names a component whose host is missing, and the arm/restart/disarm calls are
   cached-pointer reads. A bare harness that never attached a host runs no timer. Arming restarts an armed slot;
   disarming is idempotent; the callback runs the inline handler and then `schedule_update()`, so an effect that
   depends on what the callback wrote re-runs.
5. **Limits.** An interval is clamped up to `kMinTimerIntervalMs` (50 ms): a faster period is a frame driver, which
   ADR-090 rejects. A full queue refuses the timer (the slot stays disarmed). A `Suspended` app pauses the queue
   (`BackgroundCoordinator`), so timers are held while it is in the background. Per surface (follow-up 4, #1526): a
   `TimerHost` owns a `TimerGate` on the queue entries it schedules, so a hidden/occluded/minimized `WindowHost` (or a
   backgrounded/screen-off platform life in the preview) holds only its own non-`keepAlive` timers: deadlines are kept,
   nothing fires or wakes, and an overdue timer fires once after resume. `WindowHost::services()` provides that
   per-window host (sharing the group clock and queue); a `keepAlive` timer binds no gate. The design-time evaluator
   treats a timer as a no-op, like focus. Static UI still idles: nothing is scheduled while no effect has a timer
   armed, and an armed one is the loop's next wake deadline, never a poll.
6. **Sugar (implemented, #1526).** `useTimeout(fn, ms[, { keepAlive: true }])`, `useInterval(fn, ms[, { keepAlive:
   true }])` and `useDebouncedValue(v, ms[, { keepAlive: true }])` are not new IR: they are the effects above.
   `useInterval(tick, d)` is `useEffect(() => { setInterval(tick, d); }, [d])` with the latest `tick` (ADR-153); `useDebouncedValue` is a state cell
   plus an effect that `setTimeout`s the copy and restarts on every change of `v`. They are implemented as a shim
   rewrite (`src/compiler/analyzer/src/shim_timers.cpp`, run by the shim pass before the rules), not as a library hook
   module: custom hooks are not importable from a package yet, and a rewrite adds no runtime. Forms and limits:
   jsx-subset-v1-jsx.md section 12.1.

7. **Clock (`useNow`, issue #1611).** `const now = useNow(ms);` gives a component a value that refreshes on a
   schedule (Timer, Timestamp's relative time). It is one more shim rewrite, not a new runtime: a `float` state cell
   plus an effect whose internal statement `tesseraClock(set, ms)` lowers to `startTimer` with `method` `now`
   and `result` the cell. The generated code writes `TimerHost::now_ms()` into the cell when the effect runs and
   arms an interval of `ms` (clamped as above) that writes it again on each deadline; `ms <= 0` reads once and
   arms nothing. So the effect still owns the tick (a changed `ms` restarts it, unmount cancels it), the wake is
   the queue's next deadline, and a paused or static component costs no queue entry. `now_ms()` is
   `floor(clock * 1000)` plus an epoch offset the composition root sets once (`system_epoch_offset_ms`), so the
   value is Unix milliseconds in an app and exact under a `ManualClock`. The hook's initial value is a fixed preview
   instant (2026-01-01T00:00:00Z), which is what a design-time preview, which runs no effect, renders. Not contentious enough for its own ADR:
   it adds no capability beyond decision 1 (a reader could write the same effect if a clock read existed in the
   subset), and ADR-090 stands because the period clamp applies.

## Decision 2: async effects (design)

1. **Forms.** `useAsyncEffect(async () => { ... }, [deps])` and the equivalent
   `useEffect(() => { void run(); async function run() { ... } }, [deps])`. The deps rule is unchanged
   (`TESSERA_REACT_EFFECT_DEPS`).
2. **Awaitable operands only**: a typed service call whose manifest method is declared `async` (it returns
   `runtime::Task<T>` in C++), `sleep(ms)` (a `TimerHost` one-shot awaited as a task, so it shares Decision 1's
   clock and pause), and another `Task<T>`. No arbitrary Promise exists, so none is accepted.
3. **Results reach the UI only through setters and store actions.** There is no return value. Each `await` is a step
   boundary; between steps the body is the inline-handler subset.
4. **Lowering.** The effect gets `async: true`; its body lowers to a coroutine `runtime::Task<void>` spawned in the
   component's `TaskScope` (ADR-050 section 5), created with the scope's `TaskContext`. `Task` checks the token
   before every resume, so cancelling the scope's child on cleanup, dependency change or unmount means a cancelled
   task never reaches its next setter: the stale-result guard is structural and there is no `cancelled` flag to
   forget. A full scope refuses the spawn (bounded, no detached work).
5. **Errors.** One `catch (e)` that calls setters, or an `onError` callback; an uncaught error is a value routed to
   the boundary and diagnostics (ADR-025), never an exception across the frame loop.

### Implemented slice (issue #1524)

What landed of decision 2, and where it deliberately narrows the text above:

- **Form.** `useAsyncEffect(async () => { ... }, [deps])` only (the parser accepts `async` as that call's first argument and
  `await` in that body; the front end rewrites it to the `useEffect` of an async arrow, import included). The
  `void run(); async function run()` spelling needs function declarations in an effect and is not built.
- **Awaitable.** `sleep(ms)` only, lowered to `runtime::delay` on the run's `TaskContext`. A typed service call with an
  `async` manifest method, result binding, `catch` and `onError` are not built (the services manifest has no `async`
  flag yet).
- **Body.** The inline-effect statements of decision 1 plus top-level `await sleep(ms)`; no `await` in an `if` or a nested arrow,
  no `bind::` region, no cleanup (the run is cancelled for the effect).
- **IR.** `Action::Await` (`method` `sleep`, pure `value`) and `Effect.async`; the validator keeps `await` to the top level of
  an async effect's handler. The generated handler is a member coroutine split at its awaits, each segment ending with
  `apply_state(); schedule_update();`.
- **Runtime.** `appfw::AsyncEffectHost` (service `tessera.async_effects`, requirement added implicitly) with one
  `AsyncEffectSlot` per effect. `begin(slot)` cancels the slot's previous run and returns a context whose token is a fresh
  source linked to the scope's; `spawn` hands the task to the lent `TaskScope`. **Deviation:** the scope is the root's
  (window or app), not one per component; the slot's linked token gives each effect its own cancellation unit for the same
  guarantee without a scope per instance.
- **Tests.** `appfw_async_effect_host`, `lowering_async_effect`, `ir_validate_async`, `codegen_async_tsx_runtime`.

### Implemented slice 2 (issue #1524, service awaits and errors)

- **Awaiting a typed service call.** `"async": true` on a manifest method; `await svc.m(args)` and `const r = await svc.m(args)`
  lower to an `await` action with `method` `call` (`target`, `callee`, `args`, `result`, `result_type`). The generated
  coroutine does `co_await Svc().m(tessera_context, args...)`: **the async method takes the run's `TaskContext` first** (an
  owner decision to confirm), so the request is created in the effect's cancellation unit and ends with the run; a
  replaced or unmounted run's request is cancelled, not just ignored.
- **Errors.** `try/catch/finally` is the `try` action (`then_actions`, `catch_actions`, `finally_actions`, `result` the
  catch variable, `has_catch`). The catch variable is the error text (`e`, `e.message`). Choices: `await` only in the
  try body (C++ forbids `co_await` in a handler); a catch or finally body is setter statements; a cancelled run runs no
  clause (a cancelled task never calls a setter, so `finally` is not a cleanup); a `try` with no catch reports the error
  after its `finally` and ends the run.
- **Error surface.** An uncaught error is `AsyncEffectHost::report_failure(effect, text)`: counted, last text kept (256
  bytes), handed to an installable sink; the TaskScope's `failed()` stays 0. **Open:** wiring the sink to an error
  boundary and ADR-025 diagnostics.
- **Tests.** `ir_validate_async`, `services_manifest`, `services_typings`, `codegen_async_service_tsx_runtime` (generated C++
  over a TestApp: value through setters, replaced run, catch/finally, uncaught failure, unmount).

### Implemented slice 3 (issue #1524, wrapper spelling and `onError`)

- **`useEffect` spelling.** `useEffect(() => { void run(); async function run() { ... } }, [deps])` is accepted: the parser
  accepts `async function run() { ... }` (parameterless) and `void run();` only in the callback arrow of a `useEffect`,
  and the async-effect rewrite folds the function body into that arrow, marking it async (same IR and semantics as
  `useAsyncEffect`). The body must be exactly the declaration and the `void run();` start (in either order); any other
  statement, a mismatched or duplicate start, a missing declaration, or a `void` elsewhere is `TESSERA_JSX_SUBSET_ASYNC`
  (`TESSERA_JSX_SUBSET_OPERATOR` for `void` outside the callback).
- **`onError`.** `useAsyncEffect(async () => { ... }, [deps], onError)` and the same fourth argument on the `useEffect`
  spelling accept a parameterless arrow or one taking `(e)` (the error text, like `catch (e)`), whose body is setter,
  dispatch and service calls only. Lowering wraps the whole run in one `try` whose catch is the callback: an error nothing
  caught in the body reaches the callback instead of `report_failure`, and cancellation still runs no clause. Reads in the
  callback are effect dependencies (`TESSERA_REACT_EFFECT_DEPS`); a bad shape, or `onError` on a sync effect, is
  `TESSERA_REACT_HOOK_ARG`.
- **`TestApp` wiring.** `TestApp` owns a `TaskScope` and an `AsyncEffectHost` over its clock, timer queue and completion
  queue and provides the host in `services()` next to `TimerHost`, so an async effect needs no test wiring.
- **Tests.** `lowering_async_effect` (both spellings, `onError` lowering and rejections), `codegen_async_service_tsx_runtime`
  (`Fallback`: wrapper spelling + `onError` over the fake catalog and the no-wiring `TestApp` host), and the
  `codegen_async_effect` golden (`Pulse.g.hpp`: both spellings, `sleep`, `onError` `try` wrapper, cancellation rethrow).

### Implemented slice 4 (issue #1524, host wiring and diagnostics)

- **Window host.** `WindowDevice` owns a `CompletionQueue`, a `TaskScope` and an `AsyncEffectHost` over its `Clock`
  and `TimerQueue`, provides the host in `services()` next to `TimerHost` (so `WindowHost::services()` resolves it
  through the parent scope), and exposes `async_effect_host()`. The group loop drains the device queue by default; a
  host that attached another completion queue (`WindowHost::attach_completions`) still drains the device's queue
  each tick (`WindowDevice::pump_async_completions`), so an attached queue never strands an effect run.
- **Failure routing.** `WindowDevice` installs the `AsyncEffectHost` failure sink: `report_failure` increments the
  `async.effect.failures` counter (when the group has a `MetricsRegistry`) and logs one `Error`/`Async` record
  through the borrowed `diagnostics::Logger` (the logger redacts paths; the message is bounded to 256 bytes). An app
  root replaces the sink (`async_effect_host().set_failure_sink`) to route failures to its error boundary (ADR-025);
  no exception crosses the frame loop.
- **Tests.** `app_window_services` (service resolution, a run drained by the group loop, a run drained with another
  queue attached, default diagnostics record + counter, sink replacement) and `appfw_async_effect_host` (failure
  counter, bounded last text, installed sink).

### Implemented slice 5 (issue #1524, task-local `await` of another `Task<T>`)

- **TSX surface.** In an async effect or handler, `const pending = api.load(id);` binds the lazy `Task<T>` of an
  `async` manifest method as a local, and `await pending;` / `const name = await pending;` awaits it later as one
  step. The binding is top level or in a try body and the await is in the same body (an outer binding may be awaited
  inside a try body); a local is awaited once, cannot be read as a value, and cannot be left unawaited
  (`TESSERA_JSX_SUBSET_ASYNC`); a void task cannot be bound with `const` (`TESSERA_JSX_ASYNC_TYPE`). Errors follow
  the existing try/catch/onError/host route; an async handler needs a catch.
- **IR and codegen.** `ActionKind::CreateTask` (`createTask` in JSON: `target`, `callee`, `args`, `result`,
  `resultType`) emits `auto <task> = Svc().method(tessera_context, args...);` in the run's coroutine, so the task is
  lazy and shares the run's context/token. `Await` with `method` `task` (`target` the local, optional `result` /
  `resultType`, copied `idempotent`) emits `co_await std::move(<task>);`. The validator checks placement, single use,
  void binding and the error route; the evaluator treats `createTask` like the other host actions (a no-op).
- **Tests.** `lowering_async_handler` (both accepted forms, the outer-task-in-try form, unconsumed, double await,
  unknown target, value read, void binding, unhandled async handler, task inside `if`, sync effect) and `ir_validate_async`
  (task actions, JSON, rejections), plus `codegen_async_service_tsx_runtime` (`TaskLocal`: value through setters,
  failure through catch, dependency-change replacement, `TaskLocal.g.hpp`).

## Consequences

- Timers cost one `TimerSlot` (16 bytes) per call site and one queue entry while armed; nothing is allocated per
  fire. Arming copies the callback into the queue once.
- A component that uses a timer now needs a `TimerHost` in its service scope. The window's device group provides one next
  to the loop's `TimerQueue` (`WindowDevice::services()`, #1611), and `TestApp` does the same on its `ManualClock`.
- A component with an async effect needs an `AsyncEffectHost` in its service scope. `WindowDevice::services()` and
  `TestApp` provide one over their clock, timer queue and completion queue; the device's default failure sink logs to
  the diagnostics logger and the `async.effect.failures` counter.
- ADR-090 stands: the clamp and the rejection of `requestAnimationFrame` keep timers from becoming a render loop.

## Alternatives considered

- **Timers as a behavior hook** (`useInterval({ ms, onTick })`): a behavior may not invoke callbacks and is ticked
  per frame, so it has no wake deadline and would not fire for an idle UI.
- **A native `bind::` body for every timer** (status quo): correct but forces C++ for the most common effect.
- **Exposing handle ids**: invites a handle escaping its effect, which is exactly the leak this removes.

## Follow-up

Open and exact: (1) the rest of async effects, Decision 2 (`onError`, the
`useEffect(() => { void run(); async function run() { ... } })` spelling, `WindowDevice` host wiring and diagnostics
failure routing landed in slices 3-4, task-local `await` of another `Task<T>` in slice 5; the sink-to-boundary route
landed as `AsyncEffectFailureRoute`, still open: a compiled error-boundary root registering it; the service awaits and
`try/catch` landed, see slice 2);
(2) done (`useTimeout` / `useInterval` / `useDebouncedValue` are shim rewrites, #1526); (3) done (#1611/#1524):
`WindowDevice` (the loop's owner, which every `WindowHost` presents through) provides a `TimerHost` on its clock and
timer queue, anchored once with `system_epoch_offset_ms`, and an `AsyncEffectHost` on its completion queue, in a frozen
`services()` scope (the group host has no surface gate; `WindowHost::services()` puts its own surface-gated
`TimerHost` in front), and `TestApp` provides both on its `ManualClock`; (4) done (#1526): per-surface hidden/occluded pause through a `TimerHost`
`TimerGate` (a per-window `TimerHost` in `WindowHost::services()` and the preview's
background/screen-off platform life), with the `{ keepAlive: true }` opt-out on raw timers,
`useTimeout`, `useInterval`, `useDebouncedValue` and `useNow`; (5) done: a literal `setInterval`
delay below the clamp lowers with `TESSERA_JSX_TIMER_INTERVAL_CLAMPED` (warning).

## Owner decisions (2026-12-08)

- One root-level `TaskScope` with a cancel token per effect is accepted for `AsyncEffectHost` (the deviation from one scope per
  component); each effect is still cancelled on a dependency change and on unmount.
- `useTimeout`, `useInterval` and `useDebouncedValue` stay bare-name compiler rewrites. Move them to an importable package hook once
  packages can export hooks.
