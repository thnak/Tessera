# State updates v1

Normative. When a component's state changes and what each reader sees. The decision and its
alternatives are in [ADR-153](../../decisions/ADR-153-render-time-state-reads.md); the SDK type is
[`state_batch.hpp`](../../include/tessera/ui/scene/state_batch.hpp).

## 1. The rule

A state cell has a **rendered** value, the one the last update pass drew, and may have a **pending**
value, the latest one a setter gave it. As in React:

- U1. A handler reads the rendered value, also after it called the setter. `setN(n + 1)` twice adds 1.
- U2. A functional updater `setN((v) => next)` receives the pending value (the rendered one when
  nothing is pending). `setN((v) => v + 1)` twice adds 2. Every other name in the updater, `n`
  included, is a rendered value.
- U3. A second set of a cell replaces its pending value; nothing is merged. `setP({ ...p, x: 1 })`
  then `setP({ ...p, y: 2 })` loses the `x`; write `setP((q) => ({ ...q, y: 2 }))`.
- U4. A `useReducer` case receives the pending state, so several dispatches in a handler compose.
- U5. A write marks its cell dirty even when the value is equal, so a controlled input snaps back
  (ADR-056).

## 2. Batches

Pending values commit together when the outermost open `StateBatch` ends.

| Entry point | Batch |
| --- | --- |
| An event (`dispatch_event_to`) | one for every capture, target and bubble handler; it ends before the default action |
| A callback prop, a context handler | the caller's |
| `useEffect` bodies and cleanups | one for all effects of a component's effect pass; a value one effect sets wakes the others in the next pass |
| A timer, an animation completion, a service or gesture callback | the handler's own |
| An async handler or effect | one per stretch between two `await`s |

Effects, dynamic behavior options and resource keys read new state, so they run right after the
commit (`after_commit`). The tree updates later, at the scheduler's next flush. When a handler
throws, what it set before still commits.

Two events never share a batch, also when one frame delivers both: `Enter` followed by a blur sees
the committed result of the first.

## 3. Other readers

| Reader | Sees |
| --- | --- |
| Handlers, effects, derived `const`s, props read in TSX | the rendered value |
| The developer class accessor `count()` | the cell: the rendered value while a generated handler of the same event is still pending |
| The developer class setter `set_count(v)` | assigns at once, replaces a pending value, and the next `count()` returns `v`. C++ is not a render closure, so `set_count(count() + 1)` twice adds 2 |
| A `bind::` handler | runs inside the event's batch; its own accessor and setter calls follow the two rows above |
| `useRef` | live, as in React: a ref is the node it is attached to |
| Service observables (`svc.state()`, stores) | live: `Observable::set` is visible to the next read |
| Environment values (`useTheme`, `useMediaQuery`, context) | live: the host owns them |
| Animated values (`v.set(x)`) | live: a snap lands in the field at once |
| Persisted cells (`useStorage`) | as any state cell; the store receives the pending value |

## 4. Closures that outlive the handler

A closure keeps the state cells and value props of the render that created it.

- An async handler or async effect copies the cells and props it reads when it starts; reads after an
  `await` name the copies. The copies live in the coroutine frame, so an idle component pays nothing.
- A `setTimeout`/`setInterval` callback copies the cells and props it reads that its effect does
  not list as dependencies. Only a named handler can read such a value (inline it is
  `TESSERA_REACT_EFFECT_DEPS`): `const tick = () => setN(n + 1)` armed by `setInterval(tick, 1000)`
  in an effect with `[]` stops at 1, as in React; use `setN((v) => v + 1)`. A listed dependency
  re-arms the timer when it changes, so its live value is the closure's value and is not copied.
- `useInterval(fn, ms)` and `useTimeout(fn, ms)` run the **latest** `fn`, the one of the most recent
  render, as the usual React hooks of these names do through a ref: when the timer fires, `fn` reads
  the state and props last rendered. A render never restarts the timer; only a change of `ms` does. What
  `fn` reads is therefore no dependency, and an inline arrow may read state:
  `useInterval(() => setN(n + 1), 1000)` counts up. Each run is a handler of its own (U1 holds in it).
  `useDebouncedValue` is unchanged: its value is a dependency.
- A `startViewTransition` update copies what it reads.

Gaps against React:

- G1. An effect **cleanup** reads the current values, not those of the run it cleans up.
- G2. Observables, environment values and animated values are live in every closure (section 3).
- G3. A named handler used as an effect dependency has no identity, so it never re-runs the effect.
- G4. A row handler in a `.map` captures the row's item and index as before; after an `await` it
  reads the values the event delivered.

## 5. Interpreter and preview

The IR evaluator (`Evaluator::run`) keeps the pending values itself and commits them when the
outermost run ends, so U1 to U4 hold in the design-time preview and the generative-UI sandbox. An
effect or async body the host runs step by step commits when it suspends or ends. The generated
output with `--data-driven-template` uses the same handler methods, so it does not differ.

Differences from the native output:

- D1. The preview commits after each handler, so a capture or bubble handler of the same event reads
  what an inner handler set. Native handlers share the event's batch.
- D2. The callback of a plain `setTimeout`/`setInterval` and a body resumed after `await` read the
  current values, not the copies of section 4. Updaters behave the same on both sides, and so do
  `useInterval` and `useTimeout`, whose callback reads the current values in the native output too.
  An evaluator without a session (`Evaluator::run` alone) runs no timer.
- D3. The evaluator has no `dispatch` action, as before: it refuses a handler that dispatches a
  `useReducer` action (`TESSERA_IR_EVAL_MALFORMED`) and applies nothing of it.

## 6. IR

A `startTimer` action of `useInterval`/`useTimeout` carries `"latest": true` (additive, written only
when true): the callback reads live values. Without it the callback is a closure of section 4.

```json
{ "kind": "set", "target": "state::count", "updater": "v",
  "value": { "kind": "binary", "op": "+", "left": { "kind": "ref", "id": "v" },
             "right": { "kind": "literal", "value": 1 } } }
```

`updater` (additive, on `set` only) names a local of `value` that holds the pending value of the
target. It shadows an outer name. A reducer case lowers to the same form with the reducer's state
parameter. An updater without a parameter lowers to its value.

The compiled tier accepts an arrow with at most one plain parameter and one returned expression;
anything else in a setter is `TESSERA_IR_UNSUPPORTED`.

## 7. Memory

A component stores one field per cell, as before: the pending values live in one arena per thread
that keeps its first 1 KiB block. A batch that repeats allocates nothing. A handler with a single
statement opens no batch.

## 8. Tests

`state_batch` (the SDK type, allocation count, destruction and exceptions inside a batch) and
`codegen_state_updates_tsx_runtime` (generated handlers, reducers, effects and timers from TSX, and
the same handlers in the evaluator; also the timer hooks). `shim_timer_sugar` holds the dependency
rule and `scene_effect_timers` the timer hooks in the preview. `codegen_state_updates_tsx_core` runs the second test on the
`--data-driven-template` output.
