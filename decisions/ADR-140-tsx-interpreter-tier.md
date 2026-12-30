# ADR-140: A TSX interpreter tier: the evaluator becomes an opt-in production runtime that runs a superset of the compiled TSX subset, hosts compiled components, and serves generative UI, server widgets, plugins and hot reload under two trust profiles

- Status: Accepted
- Date: 2026-12-15
- Area: compiler
- Issues: #1796, #1797, #1798, #1802
- Amends: ADR-024, ADR-122
- Evidence: Accepted (owner, 2026-12-15); sections 1, 2 and 5 are implemented (#1796, #1802) in [evaluator.cpp](../src/compiler/eval/src/evaluator.cpp) and [eval_bench.cpp](../tools/poc/genui_spike/eval_bench.cpp); sections 3.1 and 3.2 are implemented (#1797); section 3.3 is implemented (#1798) in [interpreter-stdlib-v1.md](../docs/specs/interpreter-stdlib-v1.md) and `src/compiler/eval/src/stdlib_*.cpp` / `evaluator_stdlib*.cpp` (destructuring covers component `const` patterns and arrow/function parameter patterns, including object and array patterns in inline handlers; interpreted-tier object literals support multiple and interior spreads, each merged at its source position); section 7 item 4 exists as an app's developer binary ([dev-tool.md](../docs/guides/dev-tool.md)), which interprets every screen over the app's own services rather than swapping single components inside the compiled build; the rest of sections 3-8 is pending.
- Related: [ADR-122](ADR-122-generative-ui-sandbox.md) (generative UI; amended by section 9),
  [ADR-024](ADR-024-native-first-boundaries.md) (native-first boundaries; items 1 and 2 amended by
  section 9), [ADR-082](ADR-082-add-on-packages-and-extension-api.md) (add-ons; tier 3 UI slots),
  [ADR-012](ADR-012-static-linking.md) (static linking; no native plugin ABI),
  [ADR-040](ADR-040-generated-base-and-developer-class.md) (generated base),
  [ADR-050](ADR-050/README.md) (services), [ADR-065](ADR-065-custom-hooks-by-compile-time-inlining.md)
  (custom hooks), [ADR-087](ADR-087-dormant-subtrees-and-windowing.md) (dormancy),
  [ADR-090](ADR-090-no-imperative-animation-apis.md) (no imperative animation),
  [ADR-124](ADR-124-promise-style-handler-apis.md) (promise-style handlers),
  [`ir-v1.md`](../docs/specs/ir-v1.md) (the differential property),
  [`jsx-subset-v1.md`](../docs/specs/jsx-subset-v1.md),
  [`compiler-wasm.md`](../docs/design/compiler-wasm.md) section 7 (the evaluator pipeline),
  [`genui-spike.md`](../docs/design/genui-spike.md) (measurements),
  [`appfw-vs-gpui.md`](../docs/design/appfw-vs-gpui.md)
- Terms: **compiled tier** = TSX lowered to IR and generated as C++. **Interpreted tier** = TSX
  lowered to IR and run by the evaluator in the running app. **Dynamic feature** = a language or
  library feature the interpreted tier accepts and the compiled tier does not. **Host** = the app
  object that owns interpreted units (`GenUiHost` of ADR-122 is one). **Unit** = one interpreted
  source with its imports, compiled to shared immutable IR.
- History: Accepted (owner, 2026-12-15). Previously proposed (owner decisions recorded 2026-12-15; owner review pending). The evaluator, the in-process pipeline and the sandbox prototype of [ADR-122](ADR-122-generative-ui-sandbox.md) exist; sections 1, 2 and 5 are implemented (#1796, #1802), and sections 3.1 and 3.2 (#1797); everything else in sections 3 to 8 that goes beyond them is not implemented.

## Context

Tessera compiles TSX to C++: native performance, static types, no JavaScript runtime. What a
compiled UI cannot do is take UI that did not exist at build time: a model writing an interface
while it answers, a server shipping a new screen without an app release, a third party adding a
widget, a developer seeing an edit without a C++ rebuild.

The parts for that exist. `src/compiler/eval` runs IR without generating C++ (the preview path
`parse -> analyze -> lower -> evaluator -> scene` of `compiler-wasm.md` section 7), and the ADR-122
spike (`genui-spike.md`) ran it in a native app: 0.8 to 4.9 ms from text to scene for 20 to 285
lines, 154 of 155 `tessera-ui` components, a service broker, async effects, caches, budgets and a
hostile-input corpus, at +6.8 MB of binary, which the owner accepted for an opt-in feature.

Two things hold it back. ADR-122 decision 2 made **the compiled subset the sandbox**, so the
evaluator may run nothing the compiled tier cannot; every gap the spike listed (object literals,
`join`/`Math`, dynamic style, nested list templates, function values) is a subset rule, not an
evaluator limit. And ADR-024 items 1 and 2 say there is no interpreter and no scripting runtime in
production.

The owner's direction (2026-12-15): upgrade the evaluator and **accept wider coverage than the
compiled tier**, support as much TSX syntax, library and behavior as possible **without a
JavaScript engine** (no compiling to JavaScript, no embedded JS VM), and treat a natively compiled
UI that can also interpret arbitrary interactive UI as a core advantage over frameworks such as
gpui, which have no such tier.

## Decision

### 0. C++ is the runtime of both tiers; TSX to C++ stays the primary path

The compiled tier (TSX to IR to generated C++) is unchanged and remains how an app's own UI ships.
The interpreted tier is not a second runtime: the evaluator is C++ inside the same process, and it
drives the **same** C++ runtime the generated code drives — the scene graph, stylesheet engine,
layout, animation runtime, input dispatch, renderer, services, async runtime and component model
(lifecycle, effect order, keyed reconcile, dormancy). The only difference between the tiers is who
issues the calls into that runtime: generated code, or the evaluator walking IR. Behavior is
therefore shared by construction, not by imitation: a component, a style rule, an animation or a
service behaves the same whichever tier created it, and an interpreted unit and compiled components
live in one tree (section 4).

### 1. One language, two tiers: the interpreted tier is a superset (owner decision 1)

The compiled and interpreted tiers share the parser, analyzer, rules and IR. Every rule of
`jsx-subset-v1` keeps its meaning in both tiers, and for that common part the differential property
of `ir-v1.md` (the evaluator and the generated C++ produce the same tree) stays a test contract.

The tiers differ only in **which constructs they accept**, never in what an accepted construct
does. A **dynamic feature** is accepted by the analyzer with the unit's tier set to `interpreted`. In the
compiled tier the same construct is a diagnostic naming the feature and saying "interpreted tier
only" (one code family, `TESSERA_TIER_DYNAMIC_*`), never a silent difference. The IR records the
features a unit uses (an additive `dynamicFeatures` list), so a tool can tell which tier a source
needs. A source written for the compiled tier runs unchanged in the interpreted tier. The interpreted tier
is a ceiling, not a fork: when a dynamic feature gains a compiled lowering, it moves into the common
part and the differential property covers it from then on.

### 2. Value model: typed, plus a dynamic JSON value (owner decision 2)

TypeScript types stay checked; a unit with a type error does not run. The evaluator's `Value`
(null, bool, int, double, string, list, record) gains:

- **`unknown` / JSON values** for data from outside (a model, a service, `JSON.parse`): a tree of
  null, bool, number, string, array and object. Reading it requires narrowing (`typeof`, `in`,
  `Array.isArray`, a user-written type guard, or a checked cast to a declared type that fails as a
  value, not a crash).
- **maps** (`Record<string, T>`, `Map<K, V>`) and **tuples**.
- **function values** (section 3).

There are no classes, prototypes, `this` binding, getters/setters, `eval`, `with`, `Proxy` or
symbols. Values are immutable or copy-on-write; there are no reference cycles, so reference counting
is complete and no tracing collector is needed.

### 3. Dynamic features accepted in the interpreted tier (owner decision 3)

1. **Function values and closures:** local helper functions, arrow functions stored and passed as
   values, render props, callbacks through props, higher-order components. A closure captures the
   values of the render that created it, as in React; a setter it calls updates the state cell, and
   the functional form (`setX(x => x + 1)`) reads the current value.
2. **Dynamic components:** `<C />` where `C` is computed at run time; components declared inside a
   unit at run time; recursive components (bounded by the depth budget).
3. **A broad standard library:** `Array` (the ES2023 non-mutating set plus `push`/`sort` on local
   copies), `String`, `Math`, `Number`, `JSON.parse`/`stringify`, `Object.keys`/`values`/`entries`/
   `fromEntries`, full destructuring and spread, optional chaining, template literals, `Intl` number
   and date formatting through the app's locale service, and `Date` over the **injected clock**
   (deterministic under the manual clock). `Math.random` comes from a seeded source the host
   provides.
4. **Run-time CSS and modules:** a unit may carry stylesheet text, compiled by the same stylesheet
   engine at load and scoped to the unit's subtree; units may `import` other units the host can
   resolve (same origin and profile), with the import graph checked before anything runs.

Still excluded in both tiers: imperative timing and animation APIs (ADR-090), DOM and browser
globals outside the ADR-110 substitutes, `fetch` outside the network rules of ADR-124 and the
profile (section 6), and any way to reach native code that the host did not register.

### 4. Hybrid: interpreted UI instantiates compiled components (owner decision 4)

The evaluator does not interpret a component that the app has compiled. A **component registry**
maps a component name (and package version) to a compiled C++ component with a typed prop
description generated from its TSX. An interpreted `<Button variant="primary" onClick={...} />`
creates the compiled `Button`; props are converted at the boundary once per update (value structs,
no per-frame conversion), and callbacks from the compiled component re-enter the evaluator as
handler calls. The registry is generated at build time for every component the app links
(`tessera-ui` by default) and is the allow list of the untrusted profile (section 6). Only the
glue a unit writes is interpreted, so a generated screen built from library components runs at
close to native speed.

A component neither registered nor present as a source is an error, not a silent fallback. A unit
may still declare its own components (section 3); those are interpreted.

### 5. Engine: extend the tree-walking evaluator; a bytecode VM when measured (owner decision 7)

The interpreted tier extends the existing IR evaluator. A bytecode VM is introduced only when a
benchmark shows the evaluator over budget for real units. The threshold is recorded with the
first measurement: handler and update cost per frame against the 120 Hz frame budget on the
reference corpus (the spike fixtures plus model-written samples). The evaluator stays
allocation-bounded per update and budgeted (steps, value bytes, depth: the `Evaluator::Budget` of
the spike becomes a contract).

### 5.1 Evidence and the bytecode-VM threshold (2026-12-18, issue #1802)

Measured on Linux x86-64, GCC 15.2, Release (`-O3`), `taskset -c 3`, median of 200 runs; allocations
are exact heap allocations from a replaced global `operator new` after one warm-up (one update,
then one handler run). Reproduce:

```bash
cmake --preset release -B build-rel
cmake --build build-rel -j 4 --target genui_eval_bench
taskset -c 3 build-rel/tools/poc/genui_spike/genui_eval_bench 200
```

Reference corpus: the three genui-spike fixtures plus two deterministic samples added with the
benchmark — `model_written` (a model-style triage board with typed records in state, derived
filter/map lists and handlers) and `server_widget` (a server-shipped service-health widget with
derived lists, meters and actions), all under `tools/poc/genui_spike/fixtures/`. **Update** is one
`Instance::build()` (evaluator-driven scene evaluation, scene build and layout) reported as build +
layout; **handler** is one `Evaluator::run()` of the unit's representative handler (the one with the
most budget steps, then actions) against the built scope under the budget contract; **frame** is
the update total plus that handler, compared with the 120 Hz frame budget (8,333.33 us).

| source | lines | scene nodes | IR nodes | update build us | update layout us | update total us | update allocs / bytes | handlers | worst handler (steps) | handler us | handler allocs / bytes | frame us | % of 120 Hz |
|---|---|---|---|---|---|---|---|---|---|---|---|---|---|
| card | 23 | 20 | 25 | 37.82 | 165.23 | 206.49 | 486 / 55,075 | 1 | handler::1 (1) | 0.10 | 0 / 0 | 206.59 | 2.48% |
| form | 105 | 126 | 109 | 248.32 | 671.22 | 921.13 | 2,432 / 251,726 | 8 | handler::13 (2) | 0.24 | 0 / 0 | 921.37 | 11.06% |
| dashboard | 284 | 243 | 335 | 424.61 | 1,304.08 | 1,725.11 | 4,544 / 2,574,606 | 9 | handler::1 (1) | 0.08 | 0 / 0 | 1,725.19 | 20.70% |
| model_written | 61 | 62 | 43 | 126.08 | 368.62 | 492.52 | 1,419 / 143,585 | 5 | handler::4 (6) | 1.98 | 34 / 3,760 | 494.50 | 5.93% |
| server_widget | 52 | 84 | 43 | 185.96 | 474.69 | 655.59 | 1,711 / 188,560 | 2 | handler::1 (1) | 0.25 | 0 / 0 | 655.84 | 7.87% |

Allocation counts are byte-for-byte reproducible across runs; timings varied about ±10% run to run
on the shared host. Simple state-setter handlers allocate nothing; the list-filter handler of
`model_written` is the only one that allocates (34 allocations, 3,760 bytes per run). Update
allocations are dominated by scene build and layout and are flat per rebuild (no per-update growth).

**Threshold (recorded with this first measurement).** The tree-walking evaluator stays, and a
bytecode VM is proposed only when a reference-corpus unit's frame — one handler run plus one
update (rebuild and layout) — exceeds the 120 Hz frame budget of 8,333 us; the benchmark prints
`vm_required=yes` at that point (`genui_eval_bench`). The worst unit today is `dashboard` at
1,725 us (20.7% of the frame), 4.8x inside budget, and the heaviest handler is 2 us; **no bytecode
VM is required** for the interpreted tier at this corpus and budget. The evaluator-side gap to the
threshold is recorded so a future unit over budget is the trigger to revisit section 5.

### 6. Two trust profiles (owner decision 6)

| | Untrusted (model output, third-party plugins) | Trusted (the app's own TSX: dev hot reload, signed server widgets) |
|---|---|---|
| Components | registry allow list, narrowable per host | every registered component and the unit's own |
| Services | capability broker with grants, rate limits, confirmation (ADR-122 decision 5) | the app's services directly, by manifest type |
| Network, URLs | denied unless granted per origin | the app's network policy |
| Run-time CSS | scoped, no `@import`, no external URLs | scoped |
| Budgets | strict (source size, nodes, depth, steps, update rate) | loose, still bounded |
| Origin | any | the dev server, or a source whose signature verifies against a key the app ships |

A unit's profile is fixed when the host loads it and never widens at run time. A failure in either
profile is a diagnostic to the host; the previous tree stays.

### 7. Hosts (owner decision 5)

The interpreted tier is one runtime with four hosts, each a thin policy layer:

1. **Generative UI** (`GenUiHost`, ADR-122): untrusted; streaming by keyed reconcile; sandbox
   lifetime, compile cache and state cache as ADR-122 decisions 6, 8 and 9.
2. **Server widgets**: trusted when signed; fetched and cached by version; a widget that fails to
   load or verify falls back to the compiled placeholder the app declares.
3. **Plugins and scripting**: untrusted; UI contributed into declared slots (the slot model of
   ADR-082 section 6.1), data and actions through granted services. This is the UI half of the
   ADR-082 tier-3 question; native code plugins stay excluded (ADR-012).
4. **Dev hot reload**: trusted, debug builds; a changed TSX file is re-lowered and the affected
   instances re-evaluated in the running native app, keeping state where the component's hook
   layout is unchanged; the compiled build remains the release artifact.

### 8. Opt-in and size

The interpreted tier is a separate link target. An app that does not use it links none of it and
keeps ADR-024's guarantees unchanged. The front end is trimmed for the runtime (no codegen, no
project walk), the cost is reported by the size check, and the owner's acceptance of +6.8 MB
(2026-12-09) is the ceiling until a measurement moves it.

### 9. Amendments

- **ADR-024 items 1 and 2** gain one exception: an app that opts into the interpreted tier carries
  an IR evaluator in production. It is not a JavaScript, React or general scripting runtime: it runs
  only TSX checked by Tessera's own front end, on Tessera's value model, inside a host's profile.
  Apps that do not opt in are unchanged.
- **ADR-122 decision 2** ("the subset is the first sandbox") is replaced by section 6's untrusted
  profile over the superset of section 3; decision 7 (package resolution) is replaced by section 4
  for compiled components; decision 10's spike is done (`genui-spike.md`). Its other decisions stand.

## Consequences

- Positive: one language covers native screens and run-time UI; generated, downloaded and plugin UI
  reuse compiled components; developers get hot reload without giving up the compiled release;
  React code that the compiled tier rejects (render props, HOCs, dynamic components) has a tier
  where it runs.
- Negative: two tiers accept different sets of constructs; every dynamic feature needs a precise
  diagnostic in the compiled tier and documentation of where it runs. (Behavior is not split: both
  tiers drive the one C++ runtime, section 0.) The evaluator becomes a
  production runtime with a security surface (untrusted text, run-time CSS, imports) that needs
  fuzzing, budgets and a cryptographic cache key before release.
- Risk: the superset grows toward a JavaScript engine. Section 2's exclusions (no classes,
  prototypes, `this`, cycles) are the line; crossing it needs a new ADR.

## Alternatives considered

- **Embed a JavaScript engine (QuickJS, Hermes, V8) and compile TSX to JavaScript**: rejected by the
  owner. A second runtime and object model beside the native one, a bridge on every component
  boundary, and none of the type checking or compiled-component reuse.
- **Keep the interpreted tier equal to the compiled subset (ADR-122 as written)**: keeps one
  behavior, but leaves out exactly what run-time UI needs (function values, dynamic components, JSON
  data); rejected by the owner.
- **A separate dynamic interpreter over the AST**: more freedom, but a second language with its own
  rules; the shared front end and IR are what let a compiled screen and an interpreted one agree.
- **A JSON UI spec**: rejected in ADR-122; a second catalog the model and developers must learn.
- **A bytecode VM from the start**: unmeasured cost; the tree-walking evaluator met the spike's
  timings, so the VM waits for a measurement that needs it.

## Follow-up

- Issues: #1796 tier mechanism and value model (sections 1, 2 — implemented); #1797 function values and dynamic
  components (sections 3.1, 3.2 — implemented; function values, JSX values and dynamic components reuse
  `TESSERA_JSX_SUBSET_FUNCTION_VALUE` as the compiled-tier diagnostic, while recursive components keep
  the compiled `TESSERA_IR_CYCLE` error and gain `recursive-component` in `dynamicFeatures`); #1798 standard library (section 3.3 — implemented; spec in `docs/specs/interpreter-stdlib-v1.md`, canonical Call names allowlisted, `stdlib` dynamic feature, tests `interpreter_stdlib_eval`/`interpreter_stdlib_host`/`interpreter_stdlib_tsx`); #1799 run-time CSS and
  modules (section 3.4 — implemented); #1800 compiled-component registry (section 4 — implemented;
  the generated registry is the untrusted allow list, the boundary converts props once per update
  and callbacks re-enter the evaluator, `docs/design/genui-spike.md` section 10.2); #1801 trust profiles and
  the four hosts (sections 6, 7 — the profiles are one fixed matrix with budget ceilings and named
  `GENUI_SERVICE_*` denials (`genui_spike_trust`), and debug-build hot reload re-lowers a changed
  source, keeping state across a text edit and resetting it across a hook-layout change
  (`genui_hot_reload.*`, compiled out of release builds); the other three hosts remain); #1802 evaluator benchmark and the bytecode threshold (section 5 —
  implemented, evidence in section 5.1).
- `jsx-subset-v1.md`: a "tiers" section listing the dynamic features and the `TESSERA_TIER_DYNAMIC_*`
  codes; `ir-v1.md`: `dynamicFeatures`.
- ADR-024 and ADR-122 get a status-line note pointing here.
