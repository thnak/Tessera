# ADR-124: Promise-style handler APIs in TSX and the lifetime Tessera manages for them

- Status: Accepted
- Date: 2026-12-09
- Area: compiler
- Issues: #1567, #1571
- Evidence: Accepted with owner decisions recorded; slices 0-6 landed in the analyzer/IR/lowering/codegen and [async design](../docs/design/async.md) covers the lifetime model, with `fetch`, joins, suspension, the stale-key drop and handler parameters landed; the sample page is open.
- Related: [ADR-075](ADR-075-fetch-shim-and-query-layer.md) (the `fetch` shim; the `.then`/`.catch` chain is the V1 surface),
  [ADR-104](ADR-104-timers-and-async-in-effects.md) (`useAsyncEffect`, `AsyncEffectHost`), [ADR-111](ADR-111-handler-language-gaps.md)
  (handler language gaps), [ADR-115](ADR-115-use-mutation.md) (`useMutation`), [ADR-021](ADR-021-async-runtime.md) (async runtime),
  [ADR-108](ADR-108-typed-data-layer-runtime.md) (data layer, epochs), [ADR-050](ADR-050/README.md) (`TaskScope`, services),
  [ADR-025](ADR-025-error-boundaries.md) (error boundaries), [ADR-080](ADR-080-conditional-instance-keeps-state.md),
  [ADR-087](ADR-087-dormant-subtrees-and-windowing.md) (parked and dormant), [ADR-121](ADR-121-lazy-is-lazy-init.md),
  ADR-122 (genui sandbox, PR #1567, not yet on main), [async design](../docs/design/async.md),
  [async-data-v1](../docs/specs/async-data-v1.md), [resource-lifecycle-v1](../docs/specs/resource-lifecycle-v1.md),
  [jsx-subset-v1-jsx](../docs/specs/jsx-subset-v1-jsx.md) section 12.2
- History: **Proposed** (2026-12-09). Owner decision behind it: these JS APIs are accepted only through an ADR that states the behavior Tessera manages; nothing is left implicit.

## Context

The TSX subset rejects `async`, `await`, promises and `.then` chains with `TESSERA_JSX_SUBSET_ASYNC`, except `useAsyncEffect`
(ADR-104). The rejection is not a missing parser feature. A promise in JavaScript is a heap object whose continuation is kept
alive by whoever holds the promise, runs whenever the microtask queue turns, and swallows or rethrows errors depending on a
`catch` somebody may have forgotten. Compiled to C++ the same program must decide: who **owns** the continuation, how long it
**lives** relative to the component (mounted, parked, dormant, unmounted), **when** it runs relative to the handler that
started it, what an **error** is, what **bounds** apply, and what the **type** of every step is. Those decisions are the
ownership and lifetime model of the framework, so the owner wants them written down before any of these APIs compile.

What exists and is reused, not redesigned:

- `runtime::Task<T>` coroutines with a cancel token checked before every resume (ADR-021, ADR-050 section 5); `TaskScope`
  bounded, no detached work; completions post to a bounded main-thread queue drained at tick boundaries.
- `AsyncEffectHost` (ADR-104): one slot per effect, a fresh token linked to the root scope, the previous run cancelled on
  `begin`, `report_failure` counting an uncaught error. One root-level scope with a token per slot is the accepted deviation from one
  scope per component.
- The data store's **epoch** (async-data-v1 section 8.1): a key, parameter or cancellation change bumps it and a late response is
  discarded. `HttpService` (ADR-075) and async manifest methods that take the run's `TaskContext` first (ADR-104 slice 2).
- `try/catch/finally` and `await sleep` / `await svc.m()` in `useAsyncEffect` only (jsx-subset-v1-jsx section 12.2).

## Decision

### 1. One lifetime model for every promise-style form

Every form in the table of decision 2 lowers to the **same object**: a *handler task*, a `runtime::Task<void>` coroutine whose
segments are the steps of the chain (the same split-at-await lowering as ADR-104). Its rules, which the rest of this ADR only
refines:

1. **Owner.** The component's *async slot* for that call site: one slot per source-level chain or async handler, a fixed array in the
   generated component (like an effect slot, no allocation per call). The slot is created through `AsyncEffectHost` and spawns the task
   in the lent `TaskScope`. There is never a free-standing task and never a `detached` call.
2. **Token.** The slot owns a cancel source linked to the scope's. Starting a chain on a slot that is already running **cancels the previous run
   first** (latest wins; a dedupe or queue policy is not offered in V1, see Open question 2). Unmount, a keyed-instance replacement and
   disposal of the owning surface cancel the slot. The task checks its token before every resume, so a cancelled task never reaches its
   next setter and there is no `cancelled` flag to forget.
3. **No cycles.** The task holds a *weak* reference to its component: a raw pointer plus the slot's generation, checked before every
   resume. The component owns the slot, the slot owns the task, the task never owns the component. No `shared_ptr` appears in
   generated code for continuations; captured values are copies (immutable snapshots, ADR-021 decision 4) taken when the step starts.
4. **No throw across threads.** A worker or I/O completion carries a `std::expected<T, AsyncError>`; the continuation reads the value. An
   exception from a developer `bind::` method is caught at the boundary of the service call and becomes the error value. Nothing is thrown through the frame loop or
   across an FFI/thread boundary (CLAUDE.md constraint).
5. **Thread and time.** Continuations run on the UI thread, **at a frame boundary** (the completion-queue drain at a tick), never
   inside the handler or effect that started the chain, even when the awaited value is already available (the first step is posted,
   as in ADR-104). A handler therefore finishes completely before any of its continuations observe state.
6. **State writes.** A setter, store action or dispatch in a continuation writes through the same path as in a handler, and a segment ends with
   `apply_state(); schedule_update();`: several writes in one segment cause **one** update. Two continuations that complete in the same
   tick cause one frame, not two.
7. **Epoch.** A chain that reads a key or a parameter (a service call whose arguments depend on state, a `fetch` URL) records the data store epoch
   of its resource when it starts; a response whose epoch is stale is dropped before its next step, the same rule as `useResource`
   (async-data-v1 section 8.1). For a chain with no resource (a bare `fetch`) the slot generation is the epoch: only the latest run of the slot delivers.

### 2. The surface

| Construct | Allowed in V1 | Compiles to | Owner of lifetime | Cancelled by | Diagnostic when misused |
|---|---|---|---|---|---|
| `svc.m(a).then(r => ...)` on an async manifest method | Yes | segment of a handler task; `co_await` of the call, continuation is the next segment | the call site's async slot | unmount, replaced run, parked-while-pending policy (decision 4) | `TESSERA_REACT_SERVICE_ASYNC` if a sync method is chained; `TESSERA_JSX_ASYNC_UNHANDLED` if no error route |
| `fetch(url, init).then(r => r.json<T>()).then(setter)` | Yes (ADR-075) | `HttpService::send` with the run's token, then a decoder for `T`, then the setter segment | the call site's async slot | unmount, replaced run, `signal` (it maps to the slot token) | `TESSERA_JSX_ASYNC_TYPE` (no inferable `T`); `TESSERA_JSX_ASYNC_UNHANDLED`; `TESSERA_JSX_ASYNC_UNCONSUMED` |
| `.catch(e => ...)` | Yes, last-but-`finally` position, once | the error route of the task: runs when any earlier step yields an error value | same slot | same | `TESSERA_JSX_ASYNC_CHAIN` (second `.catch`, or a `.then` after it that rejects) |
| `.finally(() => ...)` | Yes, last, once, after success, error or cancel-free end | the finalizer segment: runs after the success or error route, **not** when the run is cancelled (as ADR-104) | same slot | not run on cancel; unmount cancels | `TESSERA_JSX_ASYNC_CHAIN` (not last); an `await`/chain inside it is `TESSERA_JSX_SUBSET_ASYNC` |
| `try { await ... } catch (e) { ... } finally { ... }` in a handler | Yes (extends ADR-104 slice 2 from effects to handlers) | the `try` action; `co_await` in the try body only | the handler's async slot | as above | `TESSERA_JSX_SUBSET_STATEMENT` for `try` with no `await`/chain inside (pointless, and the only error is a rethrow); `await` in catch/finally is `TESSERA_JSX_SUBSET_ASYNC` |
| `await svc.m()`, `await fetch(...).then(...)` in an `async` handler | Yes | handler is a member coroutine split at awaits | the handler's async slot | as above | `TESSERA_JSX_SUBSET_ASYNC` for any other awaited operand |
| `async` handler function / arrow (`onClick={async () => { ... }}`, `const save = async () => ...`) | Yes, a handler declared in the component | the handler **is** the handler task; the click handler spawns it and returns at once | the handler's async slot | as above | `TESSERA_JSX_SUBSET_ASYNC` for `async` on a render-time function, a `useMemo` body or a prop callback that is not a handler |
| `await` in `useAsyncEffect` | Yes (done for `sleep` and service calls; this ADR adds `fetch` chains, `Task<T>` and `Promise.all`) | the effect's coroutine (ADR-104) | the effect slot | dependency change, unmount | as ADR-104 |
| `Promise.all([a(), b()])`, `race`, `allSettled` | Yes, over an **array literal** of 2 to 8 service/fetch calls (decision 6) | `when_all` / `when_any` over child tasks of the slot | the same slot; children share its token | all children cancelled with the slot; `race` cancels the losers when the winner resolves | `TESSERA_JSX_ASYNC_JOIN` (non-literal list, over 8, a non-call member) |
| Optional chaining and nullish on results (`r?.items?.[0] ?? d`) | Yes, on typed values | the existing null-safe expression kinds on `T \| null` | n/a (pure) | n/a | none new; a non-nullable operand with `?.` is a warning `TESSERA_JSX_ASYNC_TYPE` |
| `new Promise`, thenables, `Promise.resolve/reject`, `.then` on a non-service value | No | rejected | n/a | n/a | `TESSERA_JSX_SUBSET_ASYNC` |
| `setTimeout` in a handler or continuation | No (effects only, ADR-104 decision 1) | rejected | n/a | n/a | `TESSERA_JSX_SUBSET_ASYNC`, help names `await sleep(ms)` in a `useAsyncEffect` |
| Top-level `await`, `for await`, `async function*` | No | rejected | n/a | n/a | `TESSERA_JSX_SUBSET_ASYNC` |

A chain may start in an event handler, a `useAsyncEffect`, an `onError`/`onSuccess` of `useMutation` (ADR-115) and, through the
sandbox, in generated code (decision 10). It may not start in render, `useMemo`, a style value or a layout callback:
`TESSERA_REACT_SERVICE_CALL_IN_RENDER` (existing).

### 3. Step typing

1. **The type of each step is known or the compiler errors.** `svc.m()` has the manifest's declared result type; `r.json<T>()` has `T`
   (ADR-075 rules: written, or inferred from the setter, state or query it flows into, never guessed); `.then(f)` has the return type of `f`
   when `f` is a handler-subset arrow whose type the analyzer derives (a record, scalar, list, `T | null`); a step with no derivable
   type is `TESSERA_JSX_ASYNC_TYPE` with a help line showing the annotation to write. Unions other than `T | null` and string literals
   stay rejected (ADR-075 question 1).
2. `Promise.all` yields a fixed-arity tuple of the child types, destructured in the continuation (`const [a, b] = await Promise.all([...])`
   or `.then(([a, b]) => ...)`); `allSettled` yields `{ ok: bool, value: T | null, error: string | null }` per child (a record,
   not a variant, per ADR-075); `race` requires the children to have one type.
3. A `Response` step exposes `ok`, `status`, `url`, `headers.get`, `json<T>()`, `text()` only. A 4xx/5xx is a response with `ok: false`, not an error, as in the browser (ADR-075).

### 4. Lifetime against the component's states

| Component state | What happens to a pending chain | What happens to a continuation that becomes ready |
|---|---|---|
| Mounted, visible | runs | runs at the next frame boundary |
| Conditional branch hidden with state kept (ADR-080) | **keeps running**: the instance and its state are alive, and the chain was started by that state | runs; the write marks the hidden branch dirty only, no layout cost until shown |
| Dormant subtree (ADR-087 `content-visibility`) | keeps running | runs; state write marks the dormant root only (ADR-087 already accepts state writes while dormant) |
| Parked row or window-evicted item (ADR-087 windowing, item state store) | cancelled **if it is not safe to hold** (default: cancel at park, since the in-flight call is the row's own); a chain declared `keepAlive` is not available in V1 | none: parked rows run no continuations; if a result arrived before the park it was applied |
| Parked surface or backgrounded app (`Suspended`) | the `TimerQueue` and the completion drain are paused like timers (ADR-104 decision 1.5); network I/O already in flight may complete into the bounded queue | **queued, bounded**: at most 32 completions per slot-owner are kept (oldest dropped with a counter), delivered in order at wake, stale ones filtered by epoch |
| Unmounted or disposed | cancelled; the slot dies with the instance | never runs; a late completion finds a dead generation and is discarded |

On wake the queued completions drain across several turns under the per-tick budget (decision 6), so a screen that was away for a long
time does not stall a frame. A cancelled-by-park chain does not restart on wake: the author's `useAsyncEffect`/`useResource` dependencies
re-run what is needed (a parked row re-fetches through its resource, which is the supported pattern for per-row data). Whether park should
cancel or hold is Open question 3.

### 5. Errors

1. A step yields `std::expected<T, AsyncError>` where `AsyncError` is a small typed value: `kind` (`Network`, `Http` never here, `Decode`,
   `Service`, `Timeout`, `Budget`), `message` (bounded to 256 bytes). `catch (e)` / `.catch(e => ...)` binds `e` as the error text (`e` and
   `e.message`, as in ADR-104); `e.kind` is a string literal union and is available for branching.
2. **A rejected chain needs an error route, checked at compile time.** A chain or async handler that contains a step that can fail (a `fetch`, a
   `.json<T>()`, an async manifest method) and has no `.catch`, no enclosing `try/catch` and no `onError` is **`TESSERA_JSX_ASYNC_UNHANDLED`** (error),
   whose help prints the one-line fix. There is no run-time "unhandled rejection". The existing uncaught path of ADR-104
   (`AsyncEffectHost::report_failure`) remains for a failure that happens *inside* an error route or for a `try` with only `finally`; it is a
   counted diagnostic with the last text kept, never an exception. Open question 1: whether a surrounding error boundary (ADR-025) may
   satisfy the rule instead of a local route.
3. Errors inside `.catch` are not re-routed: a failing `.catch` body step ends the run and goes to `report_failure`. `.finally` runs after the
   success route or the error route (not after cancel).
4. Cancellation is not an error: no clause runs, no counter beyond the slot's cancel count.

### 6. Bounds

| Limit | Value | When exceeded |
|---|---|---|
| Steps in one chain or async handler | 8 (`.then`/`await` segments) | `TESSERA_JSX_ASYNC_DEPTH` at compile time |
| Children of one `Promise.*` | 8 | `TESSERA_JSX_ASYNC_JOIN` |
| In flight per slot | 1 (a new run cancels the previous for an idempotent method; a second start of a non-idempotent one is ignored, decision 12); `Promise.*` children count as one | n/a |
| Live handler tasks per component instance | 8 slots | `TESSERA_JSX_ASYNC_DEPTH` (too many async call sites in one component) |
| Live handler tasks per root `TaskScope` | the scope capacity (ADR-104: a full scope refuses the spawn) | the run is refused, counted, and routed to the error route as `kind: Budget` |
| Completions delivered per tick | the completion budget of ADR-021 decision 5 | the rest wait for the next tick, FIFO |
| Queued completions of a parked owner | 32 | oldest dropped, counted |
| Calls per sandbox | the genui sandbox call budget (ADR-122), the same counter | refused as `kind: Budget` |

The limits are constants in `include/tessera/appfw/`, raised only by an ADR amendment; a ported component beyond them is a hint to move logic into a
`bind::` method.

### 7. Ordering and re-entrancy

- A chain started in a handler: the handler body runs to completion; the first segment is posted and runs at the next drain. A second call of the
  same handler before that drain cancels the first (latest wins) and the first never runs.
- A continuation that triggers another handler or starts another chain (`dispatch`, a setter that re-runs an effect) does so through the same posting rules: the new chain's first
  segment runs at a later drain, never nested in the current segment. This forbids unbounded recursion inside a tick; a mutual loop is limited by the one-run-per-slot rule and, in the end, by the
  completion budget.
- Within a tick, continuations of different slots run in completion order (FIFO of the queue); the same tick's state writes batch into one update (decision 1.6).
- Deterministic tests use the manual executor and `ManualClock` (ADR-021 decision 9), so the order is the test's, not the network's.

### 8. Diagnostics

| Code | Severity | Meaning |
|---|---|---|
| `TESSERA_JSX_SUBSET_ASYNC` (existing) | error | `async`/`await`/promise form outside the table; its help line now names the supported spelling of the nearest allowed form |
| `TESSERA_REACT_SERVICE_ASYNC` (existing) | error | an async manifest method called without `await` or a chain, or a sync method awaited |
| `TESSERA_REACT_SERVICE_CALL_IN_RENDER` (existing) | error | a service call or chain in render |
| `TESSERA_JSX_ASYNC_UNHANDLED` | error | a failing step with no error route (decision 5.2) |
| `TESSERA_JSX_ASYNC_UNCONSUMED` | error | a network call or async service call whose result is neither awaited, chained, nor passed to `Promise.*` (`fetch(url);` as a statement, or `const p = fetch(url)` never used); fire-and-forget is the detached task the runtime forbids |
| `TESSERA_JSX_ASYNC_CHAIN` | error | a malformed chain (second `.catch`, `.finally` not last, `.then` after `.catch` that rejects, a callback that is not a handler-subset arrow or declared handler) |
| `TESSERA_JSX_ASYNC_TYPE` | error / warning | a step with no derivable type; `?.` on a non-nullable (warning) |
| `TESSERA_JSX_ASYNC_DEPTH` | error | more than the step or slot limit |
| `TESSERA_JSX_ASYNC_JOIN` | error | a `Promise.*` outside the allowed shape |

A code is never reused for a different meaning (jsx-subset-v1-jsx section 13.1). Existing codes are kept where the cause is the same (the construct is outside the subset, the service is
sync/async mismatched). New codes are added only where the check is new. The run-time counters (`failed`, `cancelled`, `budget_refused`,
`parked_dropped`) are diagnostics counters (ADR-022), not exceptions.

### 9. What stays rejected, and why

- **`new Promise`, thenables, `Promise.resolve/reject` and `.then` on a non-service value.** They create a promise with no owner: nothing says who
  resolves it, who cancels it, or when its continuation runs. A native service returns a `Task<T>`; an author who needs a custom async source writes a `bind::` method.
- **Unbounded generators and async iterators** (`function*`, `async function*`, `for await`). A generator is a suspended frame with no owner and
  no budget; streams use `useObservable` (ADR-050) whose subscription the framework owns and bounds.
- **`setTimeout` outside a `useEffect`** (and in continuations). A timer is a wake source owned by its effect (ADR-104); a continuation that starts one has no effect to end it. `await sleep(ms)` inside an async effect is the sanctioned delay.
- **Top-level `await`.** There is no module-load phase with a scope to own it; startup data is `useResource` or a service the root provides.
- **`await` in a catch or finally body, `await` inside a nested non-handler arrow, `await` in loops over unbounded lists.** A C++ handler cannot `co_await`; the bound by list length is
  not static. `for (const x of list) await ...` is rejected in V1 (Open question 4).
- **Detached work of any kind** (`void fetch(...)`, an un-awaited async call): `TESSERA_JSX_ASYNC_UNCONSUMED`.

### 10. The genui sandbox uses the same rules

ADR-122 section 5 gives generated TSX services through the broker, and says the sandbox forbids `import()` and `fetch`. The service-result path of
spike #1570 is the same machinery with a tighter policy:

- Only **granted manifest services** are awaitable; `fetch` is not available in generated code at all (`TESSERA_JSX_SUBSET_ASYNC` with the
  sandbox's help), so the chain forms in the table apply to service calls only.
- The call budget of ADR-122 is the *same counter* as decision 6's per-scope limit: a refused call is `kind: Budget` to the error route, and the broker's rate limit
  and confirmation prompt happen before the task starts.
- The sandbox instance is the owner: *evicted* and *disposed* states (ADR-122 lifecycle) cancel every slot, *suspended* queues bounded completions as in decision 4,
  and a sandbox's tasks are children of the sandbox's own `TaskScope`, so disposing a message cancels everything it started without a leak.
- The error text given to `catch (e)` is the broker's typed error with the redaction rules of ADR-022; a developer's exception text does not reach model-written code.
- The static check is the same compile step, so a model-written chain with no error route is rejected before it runs, with the diagnostic fed back to the model like any other.

### 11. Spec migration (checklist; do not edit normative specs until the slice lands)

No normative line becomes false by accepting this ADR; they become **incomplete**. Each edit lands with its slice.

- [x] `docs/specs/jsx-subset-v1-jsx.md` line 214 (the `async`/`await`/`yield`/generators/promises row): list the allowed forms and link this ADR; keep `yield`, generators and `new Promise` rejected.
- [x] same file, section 12.2: add handlers (`async` handler functions, handler `try/catch`), chains, `Promise.all/race/allSettled`; remove "`async` and `await` are rejected everywhere else"; replace the "Not yet" list with this ADR's slices. (done 2026-12-10 for handlers, `try/catch`, service chains and `Promise.*` in section 12.3; `fetch` done 2026-12-31)
- [x] same file, section 13: add the new `TESSERA_JSX_ASYNC_*` codes.
- [x] `docs/specs/ir-v1.md` sections 2 and 2.1: additive `chain` and `join` actions, `async` on a handler, `AsyncError` type; irVersion stays 1. (done 2026-12-10: the handler `async` and await `idempotent` flags; a `chain` is the existing `try`/`await` actions, `join` landed with slice 6; there is no `AsyncError` IR type, the error value is the catch variable text)
- [x] `decisions/ADR-075-fetch-shim-and-query-layer.md`: the line "Not accepted ... `await`/`async`" and the alternatives entry "Accept await/async" point to this ADR.
- [x] `decisions/ADR-104-timers-and-async-in-effects.md` Follow-up (1): `await` of `Task<T>` and `onError` are decided here.
- [x] `decisions/ADR-111-handler-language-gaps.md`: add a one-line pointer in Context (async statements in handlers).
- [x] `docs/design/async.md` and `docs/specs/async-data-v1.md`: a short section on handler tasks, the slot, the epoch rule, and the parked policy; `resource-lifecycle-v1.md` states the parked-row cancel rule. (done 2026-12-10 for `docs/design/async.md`; `async-data-v1.md` section 8.2 and `resource-lifecycle-v1.md` section 7 done 2026-12-10)
- [x] `docs/specs/jsx-intrinsics-v1/react-compat.md` and the ADR-058 server-data row: `fetch` chains and `await` rows. (done 2026-12-10 for handlers and service chains, 2026-12-31 for `fetch`)
- [x] `docs/specs/services-manifest-v1.md`: result type and error kinds an async method may produce.
- [x] `docs/specs/services-manifest-v1.md` section 2: the `"idempotent"` flag (default false) and its effect on a chain (decision 12); ADR-050 manifest text points to it.
- [x] the subset spec sentence "`<T>` required for a number literal" (`useState`): correct it to the lowering, integer spelling is `int`, decimal spelling is `float` (find it with a search for "number literal" in `docs/specs/jsx-subset-v1*.md`).
- [x] genui: ADR-122 section 5 and the sandbox spec reference decision 10.

### 12. Idempotency in the service manifest (owner decision 6)

Cancelling a pending request on replace is safe for a read and unsafe for a write whose effect the server may still apply. The services manifest
(ADR-050, `services-manifest-v1.md` section 2) gains an additive per-method flag `"idempotent": true`; the **default is non-idempotent**.

- **Idempotent method** (reads, typically): latest wins as in decision 1.2: a second start cancels the first run.
- **Non-idempotent method:** a second start while one is in flight on the same slot is **ignored** (the second click does nothing, counted as `ignored_while_running`),
  the call is **not** cancelled by replacement, and its late result is delivered **once**. Unmount, disposal and park still cancel the slot (decision 4); only replacement does not.
- **Stale-response dropping still applies to the UI write:** the result of a run whose slot generation or resource epoch is stale does not reach the setter, even though the call itself completed.
- The analyzer knows the flag from the manifest, so a chain's policy is static; a method with the flag missing is treated as non-idempotent. `useMutation` (ADR-115) keeps its own dedupe and is unchanged.
- Per-handler opt-ins ("ignore while running" for an idempotent method, a bounded queue) are a planned additive extension (decision 2 of the owner decisions), not V1.

### 13. The unconsumed-call rule moves into the analyzer (owner decision 7)

`TESSERA_JSX_ASYNC_UNCONSUMED` (a network or async service call whose result is neither awaited, chained nor passed to `Promise.*`) is implemented in the
analyzer as an **early slice** of #1571, with the corpus goldens updated there; it does not wait for the codegen slices. Until it lands the genui sandbox
keeps its own check.

### Numeric literal state (spec correction, no new behavior)

The sentence in the subset spec that `useState<T>` needs `<T>` "for a number literal" does not match the lowering: an integer spelling (`0`) lowers to `int`, a decimal
one (`0.5`) to `float`. The spec sentence is corrected to the lowering (listed in the checklist below); this ADR changes no lowering.

## Implementation slices (issue #1571)

Status: slice 0 (`TESSERA_JSX_ASYNC_UNCONSUMED` in the rules pass, the genui scan removed in its favor), slice 1b (the manifest
`idempotent` flag is parsed, default false; the analyzer policy per kind lands with the chain forms) and the numeric-literal spec
sentence are done. Slices 1 to 3 landed for service-method chains and async handlers (2026-12-10): the analyzer rules
(`TESSERA_JSX_ASYNC_UNHANDLED`, `_CHAIN`, `_DEPTH`, `_TYPE`), lowering of a chain to a top-level `try` over `await` steps
(the IR needs no separate `chain` node: it is the `await`/`try` actions of ADR-104 plus the additive handler `async` flag
and the await `idempotent` flag, `irVersion` stays 1), the validator rules, and the handler task in the generated component
(slot, latest wins or ignore-while-running by the manifest flag, cancel on unmount, `Budget` refusal), tested by
`codegen_async_chain_tsx_runtime`. Slice 6 landed `Promise.all/race/allSettled` over literal arrays (the `join` action, `TESSERA_JSX_ASYNC_JOIN`, array destructuring for the tuple; see the note on slice 6 below). Slice 4 (`fetch` chains,
query-v1.md section 5) and the chain part of slice 5 (service and `fetch` chains in `useAsyncEffect`) landed on
2026-12-23. Design-time semantics (slice 2) and the sandbox run path (slice 7) landed as one `eval::TaskRunner`
shared by the preview session and GenUi ([async design](../docs/design/async.md)); parked rows cancel because
parking unmounts the row's instances. On 2026-12-31: `await fetch(url).then(r => r.json<T>())`, `fetch` members of
`Promise.*`, the bounded wait list of a suspended app, the resource-key drop of decision 1.7 and async handlers with
parameters. Open: the gallery or sample page of slice 8.

How three rules are built, where the text above leaves a choice:

- **Epoch (decision 1.7).** The store's epoch counter also moves when a fetch starts, finishes or is pushed, so
  comparing it would drop a handler's own reply. The run compares the **value of the resource key** it read
  ([async-data-v1](../docs/specs/async-data-v1.md) section 8.2). A chain reads a resource when a value of its key
  is given to one of its calls.
- **Suspended queue (decision 4).** The 32 are counted per `AsyncEffectHost`, the owner that is parked. A slot waits
  for one step at a time, so one component instance (8 slots) can never reach the bound alone. The run that is
  dropped ends without a clause and frees its slot.
- **`await fetch`.** Only with its body read; there is no `Response` value, so `await fetch(url)` alone is
  `TESSERA_JSX_FETCH_FORM`.

0. **Early slice, analyzer only (decision 13).** `TESSERA_JSX_ASYNC_UNCONSUMED`: an unconsumed network or async service call is an error; corpus goldens and `corpus_measure` updated in this slice. The genui sandbox keeps its own check until it lands.
1. **Analyzer.** Parse and classify the forms; step typing; limits; diagnostics. Tests: `analyzer_async_chain` (one accepted and one rejected fixture per table row), corpus
   fixtures for the rejected forms, `corpus_measure` regenerated with `--write` after checking the accepted-file diff.
1b. **Manifest `idempotent` flag (decision 12).** `services-manifest-v1` schema, typings and analyzer read; default non-idempotent. Tests: `services_manifest` (flag parsed, default false), analyzer fixture for the policy of each kind.
2. **IR.** Additive `chain`/`join` actions, handler `async` flag, validator rules (error route present, depth, no await in catch/finally), design-time evaluator semantics (a synchronous
   fake service). Tests: `ir_validate_async` extensions, `ir_handler_async` JSON round-trip.
3. **Codegen and runtime.** Handler coroutine, per-site slot, generation check, `AsyncError`, epoch drop, completion batching to one update, parked queue bound. Tests,
   each compiling the generated C++ and running it under `TestApp`: `codegen_async_chain_tsx_runtime` (value through setters, `.catch`, `.finally`, `try/catch` in a handler), replaced run (latest wins for an idempotent method; second start ignored and late result delivered once for a non-idempotent one, stale UI write still dropped), unmount cancels, hidden-kept branch continues, parked row cancels, backgrounded app queues
   and drains in order, budget refusal as `Budget`, one update for two writes, no `shared_ptr` in generated code (grep gate in the test).
4. **`fetch` and `json<T>()`** on this path (ADR-075, issue #1525); the unconsumed-call check is slice 0.
5. **`useAsyncEffect` completion:** `await` of `Task<T>`, `fetch` chains, `onError`, reporting a failure inside an error route (ADR-104 follow-ups; an error boundary is not an error route).
6. **`Promise.all/race/allSettled`** over literal arrays. Done: the `join` action (children are the awaited calls, one step), `TESSERA_JSX_ASYNC_JOIN`, `const [a, b] = await ...` and `.then(([a, b]) => ...)`, lowering to `when_all` / `when_any_value` under the run's token (`race` cancels the losers through a linked token), tests `lowering_async_join`, `ir_validate_async` joins, `codegen_async_join_tsx_runtime`. Deviation, stated plainly: an `allSettled` member reads `a.value` as a default `T` and `a.error` as an empty string where they do not apply (decision 3.2 names them `T | null` and `string | null`); `a.ok` is the discriminator, until the surface has a null test on a local. `fetch` members stay for slice 4.
7. **genui:** the same checks in the sandbox compile step and the shared call counter (after PR #1570).
8. **Docs migration** from the checklist above, with the gallery or sample using a chain over the fake `HttpService`.

## Consequences

- A ported component keeps its `.then/.catch/.finally`, `await` and `async` handler spellings, and the stale-response and leaked-continuation bugs of the React originals are structurally absent (latest wins, unmount cancels, no flag to forget).
- The compiler becomes stricter than JavaScript: a chain with no error route fails to compile, a bare `fetch(url);` is an error. Ported code needs a `.catch`, which is also what the React lint rules ask for.
- Each async call site costs one slot (a token source and a generation) in the component and one coroutine frame per run; there is nothing per frame while idle. Generated code size grows by one coroutine per site; measure it with the memory and wasm budgets.
- Handlers that start work after the handler returns are visible in tests only through the manual executor; tests of such handlers must pump the loop, which is the existing convention.
- Latest-wins is the V1 default for idempotent methods and a second start of a non-idempotent one is ignored; a button that must queue requests needs a `bind::` method (or `useMutation`, ADR-115, which has its own dedupe) until the planned opt-ins exist.

## Alternatives rejected

- **Keep rejecting every promise form (status quo).** Forces a `bind::` body for the most common handler shape, against the under-10-percent native handler goal of ADR-111.
- **A JS promise runtime.** Rejected by ADR-024: no JS runtime; production has none.
- **Continuations owned by `shared_ptr` promises.** Reintroduces cycles (component, promise, continuation capturing the component) and hidden lifetime; the slot plus generation is the weak, bounded equivalent.
- **Run an unhandled rejection at run time (log and continue).** The owner wants it at compile time; a run-time-only rejection is invisible in a native app with no console.
- **Queue instead of cancel (a run per click).** Unbounded in-flight work and an ordering policy the author did not write; latest-wins matches the data store and `useResource`.
- **Run continuations inline when the value is ready.** Re-entrancy: a handler could observe its own continuation's writes mid-body.
- **`keepAlive` chains across a park in V1.** The cost model of parked rows (ADR-087) is that they do no work; a chain that wakes a parked row defeats it.

## Owner decisions (Decided 2026-12-09)

1. **Error route.** An error boundary (ADR-025) is **not** an error route. Each chain needs its own: `.catch`, `try/catch` or `onError` (decision 5.2).
2. **Concurrency.** Latest-wins is the V1 default (decision 1.2, refined by decision 12 for non-idempotent methods). Per-handler opt-ins ("ignore while running", a bounded queue) are a **planned additive extension**, not V1.
3. **Parked rows** cancel their pending chain (decision 4).
4. **Loops with `await`** (`for (const x of list) await ...`, `for await`) stay rejected in V1; revisit with a compile-time cap on list length later.
5. **Bounds accepted** as written in decision 6: 8 chain steps, 8 `Promise.*` children, 8 slots per component, 32 queued completions.
6. **Non-idempotent methods are exempt from cancel-on-replace** (decision 12).
7. **`TESSERA_JSX_ASYNC_UNCONSUMED` moves into the analyzer** as an early slice of #1571 (decision 13).
