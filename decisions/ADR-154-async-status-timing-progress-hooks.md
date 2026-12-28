# ADR-154: Loading state, elapsed time and progress are three opt-in hooks over one operation

- Status: Accepted
- Date: 2026-12-28
- Area: app-framework
- Issues: none
- Evidence: owner decision, 2026-12-28 (separate hooks, time spent and time left, previous data kept across a page change). [data_store.hpp](../include/tessera/runtime/data_store.hpp) publishes status, version, epoch and the last write time, and [http_service.hpp](../include/tessera/appfw/http_service.hpp) delivers one buffered result: neither has a fetch start, a duration or byte counts.
- Related: [ADR-030](ADR-030-app-platform-completeness.md), [ADR-067](ADR-067-pending-ui-transitions-suspense-lazy.md), [ADR-108](ADR-108-typed-data-layer-runtime.md), [ADR-115](ADR-115-use-mutation.md); spec [async-status-v1](../docs/specs/async-status-v1.md).

## Context

The owner wants server data to answer separate questions through separate APIs ("is it loading", "how
long does it take", "how far is it"), so that a developer can build processing and progress UX. Today
only the first has an answer (`status`, `isPending`, `isFetching`).

## Decision

1. Three hooks, `useLoadState`, `useElapsed` and `useProgress`, each take the handle of a query, resource
   or mutation and return scalar fields. The existing members do not change.
2. Cost is opt-in: a component that calls none of them emits no timer, report or dirty cell.
3. Progress is only what was measured. An unknown total is stated as unknown, never animated.
4. Times and progress are kept beside `PublishedState`, not inside it.
5. A change of key (page or filter) keeps the previous data until the new key has data, as
   pending-ui-v1 already says; the store-backed adapter is to be changed to match. A scope change does not.

The normative fields and rules are in the spec.

## Consequences

- Transfer progress needs a networking-v1 change and per back end work, so it is the last slice.
- A progress report adds a path from worker threads to the UI thread; it reuses the completion queue
  and is coalesced per tick.
- Three hooks are three more shim rewrites in the analyzer.

## Alternatives

- More members on the handle (`q.elapsedMs`, `q.progress.percent`). Rejected: nowhere to put timer
  options, and nested members need new dependency names in effects.
- One `useOperation` record with everything. Rejected: a reader of `isBusy` would pay for ticks and
  progress.
- Leave it to developer C++. Rejected: every app would rebuild timers, anti-flicker and estimates, and
  TSX has no way to reach byte counts.
