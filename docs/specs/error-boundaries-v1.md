# Error boundaries v1

Status: proposed (Big Steps C and F, defined in [AGENTS.md](../../AGENTS.md#big-steps-group-work-dont-micro-step)). "V1" means the first-release scope ([AGENTS.md](../../AGENTS.md), Non-negotiables rule 8). Decision: [ADR-025](../../decisions/ADR-025-error-boundaries.md) (error boundaries). Supersedes the "no error boundaries" V1
limit in [ADR-007](../../decisions/ADR-007-compiler-ir.md) (compiler IR) and the text in [`component-model-v1.md`](component-model-v1.md) that rejected them (already updated there, section 7.1).

The runtime slice is implemented as `tessera_boundary` (`include/tessera/ui/boundary/`,
`src/ui/boundary/`) with unit tests in `tests/unit/boundary/` (section 11). Compiler/IR codegen
integration, the root boundary UI, and crash-report wiring are still pending.

An error boundary isolates a component subtree. It catches synchronous exceptions from
generated component code, shows a fallback, and prevents one failing widget from crashing the
app. Async errors are values routed to the owning boundary; they are not thrown across threads.

## 1. Semantics

### Caught by the boundary

- exceptions during child **build/update**
- exceptions during child **effect** execution/cleanup
- exceptions during child **event handler** dispatch
- exceptions from generated style/layout/paint callbacks inside the boundary
- `Error` values explicitly reported via `ErrorBoundary::report(Error)`

### Not caught

- errors in the boundary's own `onError` handler or fallback subtree (propagate to parent/root)
- fatal errors: OOM (out of memory)/`bad_alloc`, stack overflow, abort, process-level failures
- cancellation/timeout **as errors**: cancellation is a control outcome, not an error. A
  cancellation value stays silent; a cancellation signal caught as an exception at a boundary is
  surfaced once to the root handler as a non-error `TESSERA_BOUNDARY_CANCELLED` notification
  (section 11, rule 4)
- platform/GPU/device-loss failures (the HAL, hardware/OS abstraction layer ([`hal.md`](../design/hal.md)), and the runtime handle them)
- exceptions thrown across C ABI (application binary interface)/JNI (Java Native Interface)/ObjC (Objective-C)/Wasm (WebAssembly) (forbidden; convert to `Error` values)
- unhandled async exceptions on worker threads (never throw across threads; deliver `Error`)

Rule: **no silent catch**. Every caught error is reported once to diagnostics and/or `onError`.

## 2. Component API

```tsx
<ErrorBoundary
  fallback={<ErrorView />}
  onError={(error) => report(error)}
  resetKey={routeId}
  maxAutoRetries={0}
>
  <Child />
</ErrorBoundary>
```

| Prop | Default | Notes |
|---|---|---|
| `fallback` | required | Node subtree shown after a catch; accessible, no raw secrets |
| `onError` | optional | Receives `Error`; default logs via diagnostics |
| `resetKey` | optional | Change clears the error and remounts the child |
| `maxAutoRetries` | `0` | Auto-retry is off by default; manual retry is preferred |
| `catchEvents` | `true` | Catch event-handler exceptions; `false` for strict debugging |

V1 supports error boundaries; they are no longer in the rejected-pattern list. Fallback UI is a
normal component subtree; it may itself use components but not the same boundary.

## 3. IR shape

In the compiler IR (intermediate representation, [`ir-v1.md`](ir-v1.md) section 5.1), `ErrorBoundary` is a collection/wrapper node, not a visual scene node:

```json
{
  "id": "node::err",
  "kind": "ErrorBoundary",
  "props": {
    "resetKey": { "kind": "ref", "id": "state::route" },
    "maxAutoRetries": 0,
    "catchEvents": true
  },
  "events": { "onError": "bind::on_error" },
  "fallback": { "kind": "View", "id": "node::fallback", "children": [] },
  "children": [
    { "kind": "View", "id": "node::child", "children": [] }
  ]
}
```

Rules:

- `fallback` is required and must be a node subtree.
- `children` is exactly one subtree in V1 (wrap siblings in a `View`).
- `onError` is optional; if present it must resolve to a `bind::<id>` binding (a required member of the developer-owned component class, [ADR-040](../../decisions/ADR-040-generated-base-and-developer-class.md)).
- `resetKey` is optional; any value change resets the boundary.
- Nested boundaries are allowed; the nearest boundary catches first.
- The boundary itself is not painted; it does not affect layout.

## 4. State machine

```text
Normal --catch--> Fallback --reset/resetKey--> Normal
   ^                  |
   |                  +-- fallback throws --> Parent boundary/Root
   +-- retry (manual) --+
```

State:

```cpp
struct ErrorBoundaryState {
    bool has_error = false;
    Error error;
    std::uint32_t retry_count = 0;
    std::uint64_t reset_generation = 0;
};
```

Rules:

- On catch: detach/freeze the child subtree, cancel child-owned tasks/animations, clear refs,
  show fallback, record diagnostics.
- Reset: clear the error, dispose the failed subtree, rebuild the child, increment generation.
- `resetKey` change resets automatically.
- Retry is manual by default; `maxAutoRetries` > 0 uses the bounded schedule of section 4.1 and every
  catch that schedules or exhausts a retry is reported.
- Loop protection: the auto-retry budget **is** the loop guard. Exhausting it reports
  `TESSERA_BOUNDARY_LOOP` once for the failure episode and disables auto-retry for that boundary
  until it is reset; do not spin.
- If fallback/onError throws, propagate to the nearest parent boundary/root handler.
- Unmount cancels pending errors; no callback after teardown.

### 4.1 Decided auto-retry policy

Auto-retry is off by default (`maxAutoRetries = 0`). When it is enabled, the policy is a fixed,
deterministic schedule, not an adaptive one:

| Retry ordinal | Backoff |
|---|---|
| 1 | 250 ms |
| 2 | 500 ms |
| 3 | 1000 ms |
| 4 | 2000 ms |
| 5 | 4000 ms (cap) |

- At most five automatic retries per failure episode; `maxAutoRetries` is clamped to five, so one
  failure can run the guarded work at most six times. The budget counts **retries, not runs**, and
  that is the only reading that reaches the decided 4 s cap: a four-retry budget would stop at 2 s.
  The guarded work therefore runs at most six times (the initial attempt plus five retries); this
  is the decided behavior and is not changed by the wording of the prop or this section.
- Backoff doubles and is capped at 4 s; the schedule is not configurable per boundary in V1.
- Time is injected (fixed-step seconds). The policy never reads a clock and never sleeps: the caller
  passes the current fixed-step time in and receives a deadline to compare against. Tests therefore
  assert readiness at exactly 250/500/1000/2000/4000 ms.
- After the fifth retry fails, retry is disabled for that boundary and `TESSERA_BOUNDARY_LOOP` is
  reported once; the fallback stays shown. A manual reset (or a `resetKey` change) clears the guard
  and restores the budget.
- Async error values never consume the auto-retry budget (section 6); a fallback failure never
  auto-retries.


## 5. Exception policy and codegen

- Exceptions are allowed at **API/component boundaries**, not in frame-critical loops.
- Generated component entry points (build/update/effect/event) are guarded by the boundary;
  codegen emits a guard at the boundary scope, not a try/catch per line.
- Recoverable hot paths use `Error`/`std::expected`; exceptions are a safety net.
- No throw across C ABI/JNI/ObjC/Wasm; convert to `Error` and report.
- Do not mark boundary guard functions `noexcept`; a throw inside `noexcept` terminates.
- If a build disables exceptions, error boundaries use explicit `Error` results; arbitrary
  throws cannot be caught. V1 generated code assumes exceptions are enabled.
- Boundary guards must preserve deterministic behavior and not swallow cancellation.

## 6. Async errors

- Async tasks return `Result<T, Error>`; they never throw across threads.
- A task's error handler reports to the owning boundary:
  `boundary.report(std::move(error))`.
- A compiled async effect's uncaught failure arrives as `AsyncEffectHost::report_failure`; install the
  `AsyncEffectFailureRoute` sink (issue #1524) on the host to turn that value into
  `BoundaryTable::report_async`, so the owning boundary shows its fallback and calls `onError`.
- The report is delivered on the UI thread at a frame boundary.
- If the boundary/child is gone, drop the report with a diagnostic (no stale callback).
- Cancellation is not an error; do not show the fallback for cancellation.
- The two cancellation paths differ (section 11, rule 4). An async cancellation **value** is silent:
  the task owner produced that value, so there is no new event to notify. A cancellation **signal
  caught as an exception** at a boundary notifies the root handler exactly once with
  `TESSERA_BOUNDARY_CANCELLED` and is counted in
  `BoundaryTable::cancellation_notifications()`. Neither path calls `onError`, changes boundary
  state, or consumes a retry.
- Timeout is an error only if the caller chooses to surface it.

## 7. Diagnostics and privacy

Codes:

```text
TESSERA_BOUNDARY_CAUGHT
TESSERA_BOUNDARY_CANCELLED
TESSERA_BOUNDARY_FALLBACK_FAILED
TESSERA_BOUNDARY_LOOP
TESSERA_BOUNDARY_RESET
TESSERA_BOUNDARY_ASYNC
```

`TESSERA_BOUNDARY_CANCELLED` is the one non-error code: it is the notification for a cancellation
caught as an exception (section 11, rule 4). It reaches `RootHandler::on_root_error` but never
`onError`, and the table counts it in `BoundaryTable::cancellation_notifications()` (a monotonic
lifetime counter, scrape-ready for `diagnostics::MetricsRegistry`) so a cancellation cannot be
invisible. Every other code is an error report.

- Record boundary/component id, error code/message, source span, retry count, generation.
- Stack traces are debug/diagnostic only, never user-facing by default.
- Redact secrets/PII from messages/logs/crash dumps.
- `onError` runs on the UI thread; it must not block or throw.
- Telemetry is opt-in; no raw user content.

## 8. Resource and lifetime rules

- On catch, cancel child-owned tasks/animations, release refs, detach the subtree.
- Do not destroy the boundary/parent; only the failed child subtree is isolated.
- Fallback owns its nodes; dispose on reset/unmount.
- GPU resources follow the normal retirement rules (after frames in flight).
- Async completions for the failed child are discarded or routed to the boundary.
- No use-after-free from a stale task/event.

## 9. Testing

- Throw in child build/update/effect/event handler -> fallback shown, error logged.
- Nested boundaries: nearest catches; parent unaffected.
- Fallback throws -> parent/root catches; no infinite loop.
- Reset/retry/resetKey -> child rebuilds; state/resource cleanup correct.
- Async error report -> fallback; cancellation does not.
- Fatal/OOM/device-loss -> not caught by component boundary; root handler.
- No throw across FFI; error values only.
- Loop protection/rate limiting.
- Accessibility of fallback; no focus trap/regression.
- Redaction/telemetry tests.
- Golden (reference-image, [`golden-tests-v1.md`](golden-tests-v1.md)) fallback rendering at fixed theme/DPI.

## 10. Open questions

- Whether `catchEvents` (default `true`, section 4) should ever be changed per build type; the default itself is decided.
- ~~Auto-retry policy and backoff.~~ Decided: section 4.1 (250 ms doubling, 4 s cap, five retries,
  loop guard on the fixed-step clock).
- ~~Retry budget reading.~~ Decided: "at most five retries" counts retries, not executions, so the
  guarded work runs at most six times; that is the only reading that reaches the 4 s cap
  (section 4.1).
- ~~Whether a cancellation is reported.~~ Decided: a cancellation value stays silent, while a
  cancellation signal caught as an exception notifies the root handler once as
  `TESSERA_BOUNDARY_CANCELLED` and is counted; neither path is treated as an error
  (section 11, rule 4).
- Root boundary default UI and crash-report integration.
- No-exceptions build support and codegen strategy.
- Which errors are fatal vs recoverable per subsystem.
- Boundary-aware async ownership API.
- Error boundary interaction with suspense/loading (suspense is rejected in V1, [`component-model-v1.md`](component-model-v1.md) section 8; no release assigned).

## 11. Runtime slice (implemented)

`tessera_boundary` is the runtime half of this spec. It is UI-independent (no scene, no GPU) so
codegen can guard generated entry points without pulling in the renderer. Design rationale and the
routing/test map live in [`../design/error-boundaries.md`](../design/error-boundaries.md).

| Header | Owns |
|---|---|
| `tessera/ui/boundary/error.hpp` | `Error` value, `ErrorClass` (recoverable/cancellation/fatal/platform), `FailureSite`, marker exceptions, conversions |
| `tessera/ui/boundary/report.hpp` | `Report`, the six diagnostic codes, `ReportSink`/onError, bounded `MemoryReportSink` |
| `tessera/ui/boundary/retry_policy.hpp` | the section 4.1 retry state machine and the published schedule |
| `tessera/ui/boundary/boundary.hpp` | `BoundaryTable` (registry, routing, fallback, reset, async report, cancellation notification counter, cleanup seam `SubtreeOwner`) and `RootHandler` |
| `tessera/ui/boundary/guard.hpp` | the synchronous catch point `run_guarded` and `capture_current_error` for an FFI/thread edge |

Rules the implementation fixes:

1. **One catch, one report.** A caught failure always produces exactly one `Report`, delivered to
   the boundary's onError or to the diagnostics sink. There is no API that marks a failure handled
   without reporting. A cancellation caught as an exception is the one non-error case: its single
   `Report` (`TESSERA_BOUNDARY_CANCELLED`) goes to the root handler instead of onError.
2. **Classification uses the catch chain, not RTTI.** `run_guarded` catches everything and
   `capture_current_error` rethrows inside a fixed clause order (`CancellationSignal`,
   `PlatformFailure`, `std::bad_alloc`, `std::exception`, `...`), so OOM stays fatal and no
   `typeid`/`dynamic_cast` runs on the exception path.
3. **Escalation never falls back.** Fatal/platform classes, a failure with no registered catcher,
   and an event throw from a boundary with `catchEvents = false` go to `RootHandler::on_root_error`
   with `boundary = kRootBoundary`; the component boundary keeps its state.
4. **Cancellation is never an error, but never invisible.** Both paths return
   `BoundaryDisposition::Cancelled`, show no fallback, call no `onError`, store no error, change no
   state, and consume no retry. The async **value** path is otherwise silent (the task owner
   produced the value). The exception **signal** path notifies `RootHandler::on_root_error` exactly
   once with code `TESSERA_BOUNDARY_CANCELLED` and `ErrorClass::Cancellation`, and increments
   `BoundaryTable::cancellation_notifications()` (AGENTS.md non-negotiable 16: cancellation reaches
   the root handler).
5. **The guard is the only throw-to-value conversion.** `run_guarded` is deliberately not
   `noexcept`; a foreign exception is converted at the bridge edge with `capture_current_error`
   instead of crossing the ABI.
6. **Cleanup is one seam.** `SubtreeOwner::dispose_subtree` is called exactly once per disposed
   subtree (failed child on catch, fallback on reset/retry/unmount), which is where the runtime
   cancels child tasks/animations and releases refs (section 8).
7. **Async is value-routed.** `BoundaryTable::report_async(id, generation, Error, now)` drops a
   stale id/generation with a `TESSERA_BOUNDARY_ASYNC` diagnostic (`Report::dropped`) and never
   calls onError for it.

Tests (ctest names): `boundary_model` (fallback, catastrophic routing, `catchEvents`, reset,
redaction, unmount cleanup), `boundary_retry` (exact 250/500/1000/2000/4000 ms schedule, budget cap,
loop guard, injected clock), `boundary_nested` (nearest catch, fallback failure, async routing,
stale drop, silent async cancellation), `boundary_guard` (catch point,
unknown/OOM/platform/cancellation, FFI conversion, a throwing onError), `boundary_cancellation`
(exception-path notification exactly once with the non-error class, per-catch counter, silent value
path, no cleanup or retry, cancellation while the fallback is live, unmounted source).

