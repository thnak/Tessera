# ADR-105: Router guards, query params and Navigate: a blocker on the controller, a query on the entry, navigate-on-mount as a component

- Status: Implemented
- Date: 2026-12-08
- Area: app-framework
- Issues: #1528, #1529
- Evidence: [navigation_guard.cpp](../src/appfw/navigation_guard.cpp) and [appfw_navigation_guard_tests.cpp](../tests/unit/appfw_navigation_guard_tests.cpp) implement router guards, query and Navigate.
- Related: [navigation spec](../docs/specs/navigation-v1.md) section 4, [router shim spec](../docs/specs/router-shim-v1.md) sections 4.4 to 4.6,
  [ADR-050](ADR-050) (services, termination vote), [ADR-058](ADR-058-react-vite-port-compatibility-tiers.md) (class B shims),
  [ADR-075](ADR-075-fetch-shim-and-query-layer.md), [ADR-040](ADR-040-generated-base-and-developer-class.md)
- History: **Accepted** (issues #1528 and #1529; the owner confirms the open points under "Decision 6")

## Context

A ported react-router admin app uses three things the shim rejected: `useBlocker` (the unsaved-changes
prompt on every form page), `useSearchParams` (filters and paging in the URL) and `<Navigate>` (redirect when a
guard fails). [navigation-v1.md](../docs/specs/navigation-v1.md) section 4 already promises "Unsaved-changes guard asks before
pop/replace/exit", but `NavController` had no guard and the entry carried no query (the matcher parsed
`RouteMatch::query` and the controller dropped it). The pieces needed are small; the decisions are about where
each lives so the TSX surface stays a service call.

## Decision

1. **A blocker is a flag on the controller, not a pipeline.** `NavController::set_blocking(bool)`. While set, a
   request that would change the stack (`push`, `replace`, `pop_to`, `back`) is *held*: the stack is unchanged,
   the call answers `Blocked` (`BackOutcome::Blocked` for back, which `back_consumed` counts as consumed so the
   host does not also exit), and `RouteSnapshot::blocked` publishes at the frame boundary. `proceed()` replays
   the held request past the flag; `reset_block()` drops it. One request is held, the latest. This is the whole
   of `useBlocker`'s `blocker.state`, `proceed()` and `reset()`; the async `GuardPipeline` of section 4 (auth,
   redirects, timeouts) remains a separate, later slice and this flag does not preclude it.
2. **Not guarded:** a duplicate-ignored push (nothing to hold), `reset_to`, `replace_all` (restore and scripted
   resets are programmatic) and `set_query` (it does not leave the screen).
3. **The unload guard is a lifecycle vote, not a new concept.** `NavUnloadGuard` is an `AppLifecycleObserver`
   (ADR-050 section 2) whose `on_terminate_requested` answers `Defer` while the controller is blocking. The
   owner attaches it to the service that owns the controller; `Application::request_termination()` then reports
   `Deferred` and the app asks. The TSX needs nothing beyond `useBlocker`.
4. **The query lives on the `NavEntry`.** `NavEntry::query` is the raw untrusted `ParamMap` the matcher already
   produced (never merged into `params`, section 3). `NavController::set_query(key, value)` edits the active
   entry *in place* (an empty value removes the key), bounded at 32 keys and 2048 bytes per key or value
   (`CapacityExceeded`). The snapshot compares the query, so a query change republishes; the duplicate policy
   compares it, so `/orders?page=1` and `/orders?page=2` are different entries. The restore snapshot does not
   persist the query yet (named below). On web/Wasm the URL sync is the host's job and is not part of this ADR;
   native is in-memory, which is what the entry gives.
5. **TSX surface = service calls over keyed observables, no new IR.** `RouterService` gains `block(bool)`,
   `proceed()`, `reset_block()`, `set_query(key, value)`, a `block_state` string observable and a keyed
   `query(key)` string observable (the shape `param(key)` already has). The shim lowers
   `useBlocker(when)` to a guard effect (`block(when)` with a cleanup `block(false)`, deps `[when]`) plus the
   observable read; `useSearchParams()` to hoisted keyed reads plus `set_query`; and `<Navigate>` to a
   synthesized component (`TesseraNavigatePush`/`TesseraNavigateReplace`) whose mount effect navigates, so a
   conditional around it decides whether it mounts.
6. **Choices the owner should confirm.**
   a. `setSearchParams({ page: next })` *merges*: keys not named are kept, an empty string removes one.
      react-router *replaces* the whole query. Merge is the one-key-per-call form the lowering can express; a
      replacing form needs a `clear` and is left out rather than silently different.
   b. `set_query` replaces in place and does not grow history (react-router pushes by default).
   c. `searchParams.get(k)` is `""` for an absent key, not `null` (the subset has no `null` string).
   d. A held request is dropped when the guard is released (`block(false)`), not replayed.
   e. The blocker's `when` must be a name (state, prop or const), because an effect dependency is a name.

## Consequences

- The three forms port unchanged for the common cases, with a compile-time `TESSERA_SHIM_FORM` for the rest.
- `RouterService` gains pure virtuals; the only implementer in the repo is `NavRouterService`. An app that
  substituted its own implementation must add them.
- `RouteSnapshot` and `NavEntry` grow by a bool and a `ParamMap` (empty vectors, no allocation at rest).

## Alternatives

- **A `<NavigationGuard when>` component** instead of the hook: not react-router, and it needs the same effect;
  it can be added as a library component over `RouterService::block` later.
- **Guard callbacks in C++ only** (the old hint): keeps the TSX unable to express the most common form page.
- **Query as typed route params:** the old hint; it cannot express optional free-form filters.
- **`<Navigate>` as an effect hoisted into the parent:** wrong under a condition, which is the usual use.

## Follow-up

Done in ADR-116: typed query (`useSearchParams<{ page: int }>()`), a multi-key set in one call (one to four keys), `has`, defaults, keyed blockers, expression and function conditions, and the router service as the unload guard. Still open: a replacing set, `getAll`,
the restore snapshot carrying the query, web URL sync, `blocker.location` and functions that read the locations, the async
`GuardPipeline` (auth, redirect, timeout), and a `<NavigationGuard>` library component.
