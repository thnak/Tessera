# appfw vs GPUI: what each calls "application management"

Status: reference study, not normative. It compares the `appfw` application/service layer
([ADR-050](../../decisions/ADR-050/README.md), [gap survey](appfw-gap-survey.md)) with Rust GPUI's
application model, and records which ideas are worth borrowing for the heavy-memory work
(`docs/specs/heavy-memory-v1.md`, landing with PR #1764). It decides nothing; section 9 lists
the concrete follow-up slices the comparison suggests.

Sources read on 2026-12-14:

- GPUI, standalone repository `zed-industries/gpui` at commit `393c7b3` (2026-12-14). Files cited
  by path under `crates/gpui/src/`.
- Tessera at `836bdf5` plus the `feat/heavy-budget` worktree for the #1764 headers.
- Zed's editor crates (`crates/zed`, `crates/workspace`, …) were **not** surveyed. Anything Zed
  implements above GPUI is outside this note and is marked **(unverified)** where guessed.

"GPUI" below means the framework crate only. Zed builds editor-level layering on top of it; that
layering is not part of GPUI and is not what the comparison table measures.

## 1. The short answer

GPUI has no service registry, no ordered start/stop, no application state machine, no declared
memory budgets, and no memory-pressure ladder. Its "application management" is a single mutable
context plus Rust ownership:

- `Application(Rc<AppCell>)` wraps a `RefCell<App>`; `Application::run()` hands the event loop to
  the platform.
- Long-lived state is an `Entity<T>` in a `SlotMap`, or a `Global` singleton keyed by `TypeId`.
- Lifetime ends when the last `Entity` handle drops; an `observe_release` callback runs before the
  entity is dropped.
- OS memory pressure is a single `on_memory_warning` callback, documented for mobile, with no
  level, no ordering and no accounting.

Tessera's `appfw` answers a strictly larger question: it owns the lifecycle, the ordering, the
termination gate and, since #1764, the memory contract of developer services. The gap is not a
quality difference; it is a scope difference. GPUI is a UI runtime. `appfw` is an app framework.

## 2. GPUI's model, component by component

### 2.1 One context

`App` (`crates/gpui/src/app.rs`) is the whole application: platform handle, text system, action
registry, foreground/background executors, entity map, windows, keymaps, globals, and every
observer set. `Context<T>` derefs to it. Everything runs inside a `&mut App` borrow; the `AppCell`
wrapper exists to catch double borrows with an origin comment.

`Application` is deliberately thin: builder-style configuration (`with_assets`,
`with_http_client`, `with_quit_mode`, `with_windowing`), then `run(on_finish_launching)` which
calls the platform's run loop. `run_embedded` plus `ApplicationHandle` exist so an embedder can
drive the app from its own loop.

### 2.2 Entities and globals

`EntityMap` is a `SlotMap<EntityId, Box<dyn Any>>` with per-entity reference counts
(`crates/gpui/src/app/entity_map.rs`):

- `Entity<T>` is a strong handle (clonable, refcounted); `WeakEntity<T>` upgrades to `None` after
  release. `Entity<T>::read`/`update` take the `App`/`Context` because the value lives in the map,
  not in the handle.
- When the count reaches zero, the entity is queued as dropped. `App::release_dropped_entities`
  fires `observe_release` listeners first, then removes observers, event listeners, window
  invalidators and window links.
- `Global` is the singleton shape: one value per implementing type in `globals_by_type`, read by
  `cx.global::<T>()` and written by `set_global`. Globals drop last, deliberately, so entity tasks
  and callbacks are cancelled before the runtime those tasks use goes away.

There is no notion of a service dependency, a start order, a stop deadline or a service state.
Ordering is whatever the code does inside `on_finish_launching` and whatever the entity graph
implies through handles.

### 2.3 Windows and quit

Windows live in `SlotMap<WindowId, Option<Box<Window>>>`. Closing policy is `QuitMode`:

| `QuitMode` | Behaviour |
|---|---|
| `Default` | `Explicit` on macOS, `LastWindowClosed` elsewhere |
| `LastWindowClosed` | quit when the last window closes |
| `Explicit` | quit only through `App::quit()` |

`App::shutdown()` removes quit observers, clears window handles and windows, flushes effects, then awaits
the `on_app_quit` futures with `SHUTDOWN_TIMEOUT` = 200 ms. A timeout is logged, not retried. On
Wasm the futures are detached as best-effort because the loop cannot block.

The mobile lifecycle surface is `on_app_lifecycle(AppLifecyclePhase)` and `on_memory_warning`.
Desktop platforms do not emit either. `on_memory_warning` is a bare `FnMut(&mut App)`; the
platform docs name iOS `didReceiveMemoryWarning` and Android `onTrimMemory`, and nothing maps those
signals to a severity or an ordered eviction.

### 2.4 Scheduling and activity

`BackgroundExecutor` and `ForegroundExecutor` own task scheduling. Both return `Task<R>` handles
(cancellation on drop), with priority variants and an idle lane (`spawn_when_idle`,
`idle_time_remaining`). `prevent_idle_sleep`/`ActivityGuard` keeps the machine awake for a reason
while a guard is held. `PowerMode` reports the OS power state.

### 2.5 Test seams

`TestAppContext`/`HeadlessAppContext` drive the app deterministically. With
`gpui_leak_detection`, the entity refcount table becomes a leak detector:
`leak_detector_snapshot()` and `assert_no_new_leaks()` compare counts around a test. Without the
feature they are no-ops. The per-App element arena is a separate allocation so multiple Apps can
run in one test process without aliasing.

## 3. Tessera's model, for contrast

Only the shape, since the contracts live elsewhere:

- `appfw::ServiceRunner` runs ordered start and reverse stop, one transition at a time, bounded by
  a deadline and driven by the completion queue (`include/tessera/appfw/service_runner.hpp`).
- `appfw::Application` owns the app state machine, derives state from the window-set aggregate,
  dispatches lifecycle transitions in start order, and gates termination with a `Defer` vote
  (`include/tessera/appfw/application.hpp`; ADR-050 section 2).
- Services have explicit states — `Registered`, `Starting`, `Started`, `Stopping`, `Stopped`,
  `Failed`, `Abandoned` — and cooperative cancellation through a token
  (`include/tessera/appfw/service.hpp`).
- `appfw::TaskScope` gives structured cancellation with bounded children and a deadline-bounded
  `close()` (`include/tessera/appfw/task_scope.hpp`).
- Heavy services declare memory at open: `HeavyBudget` and lock-free `HeavyBudgetTracker`
  (`include/tessera/appfw/heavy_budget.hpp`, #1764), a `PressureRegistry` of RAII sinks relieved
  largest-live-first (`include/tessera/appfw/pressure_registry.hpp`), and admission by
  essential/reclaimable/transient classes (`docs/specs/heavy-memory-v1.md` section 4.4, arriving
  with PR #1764).
- Framework caches keep their own pressure path (`rendering::memory::MemoryPressure`,
  [memory-pressure.md](memory-pressure.md)); the two registries are deliberately separate.

## 4. Side-by-side

| Question | GPUI | Tessera `appfw` |
|---|---|---|
| What is the unit of long-lived state? | `Entity<T>` (refcounted) or `Global` | `Service` with an explicit state machine |
| Who orders startup? | The caller inside `on_finish_launching` | `ServiceRunner` (topological, `depends_on`) |
| Is stop ordered? | Drop order and quit callbacks | Reverse start order, one at a time |
| Deadline / cancellation | `Task` drop, 200 ms quit timeout | Per-service deadline, token, `Abandoned` state |
| Application state | None; platform calls shutdown | `AppState` derived from the window aggregate |
| Can unsaved work veto quit? | No | `TerminateOutcome::Deferred` |
| Memory pressure | One mobile callback, no level | Level ladder + ordered sinks + diagnostic |
| Per-service budget | None | `HeavyBudget`/`HeavyBudgetTracker` (#1764) |
| Cross-service admission | None | `ResourceAdmission` |
| Leak detection | Entity refcounts, test-only | `retention_canary` + test determinism |
| Embeddable run loop | `run_embedded` + `ApplicationHandle` | `WindowHost`/`Application` seams |
| Executor budget | Priority + idle lane | Completion queue with a per-tick ms budget |

Two rows deserve emphasis.

**Memory.** GPUI does not need a tracker to answer "who owns this buffer": Rust's type system and
`Arc`/drop answer it, and the framework makes no admission promise. Pressure is best-effort
advice to drop caches. Tessera cannot get that guarantee from the type system across a C++ service
boundary, which is exactly why #1764 exists. This part of `appfw` has no GPUI precedent to copy; it
is ahead, not behind.

**Lifecycle.** GPUI's app state is implicit in platform callbacks and window handles. `appfw`
derives it, dispatches it, and lets a service defer termination. Adopting GPUI's model here would
be a regression in every property ADR-050 names.

## 5. Ideas worth borrowing

These are candidates, not commitments; each needs its own slice and tests.

1. **Release observation for service-owned state.** GPUI's `observe_release` fires before the
   entity is dropped, which is where it can still be inspected. A `HeavyBudgetTracker` sees bytes
   reserved and released, never *which retained object* still holds them. A release/retention hook
   on the owning seam would turn "live bytes did not fall" into "this handle is still held", which
   is the diagnostic the budget refusal currently cannot give. It must stay allocation-free on the
   steady path, so the shape is a registered callback, not a formatted log.
2. **Test-time leak assertion.** `assert_no_new_leaks()` compares refcount snapshots around a test.
   The analogue is a service-scope assertion: after `TaskScope::close()` and the reverse stop, no
   lease, sink registration or budget reservation survives. The registry already has RAII; the
   missing piece is the snapshot/compare helper the tests can call.
3. **Deliberate drop order, written down at the code.** GPUI comments the ordering because dropping
   globals early cancels the wrong things. Tessera documents teardown order in
   [threading-and-memory.md](threading-and-memory.md) section 3; the code-side gate or comment
   that keeps future edits honest is still cheap to add.
4. **Embedded application driving.** `run_embedded` plus `ApplicationHandle::update` is a clean
   answer to "a host owns the loop". Tessera's `WindowHost` covers the window case; if visual or
   golden tests ever need several `Application` instances in one process, this is the precedent to
   study. GPUI's per-App arena isolation is part of why that works.
5. **Activity guard.** `prevent_idle_sleep` with an RAII guard is a small API that capture,
   compute and export paths need ("do not suspend while this runs"). If `appfw` does not expose an
   equivalent, it belongs beside `IdlePolicy`, not inside a service.

## 6. What not to borrow

- **One `&mut App` borrow for everything.** GPUI's `RefCell` discipline catches aliasing at
  runtime, but it serializes every mutation through one context and makes re-entrant updates a
  panic. `appfw` deliberately uses borrowed registries plus stable ids (`ServiceContext`,
  `WindowRegistry`, completion queue) so the UI thread does not need a global borrow guard.
- **Implicit lifecycle.** Startup ends when the callback returns, state is whatever the platform
  last said, and quit is a policy enum. That is adequate for an editor whose services are
  independent; it cannot express the termination vote or the ordered stop `appfw` promises.
- **Best-effort pressure only.** A callback with no level and no ordering cannot answer "which
  cache first", which is the first obligation in
  [memory-pressure.md](memory-pressure.md). Keep the level + ordering + diagnostic contract.

## 7. What this means for the heavy-memory expansion

#1764 lands enforcement (§4) and the pressure protocol (§7) — declared budgets, admission by
essential/reclaimable/transient class, `PressureDetector` escalation with diagnostics, P0–P4
reclaim priorities with hysteresis recovery, and a `ProgressWatchdog` stall/cancellation ladder:
a service declares caps, reserves before allocating, gets a refusal value, and registers a sink
that trims in a defined order. The comparison highlights three things that contract does *not*
cover yet, and that GPUI's model at least names:

- **Retention observability.** Budget accounting is aggregate. The next diagnostic rung is
  per-retainer visibility (§5 item 1).
- **Leak assertions.** Budget tests prove steady-state allocation; they do not prove that a stopped
  service released everything it registered (§5 item 2).
- **Teardown as a tested order.** Reverse stop is tested; the interaction with sinks, leases and
  trackers at the same boundary is the part a leak assertion would pin.

None of these change the #1764 design. They are follow-up slices, and the spec remains the
normative source for every number and rule.

## 8. Verification

Everything attributed to GPUI above was read in the files named in section 2 at commit `393c7b3`.
Claims about Zed's editor-level services are deliberately absent. The comparison of `appfw` cites
headers and ADRs in this repository; where a rule is normative, this note links to the spec or ADR
instead of restating it.

## 9. Suggested next slices

In dependency order; each is a separate slice with its own tests (section 5 is the rationale):

1. **Retention observability for heavy services. — DONE** (gpui-followups slice 1). A registered,
   allocation-free-on-steady-path callback on the owning seam (pool lease return, tracker
   reserve/release) that names the retaining handle/lease and its bytes.
   `HeavyBudgetTracker::set_retention_hook` reports every successful movement (field, amount,
   live-after); `FramePool` stamps each lease with a pool-unique monotonic id
   (`FrameLease::lease_id()`) and reports acquire/return pairing on it. Turns "live bytes did not
   fall" into "this lease is still held". No formatted log line on the hot path; names, ids and
   sizes only.
2. **Service-scope leak assertion helper. — DONE** (gpui-followups slice 2). A snapshot/compare
   test utility (`tests/unit/heavy_leak_support.hpp`) in the spirit of GPUI's
   `assert_no_new_leaks()`: after `TaskScope::close()` and the reverse stop, assert no lease,
   sink registration, watchdog registration or budget reservation survives. Reuses the existing
   RAII counters (`PressureRegistry::sink_count`, tracker `snapshot()`, `pool.outstanding()`,
   `ProgressWatchdog::registration_count()`); proven live by `heavy_leak_tests.cpp` (clean stop
   returns to baseline; held lease / surviving registrations / unreleased reservation each trip
   the named seam).
3. **Teardown-order pinning test. — DONE** (gpui-followups slice 3). One acceptance test
   (`heavy_teardown_tests.cpp`) that walks reserve → relieve → stop and asserts the
   sink/lease/tracker interaction order at the boundary: a probe stage asks the registry from
   inside `process()` (both in-flight charges live, trim never drops them), pool and tracker
   agree between every step, and the tracker drains only with the last lease return at close.
4. **Activity guard beside `IdlePolicy`. — DONE** An RAII `ActivityGuard` ("do not suspend while
   this runs") for capture/compute/export paths, with the refcounted wake reasons visible in
   diagnostics. GPUI's `prevent_idle_sleep` is the shape; the policy itself stays app-layer.
   `app::ActivityRegistry`/`ActivityGuard` (app/activity_guard.hpp, in `tessera_app` beside the
   driver that reads the count - see the header for why not `appfw` and not the pure-arithmetic
   `idle_policy.hpp`) is a bounded thread-safe refcount table: a held guard shortens the driver's
   idle parks to the 10 ms activity poll (`kActivityPollSeconds`, joined in both
   `WindowHost::run()`'s settled/paused/no-damage parks and `WindowDevice::next_wait_seconds()`
   via the pure `idle_wait_with_activity_seconds`) instead of the 250 ms clamp, without
   requesting a frame. `snapshot()` folds live (reason, holders) pairs for diagnostics; the
   borrowed logger/metrics pair gets one bounded line and the `app.activity.active` /
   `app.activity.refused` series. Proven by `app_activity_tests` (refcount/move/refusal/
   post-mortem, park join, snapshot, diagnostics, contention) and `app_window_activity_tests`
   (the group park drops to the poll while held).
5. **Embedded multi-Application driving (only if a consumer appears).** Study GPUI's
   `run_embedded`/`ApplicationHandle` and per-App arena isolation before designing; nothing in
   Tessera needs it today.

Explicitly not scheduled: GPUI's single-context borrow model, implicit lifecycle, and
best-effort pressure signalling (section 6).
