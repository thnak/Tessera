# Tessera IR v1: module, components, nodes and record types

Status: proposed (Big Step C, the compiler vertical slice, defined in
[AGENTS.md](../../AGENTS.md#big-steps-group-work-dont-micro-step), section "Big Steps"). Normative for `src/compiler/ir/` and
codegen. "V1" in this file means the first-release scope ([AGENTS.md](../../AGENTS.md#non-negotiables) rule 8, "V1 scope
discipline"); "IR" means the compiler intermediate representation (see the
[glossary](../reference/glossary.md)).

The IR is the only input to C++ codegen. It is neutral, versioned, serializable to JSON, and
independent of the JSX parser
([ADR-007](../../decisions/ADR-007-compiler-ir.md), a neutral IR between JSX and C++ codegen;
the JSX front end is [ADR-036](../../decisions/ADR-036-own-jsx-frontend-and-react-like-model.md)).
Codegen must not read the parser AST.

This is **part 1** of the spec: the module, components, handlers, node kinds (including virtual
collections and inline spans), automation IDs, custom elements, text input nodes and component
nodes. Expressions, loops, bindings, spans, validation, codegen mapping, determinism, versioning and
the worked example are in [`ir-v1-expr.md`](ir-v1-expr.md), part 2; section numbers continue across
both parts, so every `section N` reference stays valid.

## 1. Top level

```json
{
  "irVersion": 1,
  "module": {
    "name": "factory",
    "imports": ["std", "tessera"]
  },
  "components": [],
  "bindings": [],
  "stylesheets": []
}
```

| Field | Type | Required | Notes |
|---|---|---|---|
| `irVersion` | integer | yes | Must be `1` |
| `module.name` | string | yes | Lowercase C++ namespace root |
| `module.imports` | string[] | no | Resolved module ids; no file paths |
| `components` | Component[] | yes | Deterministic order (source path, then name) |
| `bindings` | Binding[] | no | Sorted by id |
| `stylesheets` | StylesheetRef[] | no | One per imported `.css` (`id`, `path`, `hash` = `fnv1a64:` of the file bytes), sorted by path. A `*.module.css` also carries `classes` (section 1.1) |
| `types` | RecordType[] | no | Declared record types, sorted by `name` (section 2.2). Omitted when a module declares no record |
| `stores` | Store[] | no | The zustand-shim stores, sorted by `name` (section 2.3). Omitted when a module declares none |
| `dynamicFeatures` | string[] | no | ADR-140 section 1 (#1796): the dynamic features the units use, sorted and unique (`array-is-array`, `cast`, `dynamic-component`, `dynamic-element`, `function-value`, `recursive-component`, `stdlib`, `tuple`, `type-guard`, `typeof`, `unknown`; [`jsx-subset-v1-jsx.md`](jsx-subset-v1-jsx.md) section 19). Omitted when empty, so a compiled-only module is byte-identical to the IR before it |

### 1.1 Scoped classes of a CSS module (additive, issue #463)

A `*.module.css` stylesheet ([`css-isolation.md`](../design/css-isolation.md)) carries the class map
its TSX reads, so the inspector can show the authored name and the selector index can see the scoped
one. `classes` is optional and omitted when empty, so a module with no `.module.css` stays
byte-identical to the IR before it (the same rule as `types`, section 2.2); no `ir_version` bump.

```json
"stylesheets": [
  {
    "id": "css::ui/Card.module",
    "path": "ui/Card.module.css",
    "hash": "fnv1a64:...",
    "classes": [
      { "local": "card", "scoped": "card_0b82a5" },
      { "local": "title", "scoped": "title_0b82a5" }
    ]
  }
]
```

`classes` is sorted by `local` and unique. `scoped` is `<local>_<h>`, where `<h>` is 6 lowercase hex digits of FNV-1a 64 over `path`; the compiler computes it, so the native CLI and the Wasm preview agree. `hash` stays the hash of the file bytes — it identifies the source file, not the rewrite.

## 2. Component

```json
{
  "id": "comp::Counter", "componentId": "1234567890123456789", "name": "Counter",
  "source": { "file": "ui/Counter.tsx", "offset": 0, "length": 310, "line": 1, "column": 1, "endLine": 14, "endColumn": 2 },
  "props": [{ "name": "initial", "type": "int", "default": 0 }],
  "state": [{ "id": "state::count", "name": "count", "type": "int", "initial": 0 }],
  "effects": [{ "id": "effect::sync", "deps": ["state::count"], "handler": "bind::on_count_changed", "cleanup": "bind::on_count_changed_cleanup" }],
  "refs": [{ "id": "ref::label", "name": "label", "target": "node::2" }],
  "animatedValues": [{ "id": "anim::opacity", "name": "opacity", "type": "float", "initial": 1.0 }],
  "root": { "kind": "View", "id": "node::1", "uiId": "111111111111111111",
    "source": { "file": "ui/Counter.tsx", "offset": 52, "length": 250, "line": 3, "column": 3, "endLine": 13, "endColumn": 9 },
    "children": [] }
}
```

| Field | Type | Required | Notes |
|---|---|---|---|
| `id` | string | yes | Debug key, unique within the project |
| `componentId` | string | yes | uint64 decimal string; stable automation/trace identity |
| `name` | string | yes | PascalCase component name |
| `source` | SourceSpan | yes | For diagnostics/source maps |
| `props` | Prop[] | no | Typed props |
| `state` | State[] | no | `useState` |
| `handlers` | Handler[] | no | Inline setter handlers (section 2.1) |
| `effects` | Effect[] | no | `useEffect`. An Effect has `id`, `deps`, `handler` (binding id, or a `handler::N` of the component for an effect made of setter and service calls only, #1228; its `cleanup`, if any, is a `handler::N` too, #1235), `source`, and an optional `cleanup` (binding id of the cleanup handler, or a `handler::N`; it runs before the effect runs again and on unmount), and `async` (written only when true: an inline effect whose handler holds `await` actions and which has no cleanup; ADR-104 decision 2). A dep may be `obs::<name>.<field>` of a record observable, hashed from that field alone |
| `refs` | Ref[] | no | `useRef` |
| `animatedValues` | AnimatedValue[] | no | `useAnimatedValue` |
| `environment` | Environment[] | no | Library hooks with `environment` lowering ([`jsx-subset-v1.md`](jsx-subset-v1.md) section 7.1), and `useContext` (ADR-066 item 5, issue #802). An Environment has `id` (`env::<name>`), `name`, `provider` (`theme`, `breakpoint` or `context:<CtxName>` for a static context), `type` (an IR type), optional `writable` (boolean, default `false`) and `source`. A change of the provider's value updates the component like a state change. Only an Environment with `writable: true` may be the target of a setter call in a handler (`useThemeState` in V1). A `context:` provider's value is not host-pushed: the providing ancestor pushes it (into the caller's slot content too, through a sink the caller registers on the provider, issue #1170; a consumer below an intermediate component receives it through that intermediate's `set_forwarded_<Ctx>` setter and its own sink registry, one hop per level, issue #1187 item 2), and a consumer under no provider reads the context's default. A handler-valued context (issue #1612) has type `handler` or `handler<T1,...>` and a record may hold handler members; its generator carrier passes the provider pointer and a static thunk into the provider's generated base, and a consumer calls it with a `callContext` action |
| `resources` | Resource[] | no | ADR-067 item 1 (`useResource`). Additive and omitted when empty. A Resource has `id` (`res::<name>`), `service` (a declared `svc::` id), `method`, optional `suspend` (boolean, written only when true), optional `type` (the IR type of `.data`: `int`, `float`, `bool`, `string` or a declared record, alone or in `list<>`/`optional<>`, taken from the service method's declared return type; omitted otherwise), `key` (a scalar expression or an anonymous `record` of scalars, compared by value) and `source`. `res::<name>.status`, `.data` and `.error` are the reference ids that read it ([`ir-v1-expr.md`](ir-v1-expr.md) section 4.4) |
| `services` | Service[] | no | ADR-050 section 3.1 (`useService<T>()`). Additive and omitted when empty. A Service has `id` (`svc::<name>`), `name` (the TSX binding the generated accessor is named after), `type` (the C++ service interface, fully qualified, from the project's service manifest), `header` (the header declaring `type`) and `source`. Codegen resolves each entry once at mount; `service<T>()` for a `T` not in this list is `TESSERA_CG_SERVICE_UNDECLARED` |
| `mutations` | Mutation[] | no | ADR-115 (`useMutation(svc.method, { onSuccess, onError, invalidates })`). Additive and omitted when empty. A Mutation has `id` (`mut::<name>`, the target of a `mutate` action), `service` (a declared `svc::` id, else `TESSERA_IR_UNRESOLVED`), `method`, `params` (the manifest parameter names in call order), `pendingState`/`failedState` (`bool` state ids) and `errorState` (a `string` state id, the failure code), which the lowering adds as ordinary state cells so `save.isPending`, `save.isError` and `save.error` are plain `state::` references, optional `onSuccess`/`onError` (parameterless inline `handler::N` ids), `invalidates` (`res::` ids of declared resources, invalidated after `onSuccess`) and `source`. Every reference is checked by the validator |
| `observables` | Observable[] | no | ADR-050 open question 6 (`useObservable(svc.member)`). Additive and omitted when empty. An Observable has `id` (`obs::<name>`), `service` (a declared `svc::` id, else `TESSERA_IR_UNRESOLVED`), `member` (the manifest observable, the C++ accessor name), `type` (an IR type; a record is read by field), `key` (optional, present for a keyed member read `svc.member("key")`, the literal passed to the accessor; services-manifest-v1 `observables[].keyed`) and `source`. `obs::<name>` and `obs::<name>.<field>` are the reference ids that read it ([`ir-v1-expr.md`](ir-v1-expr.md) section 4.5) |
| `root` | Node | yes | Exactly one root node; a `Fragment` root makes a multi-root component ([`ir-v1-multi-root.md`](ir-v1-multi-root.md), ADR-133) |

`props[].default` and `state[].initial` are Expressions (section 4): a literal is the bare JSON value,
any other expression its object (`{ "kind": "ref", "id": "prop::start" }`). A `Prop` is `{ "name",
"type", "optional"?, "default"? }`; `optional` is the source `?` (the caller may omit the prop; an omittable record prop with no default has type `optional<R>`), and
`children` has type `children` and neither. Reference ids are `state::`, `prop::`, `ref::`, `anim::`,
`env::<name>`; a field of a record-typed value is dotted (`item.id`); loop item/index names are as
written. V1 types: `bool`, `int`, `float`, `double`, `int8_t` to `int64_t`, `uint8_t` to `uint64_t` (#1887, `numeric_types.hpp`), `string`, `color`, `length`, `node_ref`, `list<T>`, `children`
(section 3.4; props only), `optional<T>`, `map<string,V>`, `unknown` and `tuple<T1,T2,...>` (ADR-140 interpreted-tier dynamic types; `tuple<...>` is a heterogeneous, comma-separated fixed position list) and for props `callback`, `callback<int>`/`callback<float>`/`callback<double>`/`callback<bool>`/`callback<string>` (a scalar payload), `callback<T1,...,Tn>` of 2 to 4 of them (ADR-162, component-model-v1 section 3) or a payload record name
(`TextChangeEvent`; an event-typed callback prop, #1728). A record type name is valid only when it is declared in `types` (section 2.2). No
arbitrary objects/functions in state.

`map<string,V>` (additive, ADR-111 item 4, source `Record<string, T>` / `Map<string, T>`) is an
insertion-ordered keyed collection: the key type is `string` (spelled in the type, so a later key type is a
new spelling and not a change of this one), `V` is any type of this section except another `map`. A map is a
value: it is replaced whole, never mutated, and it is read and rebuilt only by the `map*` calls of
[`ir-v1-expr.md`](ir-v1-expr.md) section 4.2. A module that writes no `map<...>` type and no `map*` call
is byte-identical to before, so `irVersion` stays `1`; a consumer that does not know the type fails on the
unknown call/type, never silently.

## 2.1 Handlers

An inline setter handler ([`jsx-subset-v1.md`](jsx-subset-v1.md) section 9.2) needs no developer member, so
it is an IR record of its own, referenced from `events`:

```json
{ "id": "handler::1", "params": [{ "name": "e", "type": "string" }],
  "actions": [
    { "kind": "set", "target": "state::count", "value": { "kind": "binary", "op": "+", "left": { "kind": "ref", "id": "state::count" }, "right": { "kind": "literal", "value": 1 } } },
    { "kind": "animSet", "target": "anim::opacity", "value": { "kind": "literal", "value": 0.5 }, "animate": false } ],
  "source": { "file": "ui/Counter.tsx", "offset": 200, "length": 40, "line": 9, "column": 5, "endLine": 9, "endColumn": 45 } }
```

- `id` is `handler::<N>`, numbered from 1 in source order within the component, and unique in it.
- `captures` (additive, issue #1196, omitted when empty) lists the loop item and index names of the
  enclosing `.map` template that the actions read, in loop order. Only a handler written inline in a
  list template has any, and its actions may reference those names like a parameter. The node that
  binds the handler must sit in a template that declares every one (else `TESSERA_IR_UNRESOLVED`).
  Generated code passes the item's current values as leading arguments of the handler method. For a
  callback prop of a per-item component instance it rebinds the lambda when they change; for a
  scene event (`onClick` on a template node) the item record owns an item-scoped adapter object that
  carries the values and refreshes them in the per-item pass (#1199). Both forms are supported. For a
  record item read only through dotted fields (`n.id`, `n.meta.id`) the generated leading arguments,
  the stored adapter values and the rebind hashes are the read fields, not the whole record (#1239);
  a read of the whole record keeps the whole-record form.
- `async` (additive, ADR-124, written only when true) marks a handler that is a task: its actions hold `await`
  steps (an `async` handler arrow, or a `.then`/`.catch`/`.finally` chain, which lowers to a top-level `try`
  whose body is the `await` of the first call followed by the step bodies, with the catch and finally bodies of the
  chain). The generated component owns one async slot for it, spawned through the `AsyncEffectHost` requirement that
  lowering adds. The validator reports an async handler that awaits nothing, takes parameters or `captures` (V1), has
  an `await` outside the top level or a `try` body, has more than 8 `await` steps, awaits a service call outside a
  `try` that has a `catch` (the error route), or shares a component with more than 8 async handlers; a handler
  with an `await` but no `async` is `TESSERA_IR_UNSUPPORTED`. An await of a service call also carries
  `idempotent` (written only when true, copied from the manifest, default false): a handler whose awaits are all
  idempotent replaces its own in-flight run, otherwise a second start while it runs is ignored. `irVersion` stays `1`
  (section 12).
- `join` (additive, ADR-124 slice 6, `irVersion` stays `1`) is `Promise.all` / `race` / `allSettled` over a literal
  array: `join` is `all`, `race` or `allSettled` and `children` are the 2 to 8 `await` actions of `method` `call` or `fetch` that start
  together (`idempotent` only when every child is). It is one step of the handler task (once against the 8-step bound),
  valid where an `await` is, and needs an error route unless `allSettled`. For `all` and `allSettled` a child's
  `result` / `resultType` names the local its tuple member is bound to (all children or none; a `void` child only in an
  unbound `all`; for `allSettled` the local is the record `{ ok, value, error }`). For `race` the children bind nothing and
  share one `resultType`, and the join carries `result` / `resultType` for the winner. A malformed join is
  `TESSERA_IR_MALFORMED`. There is no `chain` action or `AsyncError` type: a chain is `try` over `await`.
- `actions` run in order. `set` writes a state variable through its setter; later actions still read the rendered value, and `updater` names the parameter of a functional updater ([`state-updates-v1.md`](state-updates-v1.md)); `animSet` is an
  animated-value `.set(...)`, with `animate` defaulting to `true`. Values are pure Expressions that may
  read `params`. `focus`/`blur` (#226, `r.focus()`/`r.blur()`) take a `ref::` `target`, no `value`, and are no-ops until the ref is assigned: `blur` clears focus only if the node holds it. `callProp` (#286) calls a callback prop of the component: `target` is `prop::<name>` (a `() => void`, payload-record (including an event-typed callback prop, #1728) or scalar `callback<T>` prop), `value` is the handler's payload parameter ref for a payload-record callback, a pure expression of type `T` for a scalar callback (an `int` widens into `float`), and absent otherwise; a callback of two or more parameters has no `value` and one expression per parameter in `args` (ADR-162); an unset callback is skipped. `callContext` (issue #1612) calls a handler held by a static context: `target` is `env::<name>` or `env::<name>.<field>` and `args` are the pure argument expressions in signature order; it has no `value`, and the handler resolves at compile time. `callService` (ADR-050 section 3.1 item 4, #177) is one `nav.push(route)` on a service the component requires: `target` is the requirement's `svc::<name>` id (it must be in `services`, else `TESSERA_IR_UNRESOLVED`), `method` the manifest method (non-empty) and `args` its argument expressions in call order, always written. It is a side effect, never a value, so it has no `value`. `startTimer` (ADR-104, #1526) is one `setTimeout`/`setInterval` of an effect: `target` is the call site's `timer::<n>` id, `value` the pure delay in ms, `method` `timeout` or `interval`, `callback` a parameterless inline `handler::N` (timer actions are valid only in the handler or cleanup of an effect: `TESSERA_IR_UNSUPPORTED` elsewhere; a call site starts once, `TESSERA_IR_DUPLICATE_ID`); `keepAlive: true` (optional, written only when true) opts the timer out of its surface's hidden/occluded pause (ADR-104 follow-up 4, #1526); `latest: true` (optional, written only when true) runs the callback on the values of the latest render (`useInterval`/`useTimeout`, state-updates-v1 section 4); `clearTimer` names a `timer::<n>` the same effect started (`TESSERA_IR_UNRESOLVED` otherwise) and carries nothing else. The effect owns its timers: its cleanup, a changed dependency and unmount cancel them. A component with a timer declares the implicit requirement `svc::timer_host` (`tessera::appfw::TimerHost`, registry id `tessera.timers`), and a design-time evaluator treats both actions as no-ops. A `startTimer` with `method` `now` (#1611) is the clock of `useNow(ms)`: no `callback`; `result` (JSON `state`) names the `float` `state::` cell it writes with `TimerHost::now_ms()` when the effect runs and then every `value` ms (clamped up to 50 ms), or only once when `value` is at most 0 (`TESSERA_IR_UNRESOLVED` for an unknown cell, `TESSERA_IR_MALFORMED` for a non-float cell or a callback). `await` (ADR-104 decision 2, #1524) is one `await sleep(ms)` of an async effect: `method` is `sleep`, `value` the pure delay in ms, no target, no callback, no guard; it is a step boundary and is valid only at the top level of the handler of an effect marked `async` (`TESSERA_IR_UNSUPPORTED` elsewhere, `TESSERA_IR_MALFORMED` for a wrong shape). The generated handler is a coroutine split at its awaits, spawned under the implicit requirement `svc::async_effect_host` (`tessera::appfw::AsyncEffectHost`, registry id `tessera.async_effects`); a design-time evaluator treats it as a no-op. `await` with `method` `call` (issue #1524) is `await svc.method(args)` on a manifest method declared `async`: `target` is the requirement's `svc::` id (`TESSERA_IR_UNRESOLVED` if absent), `callee` the method, `args` its arguments, and `result` / `resultType` the optional local the value is bound to (a name the later actions of the handler may read, `r` or `r.field`; `TESSERA_IR_MALFORMED` when bound without a type). `await` with `method` `fetch` (ADR-075) is a `fetch` step: `target` `svc::tessera_fetch_host`, `callee` the HTTP method, `args` the URL parts (literal, substitution, ..., literal) then one value per name in `headers`, optional `body`, `read` `json` or `text`, `result` / `resultType`, and `idempotent` for `GET`/`HEAD`. `createTask` (issue #1524, `irVersion` stays `1`) is `const task = svc.method(args)` in an async effect or handler: `target` is the requirement's `svc::` id, `callee` the manifest method (declared `async`), `args` its arguments, `result` the `Task<T>` local name, and `resultType` the manifest return type; it is valid only at the top level or in a try body (`TESSERA_IR_UNSUPPORTED` elsewhere). `await` with `method` `task` awaits that local once: `target` is the local name, `result` / `resultType` the optional bound value (absent for a void task), and `idempotent` the method's flag. The local is visible only to its await, which needs an error route in an async handler and reports a re-await, an unawaited local or a value read as `TESSERA_IR_MALFORMED`/`TESSERA_IR_UNRESOLVED`. `try` is `try { } catch (e) { } finally { }` of an async effect: `try` / `catch` / `finally` are action lists, `catchVar` the catch variable (a string local of the catch list only), a `try` needs a catch or a finally, an `await` may sit in the try list (nested `try` included) but not in a catch, a finally or an `if` (`TESSERA_IR_UNSUPPORTED`), and a handler that is not an async effect's body cannot hold one. A cancelled run executes no list. `mutate` (ADR-115, #1525) is one `save.mutate(a, b)`: `target` is a declared `mut::<name>` id (`TESSERA_IR_UNRESOLVED` otherwise), `args` the argument expressions in the service method's parameter order (a count other than `params` is `TESSERA_IR_MALFORMED`); no value, method or callback. It is refused at run time while a call is in flight; a design-time evaluator treats it as a no-op. `scrollIntoView` (ADR-118, #1527, `r.scrollIntoView()`) takes a `ref::` `target` and no `value`, like `focus`, and scrolls the ref's node into view (a no-op while empty). `fieldArray` (ADR-165, `x.append/insert/remove` of a `FieldArray` render function; additive, `irVersion` stays `1`) takes `target` `array::<name>`, `method` `append`, `insert` or `remove` and `args`: the row index (`insert`, `remove`) followed by one string expression per column (`append`, `insert`); it has no `value`, and another method or arity is `TESSERA_IR_MALFORMED`. `viewTransition` (ADR-151, `startViewTransition(update, options)`) carries the update in `then` (a non-empty list of handler actions with no `return`, jump or `await`), `effect` (a built-in id, default `crossfade`), `origin` (`pointer` or `center`), `durationMs` (not negative), `easing` (CSS easing text) and `reducedMotion` (`skip` or `crossfade`); it has no `value`, `args`, `callback` or `else`. A component with one declares the implicit requirement `svc::view_transition_host` (`tessera::appfw::ViewTransitionHost`, registry id `tessera.view_transitions`); a design-time evaluator runs the update at once. A state entry may carry `persist: { key, format }` (ADR-118, `useStorage`/`useStorageJson`; `format` is `raw` for a `string` cell or `json` for a JSON type of [dom-substitutes-v1.md](dom-substitutes-v1.md) section 11.1, else `TESSERA_IR_MALFORMED`), and the component then declares the implicit requirement `svc::state_storage` (`tessera::appfw::StateStorage`, registry id `tessera.state_storage`). Any action may carry a pure bool `guard` (#236) and runs only when it holds.
- `if` (additive, ADR-066 item 2) is the conditional action: `guard` is the pure bool condition,
  `then` is the list that runs when it holds, and `else` is the list that runs when it does not
  (absent for a bare `if`). It carries no `target` and no `value`. Both lists are action lists, so a
  nested `if` is an `if` inside one of them and a chain needs no new kind. It is how `if`/`else` and
  an early `return;` in a handler body lower:

  ```json
  { "kind": "if", "guard": { "kind": "ref", "id": "prop::disabled" },
    "then": [], "else": [ { "kind": "set", "target": "state::busy", "value": { "kind": "literal", "value": true } } ] }
  ```

  An `if` with no `guard`, or one that carries a `target` or a `value`, is `TESSERA_IR_MALFORMED`.
  The evaluator and the generated C++ run the same branch, which is the differential property the
  ADR asks for. A conditional call `cond ? a() : b()` (issue #1705) lowers to this same action with
  one action in each list, so no new kind is needed and a module that contains one is byte-identical
  in shape to one written with `if`/`else`; `irVersion` stays `1` (section 12).
- `forEach` (additive, ADR-111 item 1) is `for (const x of list) { ... }`: `item` names the loop local, `list` is
  the source (a list `ref`, or a `listFilter`/`listSlice`/`listSort`/`listMap`/`listConcat`/`unique` derivation of one or `mapKeys`, the `loop` source rule) and `then` the body, whose
  actions are those of an `if` branch. The item is visible in the body only and must not shadow a name in
  scope; a missing item, a source that is not a list source, or a `target` is `TESSERA_IR_MALFORMED`. The
  source is read once before the body runs. Generated C++ is `for (const auto& x : <source>)`, typed from the
  source's declared `list<T>`.
- `break` / `continue` / `return` (additive, issue #1533, `irVersion` stays `1`) are the loop jumps and the bare early return: no `target`, no `value`; `break`/`continue` may carry a `guard`, a `return` none. A jump is valid only in a `forEach` body (any `if` depth inside it), a `return` in a sync handler or an `if`/`forEach` body inside one; a jump inside a `try` or in an async handler/effect, a jump outside a loop, or a guarded `return` is `TESSERA_IR_MALFORMED`. The evaluator propagates the jump as a control signal the enclosing `forEach` consumes (one budget step per iteration); generated C++ is the real `break;`/`continue;`, and a `return` is a `goto` to the handler trailer label so the post-body work still runs once. A valued `return` never reaches this kind (it stays the preview body's).
- `stopPropagation` (additive, ADR-100) is `e.stopPropagation()` in a scene-event handler, where `e` is
  the handler's first parameter. It carries no `target` and no `value` (`TESSERA_IR_MALFORMED` if it
  does) and may carry a `guard`; under an `if` it is the same action in a branch list. It ends the
  event's propagation (capture, target and bubble) once the handler returns, after every other action
  of the handler has run. The evaluator has no scene, so it is a no-op there; generated C++ records the
  request and the event adapter ends the dispatch. A handler that is not bound to a scene event (a
  callback prop, a reducer case) ignores it.
- `overlayFocusFirst` (additive) is `focusFirst()` in a handler body: it carries no `target` and no
  `value` (`TESSERA_IR_MALFORMED` if it does) and may carry a `guard`; under an `if` it is the same
  action in a branch list. Generated C++ calls the component's one `focus="first"` Overlay binding's
  `focus_first` through its FocusManager (moving focus to the first focusable node of the popup
  content, pending on the entry until it mounts); a component with no such Overlay is
  `TESSERA_CODEGEN_UNSUPPORTED` at generation time. The evaluator has no scene, so it is a no-op there.
- An `animSet` may carry literal timing, omitted when absent (default 200 ms `ease-out`): `durationMs`
  (0..60000), `easing` (a CSS keyword or `cubic-bezier(x1, y1, x2, y2)` with x in [0, 1]) or, exclusive with both and with `animate: false`, `spring` `{stiffness, damping, mass}` in (0, 1e5], [0, 1e4], (0, 1000]; invalid timing is `TESSERA_IR_ANIMATION`.
  `onComplete` (additive) is the `handler::N` of a parameterless handler of the component, run once when the value reaches that set's target (a snap completes at once); unknown: `TESSERA_IR_UNRESOLVED`, with parameters or on a `set`: `TESSERA_IR_ANIMATION`.
- A handler declared once and used by several event props is one record with several references.

## 2.2 Record types (additive, ADR-051)

`types` is the module's declared record table ([ADR-051](../../decisions/ADR-051-ir-record-types-and-record-values.md)):
a record is a TypeScript object type with named, typed members (`type Size = { w: int; h: int }`). The
array is **sorted by `name`** for determinism (section 11) and **omitted when empty**, so a module that
declares no record writes exactly the bytes it wrote before this section existed.

```json
"types": [
  { "id": "type::Size", "name": "Size",
    "members": [
      { "name": "w", "type": "int" },
      { "name": "h", "type": "int", "optional": true }
    ],
    "source": { "file": "ui/Card.tsx", "offset": 0, "length": 40, "line": 1, "column": 1,
                "endLine": 1, "endColumn": 41 } }
]
```

| Field | Type | Required | Notes |
|---|---|---|---|
| `id` | string | yes | `type::<name>` |
| `name` | string | yes | PascalCase record name; unique in the module |
| `members` | Member[] | yes (may be empty) | Declaration order is preserved (it is the aggregate-initialization order in generated C++) |
| `members[].name` | string | yes | Unique within the record |
| `members[].type` | string | yes | Any IR type of section 2: a primitive, `list<T>`, `optional<T>`, or another record (or a payload record) by name |
| `members[].optional` | boolean | no | The source `?`: a record value may omit it (its value is empty). Default `false` |
| `source` | SourceSpan | yes | Span of the declaration |

- **Member types.** A member is a value: `callback` and `children` have no record form
  (`TESSERA_IR_UNSUPPORTED`). Every other type of section 2 is allowed, including another record name,
  which is resolved against this table (`TESSERA_IR_UNKNOWN_TYPE` for a name that is not declared).
- **Cycles.** A record may not contain itself, directly or through other records, in any `list<T>` or
  `optional<T>` wrapper: `TESSERA_IR_TYPE_CYCLE`.
- **Identity and duplicates.** The identity is the name, as for components: two entries with the same
  name are `TESSERA_IR_DUPLICATE_ID`, never a merge.
- **Payload records.** The framework's payload records (`TextChangeEvent`, `ClickEvent`, the typed
  event objects of [`jsx-subset-v1.md`](jsx-subset-v1.md) section 16.2) are **predeclared and are not
  listed** in `types`. They are valid type names for a prop or a handler parameter, but they are
  framework data: a `record` value of a payload record is `TESSERA_IR_UNSUPPORTED`, and a dotted
  `ref` into one is not member-checked (section 9.1).
- **Unused record.** A declared record that nothing uses is a **warning** (`TESSERA_IR_UNUSED_TYPE`),
  never an error: the table is additive data a project may keep for a later slice. "Used" means named
  by a component (a prop, state, animated value or environment type, a handler parameter, a binding type
  or a `ref` base) or reachable from such a record through its member types; a record reachable only
  from an unused record stays unused.
- **Anonymous record types.** An object type written inline in a props value position
  (`{ rows: { id: string; label: string }[] }`) has no alias to name it, so lowering synthesizes a
  deterministic one (issue #804): the file stem in PascalCase, suffixed `_2`, `_3`, ... on a
  collision with a declared alias or another synthesized name. The synthesized record is a normal
  `types` entry and the prop type names it, so everything downstream — validation, codegen, the
  generated aggregate — treats it like a declared record. A `type X = ...` alias for the same shape
  keeps its declared name; the synthesis only covers type positions no alias names. A member the IR
  cannot express leaves that anonymous type uncollected, and the prop reports its own
  `TESSERA_IR_UNSUPPORTED` with the written spelling.
- **Additive.** The field is optional and `irVersion` stays `1` (section 12). Lowering collects the
  declared records and emits a `record` value where a record-typed `useState` initial or prop default
  is written (section 4.3).

## 2.3 Stores (additive, issue #1102)

`stores` lists the zustand-shim stores ([`store-i18n-shims-v1.md`](store-i18n-shims-v1.md)) of the
module, **sorted by `name`** and **omitted when empty**, so a module with no store writes the bytes it
wrote before this section existed (`irVersion` stays `1`).

```json
"stores": [
  { "id": "tessera.store.CartStore", "name": "CartStore", "stateType": "Cart",
    "initial": { "kind": "record", "type": "Cart", "fields": [ ... ] },
    "actions": [
      { "name": "add", "params": [ { "name": "n", "type": "int" } ],
        "sets": [ { "fields": [ { "name": "count", "value": { "kind": "binary", ... } } ] } ] }
    ],
    "source": { "file": "ui/Cart.tsx", ... } }
]
```

| Field | Notes |
|---|---|
| `id` | `tessera.store.<name>`, the registry id of the generated service |
| `stateType` | a declared record of `types` (`TESSERA_IR_UNKNOWN_TYPE` otherwise); it counts as used |
| `initial` | a `record` expression of `stateType`: the value the service's observable is seeded with |
| `actions[]` | one void method each; names are unique and `state` is reserved |
| `actions[].sets[]` | one `set` call in source order; `fields` are the written members (each a member of `stateType`) with a pure expression, in member order |

A set value reads the state as `state` / `state.<member>` and the action's parameters by name, both
action locals like a handler parameter. All values of one set see the state as it was before that set;
the next set sees the result. Generated C++ and the evaluator's seeding of the `state` observable follow
[`store-i18n-shims.md`](../design/store-i18n-shims.md), "The generated class".

## 3. Node

```json
{
  "id": "node::2",
  "uiId": "987654321098765432",
  "automationId": null,
  "source": { "file": "ui/Counter.tsx", "offset": 80, "length": 52, "line": 4, "column": 5, "endLine": 4, "endColumn": 57 },
  "kind": "Text",
  "key": null,
  "props": { "className": "label" },
  "style": { "font-size": "14px", "color": "var(--text)" },
  "events": { "onClick": "bind::on_click" },
  "text": { "kind": "template", "parts": ["Count: ", { "kind": "ref", "id": "state::count" }] },
  "children": [],
  "condition": null,
  "loop": null
}
```

| Field | Type | Required | Notes |
|---|---|---|---|
| `id` | string | yes | Debug key, unique within the component |
| `uiId` | string | yes | uint64 decimal string; stable automation/trace identity |
| `automationId` | string/null | no | Explicit uint64 override; must equal `uiId` |
| `kind` | string | yes | `View`, `Text`, `Button`, `TextInput`, `TextArea`, `Image`, `Path`, `Scroll`, `Spacer`, `VirtualList`, `VirtualGrid`, `ErrorBoundary`, `Suspense`, `Overlay`, `CustomElement`, `Component`, `Slot`, `Stage`, `Stage3D`, `FlowFigure`, `FlowFigureItem`, `Canvas` (P18, [`canvas-seam.md`](../design/canvas-seam.md): a leaf box painted by a registered foreign surface; additive, `irVersion` stays `1`), `Dynamic` (interpreted tier, #1797) |
| `component` | string | for `Component` | Id of the referenced component (section 3.4); absent on a dynamic component when `componentExpr` is present |
| `mount` | string | no | Only on a `Component` that carries `condition` ([ADR-087](../../decisions/ADR-087-dormant-subtrees-and-windowing.md) slice 6): absent builds the branch on its first show, `eager` builds it with its owner, `idle` builds it when the scene is quiet. Additive, `irVersion` stays `1` |
| `lazy` | bool | no | Only on a `Component` (ADR-121): the instance comes from a `lazy(() => import(...))` binding, a commitment to build it on its first show; written only when true. An ineligible `lazy` instance is `TESSERA_LAZY_INELIGIBLE` |
| `element` | string | for `CustomElement` and `Stage3D` | Static element id from `ui/elements.json` (`CustomElement`), or the Stage catalog id from `src/stage/stage_elements.json` (`Stage3D`, section 3.8) |
| `source` | SourceSpan | yes | Span of the node's JSX element (section 8) |
| `key` | string/int/null/Expr | no | Stable list identity; an Expression (section 4) on a node that carries `loop`, a literal otherwise |
| `props` | object | no | Typed intrinsic props |
| `style` | object | no | Style tokens; inline style |
| `events` | object | no | Event name -> binding id (`bind::...`) or inline handler id (`handler::...`, section 2.1). A `Button` `onClick` may instead be the form action `form::submit` or `form::reset` (#1134), resolved by codegen (and by the scene-build preview) to the enclosing library `Form`'s controller |
| `text` | Expr/null | no | Text content; only a `Text` node has this field. Empty when the node carries inline spans (section 3.6) |
| `children` | Node[] | no | Paint order. A `Text` node's children are its inline spans (section 3.6) |
| `condition` | Expr/null | no | Static conditional; V1 bool expression (never a template or a non-bool literal) |
| `loop` | Loop/null | no | Static list loop; this node is the repeated template (section 5) |
| `presence` | Presence/null | no | ADR-139 / [`element-transitions-v1.md`](element-transitions-v1.md) section 3.2: on a node that carries `condition` or `loop`, the enclosing `<AnimatePresence>` options `{ layout: "keep"\|"pop", initial: bool, wait?: true }` (`wait` omitted unless `mode="wait"`). Additive, `irVersion` stays `1` |
| `itemTemplate` | Node/null | for `VirtualList`/`VirtualGrid` | The static item template of a virtual collection (section 3.5) |
| `provider` | string | no | ADR-066 item 5 (issue #802): the module-scope context a `<Ctx.Provider>` provides. The node is a wrapper whose children are the provided subtree |
| `providerValue` | Expr/null | only with `provider` | The provided value, a pure expression of its component's props and state. A record-typed context makes this a record value (section 4.3). A handler-valued context carries a `handlerRef` expression naming a declared handler (or `null`), or a record value whose handler members are `handlerRef` expressions (issue #1612) |
| `componentExpr` | Expr/null | no | ADR-140 section 3.2 (#1797, interpreted tier, additive): the run-time component tag value of a dynamic `Component`; when present `component` is absent |
| `dynamic` | Expr/null | no | ADR-140 section 3.1 (#1797, interpreted tier, additive): the child expression of a `Dynamic` node (renders an element, text, list, or nothing); a `Dynamic` node carries none of the other node fields |
| `spreadProps` | Expr[] | no | ADR-140 section 3.2 (#1797, interpreted tier, additive): the `{...expr}` list merged into a dynamic component's props, later entries overriding earlier ones |
| `sources` | Group[] | no | [ADR-092](../../decisions/ADR-092-structured-image-sources.md) (#1299): a structured responsive source list on an `Image`, omitted when empty so a module without `<picture>` is byte-identical. Each group is `{ media?, sizes?, type?, candidates: [{ src, x?, w? }] }`, in priority order (first matching `media` wins, the `<img>` fallback last); it lowers to one `paint::ResponseSources` with per-group priority and `sizes`. A group and a group's candidates are capped at 8; a candidate names a non-empty `src` and at most one of `x`/`w` |

Node kinds are closed in V1; the list above, with `Component` and `Slot` (section 3.4), is the complete list. A reference to a project or library component is a `Component` node; in the interpreted tier a dynamic component is a `Component` with `componentExpr` and a run-time child is `Dynamic`. `CustomElement` is an intrinsic native-render node, not a dynamic component type; see [`custom-elements-v1.md`](custom-elements-v1.md).

`VirtualList` and `VirtualGrid` are collection nodes defined in [`virtualization-v1.md`](virtualization-v1.md). They carry a data-source ref/list, a static item
template, overscan/estimate/gap, a required item key, and optional sticky headers. They do not represent VM/container virtualization or a virtual DOM.

## 3.5 Virtual collections

```json
{
  "kind": "VirtualList",
  "id": "node::rows",
  "uiId": "111111111111111111",
  "props": { "estimateSize": 32, "overscan": 200, "gap": 4 },
  "events": { "onEndReached": "bind::on_end_reached" },
  "itemTemplate": {
    "kind": "View",
    "id": "node::row",
    "uiId": "222222222222222222",
    "key": { "kind": "ref", "id": "row.id" },
    "loop": { "kind": "loop", "item": "row", "index": "i", "source": { "kind": "ref", "id": "state::rows" } },
    "style": { "padding": "4px 8px" }
  }
}
```

- `itemTemplate` is one static node subtree. It carries the `loop` (item and index names and the
  data source, a list `ref`) and the item `key` exactly like a section 5 template, but the runtime
  realizes only the visible range plus overscan; the data source is the template's `loop.source`,
  so there is no separate `data` prop.
- **Lowering.** The element takes exactly one child, a `.map` of the section 5 loop form; the
  callback element becomes `itemTemplate` with its `loop` and the key expression of its `key`
  attribute (its item identity). The `.map` receiver is `loop.source` and must be a list `ref`; an
  eager loop (section 5) may also repeat over a `filter`/`slice` of one, but a virtual collection's
  source is ref-only in V1 because a realized window needs a stable random-access list. The item and
  optional index are the template's locals.
- **Size default.** A collection with neither `itemSize` nor `estimateSize` records
  `"estimateSize": 32`, the unmeasured 32 px estimate of
  [`virtualization-v1.md`](virtualization-v1.md) section 4 (no per-item guess, no heuristic).
- A `VirtualList`/`VirtualGrid` has an `itemTemplate` but no `children` and no `loop` of its own; its
  template is static (no `condition`, no dynamic component type) and counts toward the section 5 loop
  depth. Any other kind with `itemTemplate` is `TESSERA_IR_MALFORMED`; a missing/multiple/non-`.map`
  child is `TESSERA_IR_VIRTUAL`; a missing item key is `TESSERA_IR_LIST_KEY`; a non-`ref` `.map`
  source (including a `filter`/`slice`) is `TESSERA_IR_UNSUPPORTED` (section 5 loop). The field is
  additive, so `irVersion` stays `1`; the runtime contract is
  [`virtualization-v1.md`](virtualization-v1.md).

## 3.6 Inline text spans

A `Text` node may carry inline spans instead of one `text` Expression
([`elements-basic.md`](jsx-intrinsics-v1/elements-basic.md) section 2.1); it stays one layout box.

```json
{ "kind": "Text", "id": "node::7", "uiId": "123456789012345678", "style": { "font-size": "14px" },
  "children": [
    { "kind": "Text", "id": "node::8", "uiId": "223456789012345678", "text": { "kind": "literal", "value": "By continuing you agree to the " } },
    { "kind": "Text", "id": "node::9", "uiId": "323456789012345678", "props": { "role": "link" }, "style": { "color": "#0b57d0", "font-weight": "700" },
      "events": { "onClick": "bind::on_terms" }, "text": { "kind": "literal", "value": "Terms" } } ] }
```

- The parent has no `text`; its `children` are all and only its spans, in paint order. A span is a
  `Text` node with a literal `text`, the span attributes of
  [`html-aliases.md`](jsx-intrinsics-v1/html-aliases.md) section 3.6, and no `children`, condition,
  loop, key, fallback, item template, component or element.
- Byte ranges are derived from the concatenated span texts (at most 16 spans and 256 text bytes per
  `Text`). A non-span child, a non-literal span text, a nested span, a disallowed field or a cap
  violation is `TESSERA_IR_SPAN`. Additive (a node already had `children`), so `irVersion` stays `1`
  (section 12); codegen emits each span as a child scene node plus the parent's paint payload.

## 3.7 Overlay nodes (additive, ADR-081)

An `Overlay` node is the declarative overlay element
([`elements-other.md`](jsx-intrinsics-v1/elements-other.md) section 4.2). It owns no scene node where
it is written: codegen builds its one child subtree into the component and the host mounts it in an
overlay content root while `open` holds ([`overlay-lowering.md`](../design/overlay-lowering.md)).

```json
{ "kind": "Overlay", "id": "node::4", "uiId": "123456789012345678",
  "props": { "open": { "kind": "ref", "id": "state::open" }, "anchor": "ref::trigger",
             "layer": "overlay", "side": "bottom", "align": "start", "gap": 4, "focus": "content" },
  "events": { "onDismiss": "handler::2" },
  "children": [ { "kind": "View", "id": "node::5", "uiId": "223456789012345678" } ] }
```

- `props` is the closed set `open` (Expression, required), `anchor` (literal string: `ref::` id of a
  component ref with a `target`), `focusScope` (literal string: `ref::` id with a `target`, only with
  `focus="first"`; the subtree a handler's `focusFirst()` descends into), `layer`, `focus`, `id` (literal
  strings), `priority` (literal integer) and, since ADR-100, `side`, `align`, `gap`, `dismissOnEscape`,
  `dismissOnOutside` and `persistent`, each a literal of its kind (closed token, number >= 0, boolean) or
  pure Expression. Since #1327 `anchorPointX`/`anchorPointY` are the two numeric halves of TSX
  `anchorPoint={{ x, y }}` (window logical px, together or not at all), numeric literal or pure Expression.
  Since #1616 also `anchorId` (non-empty string literal or Expression: stable element id of a foreign node;
  an expression retargets the live entry), literal `anchorFallback` (`"close"`/`"center"`), literal flags
  `ring`/`cutout`, and numeric literals `spotlightPadding`/`ringWidth`. All are read on entry open. `events`
  carries `onDismiss` only (no payload).
- Exactly one child, with no `condition` or `loop`, and not a `Slot`. The node has no `style`, `text`,
  `key`, `condition`, `loop`, `fallback` or `itemTemplate`; it is not the component root and not inside
  a loop template. Any violation is `TESSERA_IR_OVERLAY`.
- A component that has an `Overlay` lists the built-in service `svc::overlay_host`
  (`tessera::appfw::OverlayService`, registry id `tessera.overlay`) in `services`.
- Additive: a new node kind and no new field, so `irVersion` stays `1` (section 12) and a module
  without an `Overlay` writes the same bytes as before (`tests/golden/ir/overlay.json` is the one
  golden that has it).

## 3.8 Stage nodes (additive, ADR-126)

The `Stage` node (the declarative 3D scene element) is specified in [`ir-v1-stage.md`](ir-v1-stage.md).

## 3.9 FlowFigure nodes (additive, ADR-135)

The `FlowFigure` node (the declarative animated-flow element) is specified in [`ir-v1-flowfigure.md`](ir-v1-flowfigure.md).

## 3.1 Automation IDs

- `componentId` and `uiId` (numeric ids of a component and of a node, used by automation and
  traces) are uint64 decimal strings in JSON; `uint64_t` in C++.
- The compiler emits `generated/automation.manifest.json` mapping numeric IDs to debug paths,
  kinds, components, and source spans.
- `automationId` is optional; if set, it must equal `uiId`.
- IDs are deterministic per source/config; collisions are hard errors.
- List/grid instances use `(uiId, itemKey)`; the template keeps one `uiId`.
- Debug `id` strings remain for humans; tools use numeric IDs.
- See [`automation-ids-v1.md`](automation-ids-v1.md).

### 3.1.1 Instance key

A component instance is identified at design time by `(componentId, instanceKey)`. The `instanceKey` is the list item `key` values of the enclosing `loop` nodes, outermost first, each converted to a string, joined with `/`. It is the empty string when the instance is not inside any loop. It is computed from run-time data by the evaluator and by tools; it is not stored in the IR file. A node inside an instance is identified by `(componentId, instanceKey, nodeId)` ([`designer-protocol-v1.md`](designer-protocol-v1.md) section 3.2).

## 3.2 Custom elements

```json
{
  "kind": "CustomElement",
  "id": "node::waterfall",
  "uiId": "444444444444444444",
  "element": "Waterfall3D",
  "props": { "intensity": 0.8, "camera": "main" },
  "events": { "onSelect": "bind::on_select", "onPointer": "bind::on_pointer" },
  "children": []
}
```

- `element` is a static literal resolved against `ui/elements.json`.
- `props`/`events` are validated against the element schema; no unknown fields.
- `CustomElement` is a leaf; `children` must be empty.
- Shaders/pipeline/composition/input/test capabilities come from the element manifest, not JSX.
- No dynamic element expression and no runtime registration; the compiler generates a
  compile-time factory registry.
- See [`custom-elements-v1.md`](custom-elements-v1.md).

## 3.3 Text input nodes

```json
{
  "kind": "TextInput",
  "id": "node::email",
  "uiId": "555555555555555555",
  "props": {
    "value": { "kind": "ref", "id": "state::email" },
    "placeholder": "Email",
    "inputMode": "email",
    "autofill": "email"
  },
  "events": {
    "onChange": "bind::on_email_changed",
    "onSubmit": "bind::on_submit"
  },
  "children": []
}
```

- `TextInput`/`TextArea` are leaf intrinsics; `children` must be empty.
- Editing state/commands/IME (input method editor)/undo/clipboard are defined by
  [`text-editing-v1.md`](text-editing-v1.md).
- `value`/`defaultValue`/selection are typed; validation is a form concern.
- `secure` fields redact diagnostics/snapshots and disable clipboard by default (see
  [`platform-shell-v1.md`](platform-shell-v1.md) section 2).
- `Scroll` behavior/physics is defined by [`scroll-and-gestures-v1.md`](scroll-and-gestures-v1.md).

## 3.4 Component nodes

```json
{
  "kind": "Component",
  "id": "node::5",
  "uiId": "666666666666666666",
  "component": "comp::Row",
  "props": { "label": { "kind": "ref", "id": "item.label" } },
  "events": { "onPick": "handler::1" },
  "children": []
}
```

- `component` names another component of the project; the node is not replaced by that component's
  root, so each instance keeps its own state, effects and refs.
- `props` holds one entry per prop given in the source, as a literal or an Expression; `events`
  holds callback props. Both are validated against the referenced component's props (section 9).
- A `Component` node may carry `key`, `condition` and `loop` like any other node.
- **Children (static slot).** A component declares `{ "name": "children", "type": "children" }` in
  `props`. Only then may a `Component` node of it have a non-empty `children`; those nodes are the
  slot content. The slot content belongs to the caller: it is part of the caller's tree, takes its
  `node::` ids in the caller's pre-order, and reads the caller's state, props and loop variables,
  never the callee's. A callee places the content with a `Slot` node, a leaf with no props, style or
  events that is replaced by the instance's children at that position:

  ```json
  {
    "kind": "Slot",
    "id": "node::7",
    "uiId": "777777777777777777",
    "source": { "file": "ui/Card.tsx", "offset": 42, "length": 10, "line": 3, "column": 5, "endLine": 3, "endColumn": 15 }
  }
  ```

  A `Component` node without children renders nothing at the `Slot`. The declaration is checked:
  a `Component` node with children whose target does not declare the prop is `TESSERA_IR_SLOT`, and
  a `Slot` in a component without the prop is `TESSERA_IR_SLOT` too.
- A component has at most one `children` prop and places each slot with at most one `Slot`, never
  inside a `loop` template. A `Slot` in a component without a `children` prop is an error. The
  reference graph is acyclic: a component that reaches itself through `Component` nodes is
  `TESSERA_IR_CYCLE`.
- **Named and indexed slots, forwarding.** A prop typed `element` or `list<element>` is a named or
  indexed slot, placed by a `Slot` with `name` (and `index`) and filled by caller children with
  `slot`; a `Slot` may sit inside another component's slot content to forward it. The rules are in
  [`ir-v1-slots.md`](ir-v1-slots.md) (ADR-131).
- **Multi-root components.** A target whose `root` is a `Fragment` has no host node: its roots
  join the caller's parent at the instance's position ([`ir-v1-multi-root.md`](ir-v1-multi-root.md),
  ADR-133).
- `Component`, `Slot` and `Fragment` are additions to the node kinds in v1; all are additive, so
  `irVersion` stays `1` (section 12).

## Continued in part 2

Sections 4-14 live in [`ir-v1-expr.md`](ir-v1-expr.md); numbering is unchanged.

| Section | Topic |
|---|---|
| 4 | Expressions (including the `record` value, section 4.3) |
| 5 | Loop |
| 5.1 | ErrorBoundary |
| 5.2 | Suspense |
| 6 | Binding |
| 7 | Stylesheet references |
| 8 | Source spans |
| 9 | Validation (including the record diagnostics and the writer/validator coverage table) |
| 10 | Codegen mapping |
| 11 | Determinism |
| 12 | Versioning |
| 13 | Example: Counter |
| 14 | Open questions |
