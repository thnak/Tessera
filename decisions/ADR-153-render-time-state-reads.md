# ADR-153: a handler reads the render-time value of state

- Status: Accepted
- Date: 2026-12-22
- Area: compiler
- Issues: none
- Evidence: a generated handler wrote the field directly (`state_n_ = state_n_ + 1`), so `setN(n + 1)` twice added 2 and a handler that reported `onChange(next)` after `setValue(next)` read a value React would not show; the library pickers were reordered to avoid it. The compiled tier rejected the functional updater, the common React answer ([react-core-coverage](../docs/reference/react-core-coverage.md)).
- Related: [ADR-040](ADR-040-generated-base-and-developer-class.md), [ADR-056](ADR-056-update-dependency-masks-and-scheduled-children.md), [ADR-066](ADR-066-react-core-additions-for-v1.md), [ADR-104](ADR-104-timers-and-async-in-effects.md), [ADR-124](ADR-124-promise-style-handler-apis.md); spec [state-updates-v1](../docs/specs/state-updates-v1.md).

## Context

The owner decided that a handler sees the render-time value of state after it calls a setter, as in
React, and that the SDK carries the mechanism so the compiler stays thin. Memory per component
matters: large screens hold hundreds of components.

## Decision

1. The state field stays the rendered value, so no read changes. A setter call in generated code is
   `tessera::ui::set_state(cell, value, dirty_, bit)`; the pending value goes to a per-thread
   `StateBatch` that commits it, with its dirty bit, when the outermost batch ends.
2. Event dispatch opens the batch, so all handlers of one event share it; a generated handler with
   more than one statement opens a nested one for callers that are not a dispatch.
3. A functional updater and a reducer case read `pending_state(cell)`. The IR `set` action names
   the updater's parameter.
4. Developer C++ is not a render closure: `set_count(v)` assigns at once and `count()` returns it.
5. Refs, observables, environment and animated values stay live.
6. Async bodies, timers and view-transition updates copy the cells and props they read, with the gaps
   listed in the spec.
7. `useInterval` and `useTimeout` run the callback of the latest render without restarting the timer
   (owner, 2026-12-22). The rewrite marks its `startTimer` action `latest`; the generated callback
   reads the fields, so it costs no copy, and the effect depends on the delay alone. A plain
   `setInterval` or `setTimeout` in `useEffect` keeps decision 6.

## Alternatives

- A `StateCell<T>` holding both values in the component. Rejected: it doubles every cell for a value
  that exists only inside a handler, and every read site changes.
- Copying the read cells into locals at the top of each handler. Rejected: it needs analysis in the
  compiler, copies strings and lists on each event, and does not cover several handlers of one event.
- Keeping the timer hooks a closure of the render that armed them, or listing what they read as
  dependencies. Rejected: the first makes `useInterval(() => setN(n + 1), 1000)` stop at 1, the second
  restarts the period on every render; React's own hooks of these names avoid both with a ref.
- Committing per handler instead of per event. Rejected: a bubbling handler would read state its
  own render never showed.

## Consequences

- Code that relied on reading a value it had just set changes meaning; so does an interval that reads
  a cell its effect does not list as a dependency.
- A write in a handler costs a lookup in a short list and a move at commit.
- A component destroyed inside a batch must drop its writes; `detach_scheduler` does it.

## Revisit when

A profile shows the pending list as a cost in a handler that sets many cells, or the effect cleanup
gap (spec G1) breaks a real port.
