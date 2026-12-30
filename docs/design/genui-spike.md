# Generative UI spike: evaluating model-written TSX in process

- Status: spike result (issue [#1566](https://github.com/thnak/Tessera/issues/1566); decisions in
  ADR-122, proposed on branch `docs/adr-122-generative-ui`, PR #1567)
- Code: `tools/poc/genui_spike/` (prototype, benchmark, size fixtures), `tests/unit/genui_spike_*.cpp`
- Reproduce: [section 12](#12-reproduce)

ADR-122 proposes a `GenUi` component that takes TSX text a model wrote, checks it, lowers it to IR and
evaluates it into a scene subtree inside the running app, with no C++ compile. This note answers the
spike's seven questions with measurements and a prototype. Nothing here changes the TSX subset or the IR
specs; the only change outside the prototype is two small, additive behavior changes listed in
[section 9](#9-changes-outside-the-prototype).

## 1. Summary and recommendation

| # | Question | Answer | Verdict |
|---|---|---|---|
| 1 | Pipeline in process | Text to scene tree works natively and is byte-identical to the `scene_preview` document. Median **0.8 ms** (20-line card), **2.9 ms** (105-line form), **4.9 ms** (285-line dashboard), of which parse, analyze and lower are 65 to 75 percent | go |
| 2 | Size | The front end is **+5.7 MB** stripped, the evaluator and scene build only **+1.0 MB** more (**+6.8 MB** total, 2.4 MB baseline). The Wasm preview module is **4.19 MB** raw, **1.51 MB gzip** (the existing preview module already carries the front end, so there is no delta to pay in the browser) | go with changes (slim the front end; owner decision 2026-12-09: **+6.8 MB is accepted for an opt-in genui**) |
| 3 | tessera-ui coverage | **154 of 155** components evaluate to a scene (127 before a one-line scene-build fix). The package resolves through a `PackageRoot` over embedded sources; the whole package pre-lowered would hold **44.6 MB**, so embed sources and lower per source | go |
| 4 | Service channel | The incoming path **already existed** as a convention (the scene build keeps any `obs::` value the scope holds); the spike adds the frame-boundary publisher and a broker with a grant, a per-frame budget and a call log. A handler cannot await, so a call's **result reaches TSX through `const r = await svc.m(args)` in a `useAsyncEffect`** (already in the spec, section 12.2): the sandbox now runs those lowered `Await` actions, with `try`/`catch`, `await sleep` as a step boundary and dependency cancellation | go |
| 5 | Caches | Waking from the caches skips parse, analyze and lower: **2.6x to 2.9x** faster than a full recompile, and the same tree. The remaining cost is scene build and layout (**0.23 to 1.5 ms**). Per instance: **0.8 to 13 KB** of state, **9 to 135 KB** of scene, **111 to 580 KB** of IR shared across instances | go |
| 6 | Limits and untrusted input | Source, token, nesting and component limits already exist in the parser. Two unbounded cases were found and fixed (a handler that doubles a value, a nested handler loop). 900 mutated sources, a policy corpus and recursion all answer with a diagnostic. A wall-clock limit inside a stage is **not possible** without evaluator cooperation | go with changes |
| 7 | Evaluator gaps | Of the five items in the issue: payload callbacks for inputs work in the preview session and for scalars in the spike, **dynamic inline style is silently ignored**, `CustomElement` and virtual collections are rejected or unsupported, nested list templates are unsupported. Three more gaps matter more to a model: object literals, array indexing and `join`/`Math.max` | go with changes |

**Overall: go.** The TSX route is viable with the existing front end and evaluator. Before a first slice
ships, four things have to change: the size of the front end, the evaluator gaps that a model hits in its
first ten attempts (object literals, `.join`, dynamic style), a text-input event path in the sandbox, and
a wake path that rebuilds only the part of the tree that changed (section 7).

## 2. What was built

A prototype under `tools/poc/genui_spike/`, about 2,500 lines of C++ (sources, headers, the benchmark), no new dependency:

| File | Role |
|---|---|
| `genui_compile.*` | `compile(source, package, options)`: size check, parse, policy (imports, components, URLs), expansion, analyze, lower with a `PackageRoot`, identity. One `Diagnostic` on any failure. Result `CompiledUnit` is immutable IR, shared |
| `genui_instance.*` | `Instance`: a scope, a scene tree built from the shared IR (`build_scene`, style, layout), a scripted click, a state capture and restore, `publish` for the service channel. A failed rebuild keeps the previous tree |
| `genui_service.*` | `ServiceBroker`: the `callService` sink, grant and per-frame call budget, a call log, and the frame-boundary publisher of observables |
| `genui_effects.cpp` | the async effect runner: starts a `useAsyncEffect` whose dependencies changed, awaits a service call through the channel, binds the result to a local, `try`/`catch`/`finally`, `await sleep` as a step boundary resumed by `advance`, cancellation on a changed dependency |
| (analyzer) | the explicit-network policy: a `fetch` nothing consumes is the analyzer's `TESSERA_JSX_ASYNC_UNCONSUMED` (ADR-124 decision 13), which the sandbox reports as `GENUI_NETWORK_UNCONSUMED` |
| `genui_cache.*` | `CompileCache` (SHA-256 of the source, stylesheet and importable graph to shared IR, bounded by bytes, LRU), `StateCache` (per instance, keyed by the same hash), and `Host::wake`/`sleep` |
| `genui_css.*` | the unit stylesheet: the untrusted profile's `@import`/external-URL refusal, then `prepare_stylesheet` in the existing engine (`GENUI_CSS_IMPORT_DENIED`, `GENUI_CSS_URL_DENIED`) |
| `genui_fixtures.*`, `genui_gaps.hpp` | the three measured sources, the generated usage of every tessera-ui component, the gap table |
| `bench_main.cpp` | the measurements of this note (never run by ctest) |
| `size/` | three link fixtures for the size question |

The pipeline reuses the preview's own stages: `scene_build`, `layout_scene`, `prepare_preview_sheets`,
`PreparedPreviewSheets::resolve`. It differs from `prepare_scene` in three places that a host needs:
a `PackageRoot` for `tessera-ui`, an import and URL policy, and an instance whose scope survives a
rebuild and can be captured. `genui_spike_tests` checks that for a source with no package import its
snapshot equals `scene_preview_document` byte for byte.

There is no generated C++ in these tests on purpose: the sandbox exists so that nothing is compiled, so
the tests run the real front end and evaluator rather than the `TestApp` path.

## 3. Pipeline and timings (question 1)

Native Release build, gcc 15.2, `-O3`, one pinned core of a shared 28-core box, median of 200 runs,
microseconds. The source is a string; the host stylesheet is the preview's built-in one (a second table
adds the tessera-ui sheets). Package files are the tessera-ui files the source reaches, parsed and
analysed on every compile.

| Source | Lines | Package files | Scene nodes | parse | analyze | pkg parse | pkg analyze | lower | identity | build | layout | **total** |
|---|---|---|---|---|---|---|---|---|---|---|---|---|
| card | 23 | 4 | 19 | 75 | 26 | 200 | 66 | 166 | 44 | 47 | 186 | **820** |
| form (state) | 105 | 14 | 121 | 291 | 76 | 826 | 228 | 533 | 146 | 199 | 555 | **2,864** |
| dashboard | 285 | 25 | 242 | 575 | 133 | 1,082 | 302 | 812 | 425 | 340 | 1,234 | **4,914** |

With the tessera-ui stylesheets (81 files, 152 KB of CSS) compiled once at host level, the totals are
**729, 3,291 and 5,309 us**: the larger sheet set does not change the order of magnitude. The sheet itself
is prepared once per host, never per message.

What the numbers say:

- A 20-line card is under a millisecond, a 300-line dashboard about 5 ms: one frame of budget at
  60 Hz, paid once when the source completes, not per frame.
- **Parsing and analysing the package files costs more than the model's own text** (pkg parse plus pkg
  analyze is 28 percent of the dashboard, parse plus analyze of the user source 14 percent). The
  package is recompiled for every source that imports it. This is what the compile cache removes and
  what pre-lowered package IR would also remove (section 5).
- Lowering is the next cost (17 to 20 percent), then layout (19 to 25 percent). Layout does not shrink
  with caching.
- Identity assignment is 5 to 9 percent: it hashes every node and is cheap per node but not free.

## 4. Size (question 2)

Three executables, built Release, `-ffunction-sections -fdata-sections`, `-Wl,--gc-sections`, gcc 15.2,
statically linked libstdc++. The baseline is an app that already links what a host of generated UI has:
scene graph, stylesheet engine, old engine layout, text, the snapshot walk; no TSX front end.

| Binary | .text | stripped total | gzip of stripped | delta stripped |
|---|---|---|---|---|
| baseline (runtime only) | 2.00 MB | 2,370,848 | 1.01 MB | |
| + front end (parse, analyze, lower, identity) | 7.05 MB | 8,088,864 | 3.54 MB | +5.72 MB |
| + evaluator, scene build, instance, caches, broker | 7.98 MB | 9,137,536 | 4.03 MB | **+6.77 MB** |

Where the front end's 5.7 MB lives (input sections of the link map, after gc):

| Library | .text |
|---|---|
| `tessera_jsx_frontend` (lexer, parser, ASTs, subset checks) | 1.88 MB |
| `tessera_lowering_core` (lowering, the optimize stage) | 1.71 MB |
| `tessera_ir` (IR model, JSON writer, validator, optimizer passes) | 0.72 MB |
| `tessera_react_rules` (analyzer rules) | 0.50 MB |
| `tessera_css_module`, `tessera_library_components`, `tessera_ir_ids` | 0.23 MB |
| evaluator `tessera_ir_eval` | 0.18 MB |
| scene build glue `tessera_scene_preview` | 0.21 MB |
| stylesheet engine growth (media, prepare) | 0.24 MB |

The IR validator, the JSON writer and the optimizer passes (about 1 MB between `tessera_ir` and the
optimize stage of lowering) are build-tool code that an in-process sandbox does not need.

Wasm: `tessera_scene_preview.wasm` (Emscripten 7.0.0, Release, the module the studio already ships: parse, analyze, lower, evaluate, layout, snapshot) is 4,192,249 bytes, 1,511,770 gzip. A sandbox in a Wasm app adds only the host glue (about 0.2 MB of native text in the table above), so the Wasm question is the cost of the front end that the preview already pays, not a new one. The same module run under Node, medians of 100 stagings plus one `tessera_scene_json` each (this includes the preview's own sheet preparation and the JSON text of the snapshot, so it is not comparable stage by stage): counter 2.1 ms, card 4.0 ms, form 13.2 ms, dashboard 21.7 ms, which is **4 to 5 times the native median**. The timings are for a relative import of staged package files, since the module has no `PackageRoot` (section 5). A WebGPU or canvas module links the same stack and is larger; its budget is in `tools/web_budgets.json`.

**Verdict: go with changes.** +6.8 MB stripped (+3 MB gzip) is acceptable for a desktop app that offers
generative UI and is not acceptable for every app by default. The change that matters: make the
sandbox a separately linked, opt-in module (a static library an app links only when it uses `GenUi`,
which the CMake model already allows; the owner accepted the +6.8 MB for an app that opts in, 2026-12-09) and cut the IR validator, JSON writer and optimizer out of the
in-process path (about 1 MB). A tessera-ui source copy of 405 KB (99 KB gzip) is the only embedded
asset; the 81 stylesheets are 152 KB and a host with the library already ships them.

## 5. tessera-ui coverage and package resolution (question 3)

**Resolution.** The front end resolves a bare specifier through a `PackageRoot` (`lower_project`, ADR-014):
`from "tessera-ui/Button"` becomes `packages/tessera-ui/Button`. The bundled registry (ADR-140
section 4) holds the linked components, keyed by name and package version, and now carries more than
`Field` and `Form` (section 10.2). A bare `tessera-ui` import therefore resolves in the preview too;
a project that stages the package files still lowers them through `lower_project`, and the sandbox's
trusted profile does the same. In the **untrusted** profile the sandbox does not read a package
source at all: its imports resolve from the registry. The sandbox's own walk still does import
discovery over relative paths and the package prefix, demand driven (a file is parsed only when an
import reaches it), and passes the root to the lowering.

**Coverage.** For every one of the 159 files in `packages/tessera-ui` the test writes a minimal usage from
the component's props type (required props only, callbacks as setters, children as a `Text`), then
compiles and builds it. `genui_coverage_expected.txt` pins each outcome.

| Outcome | Components |
|---|---|
| evaluates to a scene | **154 of 155** that declare a props type (4 files declare none and are helpers) |
| fails | `BannerCalendar`: `TESSERA_SCENE_UNSUPPORTED`, a null where a condition needs a bool (an optional prop with no default read in a condition) |

**Before a fix, 127 of 155 evaluated.** The 28 failures were one cause: a state initializer that reads a
prop (`useState(defaultChecked)`, the uncontrolled-input pattern of Checkbox, Switch, TextField,
Select, DatePicker, Range, Rating and 20 more) was evaluated with an empty scope, so
`prop::defaultChecked is not in scope`. The callee's props are already in the scope when the initializer
runs; evaluating it there fixes all 28 (one line in `scene_build.cpp`, section 9). This is the single
most valuable evaluator fix for generated UI: every form control a model writes uses it.

**Embedded sources or pre-lowered IR** (heap bytes measured with `mallinfo2`, median times above):

| | Embedded TSX, lowered per source | Whole package pre-lowered |
|---|---|---|
| resident | 405 KB of text (99 KB gzip) | **44.6 MB** of IR (162 components, 275 KB each) |
| one-time cost | none | 57 ms to parse, analyze and lower 159 files |
| per source | the files the source reaches: 111 KB (4 files), 305 KB (14), 580 KB (25) of IR | none, if IR could be linked |
| IR on disk | | 67.7 MB of IR JSON |
| blocker | none | the IR has a JSON writer and no reader; the lowering resolves imports at lowering time and cannot take pre-lowered callees |

Pre-lowered IR is **not viable as a whole**: the IR is heavy (a std::map of expressions per node), and the
lowering would need a link step it does not have. The demand-driven walk plus the compile cache
(section 7) gets the same effect: a component's IR is paid for by the sources that use it, once per
distinct source.

## 6. Service channel (question 4)

What exists: the evaluator models the **outgoing** side. `Evaluator::set_service_call_sink` receives the
target, the method and the evaluated arguments; the sink returns `void`. the preview session publishes a
resource's status and a **scalar** `data` for a `useResource`. For the **incoming** side there is no
publisher, but there is a path: the scene build seeds `obs::<name>` for every observable the scope
does not already hold (a store observable from its initial record, any other from the zero value of its
type) and never overwrites one that is present. A value placed in the scope before a build is therefore
read by the build, including a `list<Record>`.

What the spike adds, with no change to the evaluator's behavior:

| Piece | Behavior |
|---|---|
| `Instance::publish(id, Value)` | stores a plain `Value` under `obs::x`, marks the instance dirty when it changed |
| `Instance::flush()` | rebuilds the tree when dirty; the evaluator stays pure and reads its scope |
| `ServiceChannel::sync` | runs at a frame boundary (after a handler, before a rebuild, and from the host) |
| `ServiceBroker` | maps the IR's `svc::` id to the registered service by the manifest id, publishes every observable whose version moved, refuses a method that is not granted, spends a per-frame call budget, logs every call with the instance id |
| `HostService` | `read(member)`, `version(member)`, `call(method, args)` over `Value` (numbers, strings, bools, lists, records) |

`genui_spike_service_tests` proves: a list of records pushed by the host re-evaluates `{items.map(...)}`
and the count (a push of an equal value does not mark the instance dirty); a handler calls a granted
method and the call reaches the broker with the interface, the method, the evaluated arguments and the
instance id; the service's result is recorded and the **result comes back as the service's next
observable value** (the new row and the new count); a method outside the grant is a compile diagnostic
(`TESSERA_REACT_SERVICE_METHOD`) and, if the grant is narrower than the manifest, a refused call at
run time; a service nobody registered is refused; the last published value rides in the cached state, so
a woken instance shows its data before any service answers (stale while revalidate).

### 6.1 The result path (provisional until the promise-handler ADR)

The owner wants a call's result to reach TSX, to leave room for the language to grow, under the rules
that exist: handlers have no `await`, and `async`/`await` are accepted only inside `useAsyncEffect`
(jsx-subset-v1-jsx.md section 12.2, ADR-104); ADR-075 decided the `.then`/`.catch` chain is the V1
`fetch` surface. The smallest path that fits is the one the spec already has:

```tsx
useAsyncEffect(async () => {
  try {
    const t = await ledger.totalFor(customer);   // a manifest method declared "async": true
    setTotal(t);
  } catch (e) {
    setStatus(e);                                // e is the error text, a string
  }
}, [customer]);
```

**Provisional.** The owner wants `.then`/`.catch`/`try` and similar handler forms only through an ADR that
states what Tessera manages; that ADR is being written. Nothing here invents that surface: the path below
uses only forms the spec has today (`useAsyncEffect` with `await`, ADR-104) and sits behind one seam
(`ServiceChannel::request` plus `genui_effects.cpp`), so it can be rewired when the ADR lands. The
`.then` chain on a service call (the ADR-075 `fetch` surface) is not implemented: no analyzer or
lowering form exists for it.

Lifetime rules the prototype applies, from ADR-021 and ADR-104: the continuation is owned by the
component (its task scope), so a changed dependency and unmount (`Instance::cancel_effects`, also the
destructor) cancel it and a cancelled run never reaches its next setter; a continuation runs at a frame
boundary (after a build, or on `advance`), never inside a handler; every awaited call spends the same
per-frame budget as a handler's call and is logged.

A handler starts the work by changing state (`setCustomer("Ada")`); the effect depends on that state, so
it re-runs, awaits the call, and sets state from the result. No language change: the front end already
lowers this to `Await` actions (`method` `call`, `callee`, `args`, `result`, `result_type`) and a `Try`;
only the evaluator treats them as no-ops. The sandbox runs them (`genui_effects.cpp`):

| Piece | Behavior |
|---|---|
| start | after a build, every async effect whose dependency values differ from its last run (all on the first build) starts; a changed dependency cancels the run in flight, so a cancelled run never reaches its next setter |
| `await svc.m(args)` | the arguments are evaluated, then `ServiceChannel::request` answers: the broker applies the grant, the per-frame call budget and the call log, exactly as for a handler's call, and returns the host service's `Value` or the refusal or error text |
| the result | bound to the effect's local (`t`), readable by the later actions, removed when the run ends |
| `try`/`catch`/`finally` | a refusal, a budget refusal and a service error are caught with `e` as the text; an error nothing catches ends the run and is kept in `Instance::effect_failures`, never thrown into the frame |
| `await sleep(ms)` | a step boundary at the top level: the run is suspended and `Instance::advance(ms)` resumes it on the sandbox clock (a fake clock in tests; no wall clock) |
| limits | the evaluator step and value budget apply to every action, `max_effect_runs` bounds restarts, `settle()` bounds rebuild rounds |

The broker call is synchronous in the prototype (the host service answers inline), so an awaited call
does not suspend. A real host answers on the completion queue, which is the same step boundary as
`sleep`. `genui_spike_effects_tests` pins the mount run, a dependency change, a service error caught
into state, a method that is not granted (refused at run time and logged), the per-frame budget across
two awaited calls, an uncaught failure reported to the host, and `sleep` with cancellation.

Alternatives considered:

| Alternative | Why not |
|---|---|
| `ServiceCallSink` returns a `Value`, so `const r = svc.m()` in a handler binds it | needs a synchronous call in a handler, which the language does not have and the manifest forbids for async methods; it would make the evaluator block on a network service |
| `svc.m(args).then((r) => setX(r))` in a handler | the same shape as the ADR-075 `fetch` chain and the likely future surface, but it needs an analyzer and lowering form (a callback with a result parameter) that does not exist for services; it is the natural second step once ADR-075 lands |
| a mutation (`useMutation`) | has its own state cells and callbacks (ADR-115); the evaluator no-ops `Mutate` and the broker is where it would run, a separate slice |
| a result only through the service's observable (the first spike) | works and stays the right shape for lists and live data; `useResource` `data` is scalar only |

**Verdict: go.** The result path is the existing spec form and needs no language change. The
evaluator's `Await`/`Try` handling has since moved from the sandbox into the preview session
(`tools/codegen/scene_session_effects.cpp`, ADR-104), so the Studio shows the same behavior;
what is left is a real broker answering on the completion queue rather than inline.

## 7. Caches (question 5)

Same sources, native Release, median of 200, microseconds. `wake` is `Host::wake` after `Host::sleep`:
compile cache hit, state cache restore, build and layout, no parse, analyze or lower. `rebuild` is a
second `build()` of a live instance. `recompile` is compile plus build into a fresh unit.

| Source | first build | wake | rebuild | full recompile | wake vs recompile |
|---|---|---|---|---|---|
| card | 763 | 259 | 262 | 761 | **2.9x** |
| form | 3,476 | 1,243 | 1,238 | 3,448 | **2.8x** |
| dashboard | 5,721 | 2,176 | 2,161 | 5,664 | **2.6x** |

A woken instance **reproduces the same tree**: the test compares the whole snapshot JSON before sleep
and after wake, and the captured state with `==`. A sibling instance of the same source shares the
immutable IR (same pointer) and starts from its own initial state. A changed source has a new key, its
old state is dropped, not applied. Both caches are bounded and evict least recently used first.

Memory per instance (heap bytes, `mallinfo2` deltas, a warm-up instance built first):

| Source | source text | IR (shared) | state | scene | scene nodes | IR JSON |
|---|---|---|---|---|---|---|
| card | 741 | 111,568 | 779 | 9,344 | 19 | 19,907 |
| form | 4,423 | 305,232 | 7,360 | 73,472 | 121 | 130,160 |
| dashboard | 13,023 | 580,400 | 12,993 | 135,104 | 242 | 351,116 |

The scene is about 500 to 600 bytes per node, the IR three to five times that, and the state is small.
Hence the design of ADR-122 decision 9 is right: **share the IR by content hash, keep only the small
state per dormant instance, and drop the scene** (a parked scene is the most expensive part per
instance, the IR the most expensive per source).

What the numbers also say: the wake is no faster than a plain rebuild. After the compile cache the cost
is scene build plus layout, 34 to 38 percent of a first build. A **keyed reconcile** (rebuild only the
changed part of the tree, ADR-122 decision 6) is where the next factor comes from, not more compile
caching. With the scene dropped for dormant instances the wake budget is a frame (0.3 ms for a card, 2
ms for a dashboard).

## 8. Limits and untrusted input (question 6)

`genui_spike_limits_tests` is the corpus; it runs in under a second.

| Limit | Where | Outcome |
|---|---|---|
| source bytes (default 64 KiB) | before parsing | `GENUI_LIMIT_SOURCE_BYTES` |
| tokens, nesting depth, components | parser limits, `jsx-subset-v1` section 15 | `GENUI_PARSE` with `TESSERA_JSX_LIMIT_*` |
| scene nodes (2,048) and depth | after the build | `GENUI_LIMIT_NODES`, previous tree kept |
| value size (64 KiB), handler steps (10,000) and expression depth (128) | evaluator budget contract (ADR-140 section 5, now on by default) | `GENUI_HANDLER`, state unchanged |
| build work (1,000,000 units: nodes evaluated, list elements visited, values copied) | one meter over the whole build, never reset per expression | `GENUI_LIMIT_BUILD_STEPS`, previous tree kept |
| stage time | injected clock, between stages | `GENUI_LIMIT_TIME` |
| imports, components, URLs | policy | `GENUI_IMPORT_DENIED`, `GENUI_COMPONENT_DENIED`, `GENUI_URL_DENIED` |

Cases that were **not safe** and what happened to them:

| Case | Result |
|---|---|
| a handler that repeats `setS(s + s)` doubles a string per statement, so a few dozen statements ask for terabytes in one click | **fixed**: `Evaluator::Budget` (now the on-by-default contract of ADR-140 section 5, with `Budget::unlimited()` as the opt-out) caps a stored value; the handler's scope is a copy, so a failed handler leaves the state as it was |
| a nested handler loop of two 200-element lists is 40,000 steps, and nesting deeper multiplies | **fixed**: the same budget counts loop iterations and stores |
| an unused `const r = fetch("x")` is accepted | **fixed in the sandbox** (owner decision 2026-12-09): the lowering drops an unreferenced local, so the call was never made and nothing said so. A network request has to be explicit, so a `fetch(...)` is accepted only as the receiver of `.then`/`.catch`/`.finally`, or awaited in a `useAsyncEffect`, or bound to a local that one of those reads; anything else is `GENUI_NETWORK_UNCONSUMED`. **Moved into the analyzer** (ADR-124 decision 13, issue #1571 slice 0): the rule is `src/compiler/rules/src/network.cpp`, code `TESSERA_JSX_ASYNC_UNCONSUMED`, and the sandbox only maps it to its policy code; `genui_spike_effects_tests` covers the unused local, a bare call and an unused local in an effect, a JSX child, a consumed chain, a consumed local, and an await in an async effect |
| time inside one stage (an adversarial source that is slow to analyze) | **not possible** to interrupt without evaluator and parser cooperation; the stages are bounded by their size limits, and the stage time limit is checked between stages |
| external image URL | **fixed** in the prototype: an attribute scan of the lowered IR (the front end accepts it) |
| an unknown import, `require`, `eval`, `window`, `Date`, `Math.random`, `dangerouslySetInnerHTML` | already diagnostics of the subset; a default import (`import fs from "fs"`) is a parse error and a named import of `fs` or `node:` is `GENUI_IMPORT_DENIED` |

Also pinned: empty and comment-only sources, binary noise and NUL bytes, 300 nested elements, 5,000
nested parentheses, a 20,000-term operator chain, a 50 KiB text
node, 5,000 list rows, self and mutual recursion, and **900 mutated copies** of the three fixtures
(delete, duplicate, flip, truncate, splice, deep parentheses; fixed seed) that all answered: either a scene or a diagnostic with a code, and more than 100 were diagnostics. The tests ran clean under
AddressSanitizer and UBSan (gcc, `-DTESSERA_SANITIZERS=address,undefined`; the limits, interaction, service and gap tests; leak detection off).

**Verdict: go with changes.** A shipped sandbox needs the budget as a real evaluator contract (ADR-140
section 5 made it on by default with steps, value bytes and depth: `ir_eval_budget_tests`,
`genui_eval_bench`), a stage deadline that the front end honors, and a fuzz target on the sandbox entry
(`tests/fuzz`) with a cryptographic cache key.

## 9. Changes outside the prototype

| File | Change | Effect on existing callers |
|---|---|---|
| `src/compiler/eval/*` | `Evaluator::Budget`, `set_budget`, `reset_steps`, `store()` and `charge_step()` (`evaluator_budget.cpp`); `run_for_each` charges a step per iteration | the budget is now on by default with steps, value bytes and depth (ADR-140 section 5, #1802); `Budget::unlimited()` restores the old unbounded evaluation |
| `tools/codegen/scene_build.cpp` | a state initializer is evaluated in the component's scope (props included) instead of an empty one. This brings the evaluator in line with the spec: [`component-model-v1.md`](../specs/component-model-v1.md) section 4 already says a state initializer that reads a prop starts at the caller's value (#1055), as generated C++ does; no spec change | a build that failed with `TESSERA_IR_EVAL_UNKNOWN_REF` for `prop::x` now succeeds; a root component has no props, so nothing else changes |
| `tools/codegen/scene_build_walk.cpp` | a non-literal `style={{...}}` value is evaluated in the build's scope and applied, instead of being skipped. The generated tier already applies it through `apply_state()`; the preview rebuilds the tree on a state change, so the same value reaches the box (#1799) | a preview whose inline style reads state now shows the state's value; a literal style is unchanged |
| `src/compiler/lowering/src/hook_lowering.cpp` | `useState(p)` without `<T>` takes the declared type of prop `p`. [`jsx-subset-v1.md`](../specs/jsx-subset-v1.md) section 7 already lets `<T>` be omitted when the initial value is a prop with a declared type, but the lowering only inferred from literals and rejected it (`useState` needs a type argument). Found by the test that was asked for | a source that was rejected now lowers; no accepted source changes |

## 10. Evaluator gaps (question 7)

Each is a minimal source in `genui_gaps.hpp` and pinned by `genui_spike_gaps_tests`:

| Gap (issue item) | Minimal TSX | Today |
|---|---|---|
| payload callback, scalar | `<Checkbox onChange={(v: bool) => setA(v)} />` | works in the spike's `Instance` (the evaluator reports the payload; the preview session reports it as unrun) |
| payload callback, record (inputs) | `<TextInput value={t} onChange={(e: TextChangeEvent) => setT(e.value)} />` | builds; typing is delivered by `PreviewSession` (tested), but the sandbox `Instance` has no text path: **work to wire it** |
| dynamic inline style | `<View style={{ width: w, height: 20 }} />` with `w` state | **works** (#1799): the value is evaluated in the build's scope, so the box starts at the state's width and moves on a click, pinned by bounds (`genui_spike_gaps_tests`) |
| `CustomElement` | `<native-chart kind="bar" />` | `TESSERA_JSX_SUBSET_HTML_TAG`: a native element needs `ui/elements.json` staged, which the sandbox has no way to grant |
| virtual collection | `<VirtualList itemSize={24}>{rows.map(...)}</VirtualList>` | lowers, then `TESSERA_SCENE_UNSUPPORTED` in the scene build |
| nested list template | a `.map` inside a `.map` | built since inner lists landed ([compiler-node-state](compiler-node-state.md) section 6); was `TESSERA_SCENE_UNSUPPORTED` |
| list of records in state | `useState<Row[]>([{ id: 1, name: "a" }])` | works (#1610, ADR-134: an array of record values) |
| array indexing | `names[0]` | works (#1610, ADR-134: `listIndex`, the zero value outside the list) |
| `join`, `Math.max` | `xs.join(", ")`, `Math.max(1, 2)` | `Math.max` works; `.join` is accepted by the interpreted tier (#1798, [`interpreter-stdlib-v1.md`](../specs/interpreter-stdlib-v1.md)); this spike still compiles with the compiled tier, where `.join` is `TESSERA_JSX_SUBSET_ARRAY_METHOD` |
| loop item in a handler | `{names.map((n) => <View onClick={() => setSel(n)} />)}` | works (#1196, #1199) |

Priority for a model-facing sandbox: (1) object literals (list-of-record state and indexing landed with
#1610), (2) `join` and `Math`, (3) nested list templates, (4) text input
events, (5) virtual collections. `CustomElement` is a host capability, not an evaluator gap;
dynamic inline style landed with #1799.
Object literals, `join`, `Math.*`, `JSON`, `Object` and the rest of the broad standard library are
implemented in the interpreted tier by #1798; closing these rows in this spike is switching its
compile path from compiled to interpreted, which is still pending.

### 10.1 Run-time CSS and unit imports (#1799)

ADR-140 section 3.4 / ADR-141 section 4, implemented on the spike's host path
(`genui_spike_css_tests`):

- **A unit's stylesheet is text the host passes in `CompileOptions::stylesheet`.** `compile()`
  prepares it with the existing stylesheet engine (`prepare_stylesheet`, the same `Preparer` the
  compiled tier runs; no second CSS engine) and stores the immutable `PreparedStyleSheet` in
  `CompiledUnit`. `Instance` resolves it once per viewport and attaches it to the tree root through
  `SceneStyleTree::attach_sheet`, so its rules apply to that subtree only: a sibling outside the
  attachment does not match the unit's own `View` rule (pinned by the leak test). The untrusted
  profile attaches at a boundary (ADR-141 section 3), so global rules stop at the unit except the
  inherited and theme values that cross it.
- **The untrusted profile refuses `@import` and an external `url()` as named diagnostics** before
  the engine sees the text: `GENUI_CSS_IMPORT_DENIED`, `GENUI_CSS_URL_DENIED`. A relative `url()`
  stays inside the host's own content and is accepted. A diagnostic the `Preparer` itself raises
  for an `@import` (when the token scan somehow misses it) is converted to the same code. The spike
  has no CSS import resolver, so an `@import` is refused under the trusted profile too; host-resolved
  CSS imports are a later slice.
- **A unit may import another unit the host staged** (`UnitSources`, a closed set the host owns;
  relative specifiers only). `Policy::allow_units` turns the capability on and `CompileOptions::units`
  supplies the origin. The graph is walked before lowering: a revisit of a unit still on the walk's
  stack is `GENUI_IMPORT_CYCLE` (the message names the chain), a path outside the staged set is
  `GENUI_IMPORT_UNRESOLVED`, and the graph's file and byte totals are `GENUI_LIMIT_GRAPH_FILES` /
  `GENUI_LIMIT_GRAPH_BYTES` (the entry counts). Nothing is lowered or evaluated until the graph
  passes.
- **The compile cache is keyed by SHA-256 of the graph** (the in-tree `automation::sha256`): entry
  source, stylesheet text, and every staged unit source in sorted path order, plus the policy and
  profile versions. The whole staged set is hashed rather than the reachable subset, because the
  key must be computable before parsing; an edit to any staged unit therefore invalidates, which is
  conservative and safe. This replaces the spike's FNV-1a key (decision below).

Not in this slice: a per-unit CSS attachment for imported units (their CSS is not applied; only the
entry unit carries a stylesheet here), and the switch of the spike's compile path to the interpreted
tier.

### 10.2 The compiled-component registry (#1800)

ADR-140 section 4, implemented on the spike's host path (`genui_spike_registry_tests`):

- **The table is generated at build time.** `tessera_codegen --emit-library-cpp` lowers
  `packages/tessera-ui/*.tsx` and writes `src/compiler/lowering/generated/library_components_generated.cpp`,
  compiled into `tessera_library_components`. Each entry is the component name, its IR id, the
  package and the **package version** read from `packages/tessera-ui/tessera-package.json`, a
  **typed prop description** (name, IR type, optional) generated from the TSX props type, and the
  **factory** that rebuilds the lowered declaration. The writer now emits the whole component model
  (state, handlers and actions, effects, refs, animated values, behaviors, services, resources,
  observables, mutations), not the props-and-nodes subset of the first writer, so stateful and
  callback-bearing components such as `Button`, `Checkbox`, `Chip` and `Tab` are in the registry.
  The linked set is the components the measured fixtures and the sample dashboards use: the 34
  entries listed in `src/compiler/lowering/CMakeLists.txt`.
- **It is the untrusted allow list.** Under `TrustProfile::Untrusted`, `genui_compile.cpp` checks
  every package import against the registry before anything is parsed, and the import walk does not
  visit the package file. `StageTimes::package_files`/`package_bytes` and both package stages stay
  zero: no library source is parsed, analyzed or lowered. A component that is not registered is
  `GENUI_COMPONENT_UNREGISTERED` with the name in the message; a host's `Policy::components` narrows
  the registry further and a name outside it is `GENUI_COMPONENT_DENIED`. There is no fallback to
  the package source. The trusted profile keeps the interpret-everything path and lowers the staged
  sources.
- **One value struct per update at the boundary.** `genui_registry.*` exposes the table as
  `ComponentRegistry` and converts each compiled instance's evaluated prop cells into
  `CompiledProps` (component, package, version, `CompiledPropValue` list, callback handler ids).
  `Instance::build()` produces it once after the scene build; `compiled_updates()` counts the
  conversions. The scene build already evaluates each prop expression once per update (it rebuilds
  only when the scope is dirty), so the struct is a conversion of those values, not a second
  evaluation: `flush()` with nothing dirty does not rebuild and nothing converts per frame.
- **Scope of "compiled" here.** The factory rebuilds the component's **build-time lowered IR**, the
  same representation `tessera_library_components` has always carried and the compiled tier
  instantiates through the ordinary component path. Generating a C++ class and a type-erased
  runtime for every library component is the compiled tier's own codegen path, not this slice; the
  registry's contract (name + package version, typed props, factory) is what that path would also
  serve, so a later generated-class factory can replace the IR factory without changing the host
  boundary.
- **Callbacks re-enter the evaluator.** A callback prop is not a value: the instance frame's
  `callbacks` map (event name to the caller's handler id) is recorded in `CompiledProps`, and the
  scene session already runs that caller handler in the caller's frame when the compiled component's
  handler reaches `callProp`. The test clicks the compiled `Chip`, its `onToggle` re-enters the
  evaluator, and the interpreted state cell changes.
- **Benchmark** (`genui_spike_bench registry`, same `registry_dashboard` source under both
  profiles; median of 200 runs, Linux x86-64, clang Release):

  | profile | compile us | build us | layout us | total us | package files | nodes |
  |---|---|---|---|---|---|---|
  | registry (untrusted) | 434.9 | 116.6 | 471.2 | 1,023.3 | 0 | 44 |
  | sources (trusted) | 1,551.0 | 116.1 | 557.2 | 2,226.7 | 11 | 44 |

  Source lowering costs 3.57x the registry compile, and the built tree is the same (44 nodes):
  the registry removes the package parse/analyze/lower work, not the glue the unit writes. The
  build and layout costs are unchanged, as they must be, because both paths produce the same
  scene.

### 10.3 Trust profiles (#1801)

ADR-140 section 6, implemented as one fixed table (`genui_trust.*`, `genui_spike_trust_tests`).
`policy_for(TrustProfile)` is the only place a capability is decided: compile, the stylesheet
preparer and the instance read that row instead of asking "is this untrusted?" themselves, so the
matrix below and the code cannot drift.

| Capability | Untrusted (model output, plugins) | Trusted (the app's own TSX) |
|---|---|---|
| Network, URLs | denied unless the host grants the call; external URL attributes are `GENUI_URL_DENIED` | the app's network policy; this host resolves no external URL, so the same named denial |
| Imports | registry allow list; no package source is parsed (`package_files == 0`) | the staged package sources are parsed and lowered |
| Registry components | allow list, narrowable by `Policy::components`; `GENUI_COMPONENT_UNREGISTERED` / `GENUI_COMPONENT_DENIED`, no fallback | every registered component and the unit's own |
| Run-time CSS | scoped and attached at an isolation boundary; no `@import`, no external `url()` | scoped; no `@import` or external `url()` because the host resolves neither |
| Service calls | broker with per-method grants; a missing grant is `GENUI_SERVICE_DENIED` | the app's services by manifest type (`ServiceAccess::ManifestDirect`) |
| Budgets | strict (`strict_limits()`) | loose (`loose_limits()`: 4x the size and count caps plus a finite 5 s stage deadline), still bounded |

- **Fixed at load, never widened.** `CompileOptions::profile` is stored on the immutable
  `CompiledUnit`; the instance reads it and there is no setter. The budget is clamped twice:
  `compile()` tightens the host's `limits` to `policy_for(profile).limits` and stores the result,
  and `Instance` clamps its `Options::limits` to the profile ceiling at construction. A host that
  passes an 8 MiB source cap to an untrusted unit still gets `GENUI_LIMIT_SOURCE_BYTES` at 64 KiB;
  an untrusted instance asked for a million scene nodes still stops at 2,048. `tighten()` treats 0
  as "no cap" on a field, so a host can raise a cap only up to its profile's ceiling.
- **Named denials.** The service broker records `GENUI_SERVICE_UNREGISTERED`,
  `GENUI_SERVICE_DENIED` and `GENUI_SERVICE_BUDGET` in `CallRecord::refusal_code` alongside the
  prose; stylesheet and URL refusals keep `GENUI_CSS_IMPORT_DENIED`, `GENUI_CSS_URL_DENIED` and
  `GENUI_URL_DENIED`, with the profile or app policy named in the detail.
- **Debug-build hot reload.** `genui_hot_reload.*` is guarded by `TESSERA_GENUI_HOT_RELOAD`, which
  CMake defines for Debug configurations (the `TESSERA_GENUI_HOT_RELOAD` option force-enables it
  for a test build and stays off in the release presets; a release artifact contains no hot-reload
  code, verified by the symbol check). A reload recompiles the changed source, compares
  `hook_layout()` of the old and new modules, and restores the captured state only when the layout
  is unchanged. The layout is the ordered state, ref, animated, effect, environment, behavior,
  service, resource, observable and mutation lists with their types and dependency counts; initial
  values are deliberately excluded, so editing `useState(0)` to `useState(5)` keeps the state,
  while an added, removed, reordered or retyped hook resets it. A compile or build failure keeps
  the previous instance and tree. `genui_spike_hot_reload` pins a text edit keeping the state and
  an added hook resetting it; the test is a no-op in a release build. The spike's reload runs
  synchronously and is bounded by the compile budgets; a host moves it to the completion-queue
  step boundary when it runs a dev server off the UI thread.
- **What remains.** The other three hosts of section 7: `GenUiHost` over the sandbox lifetime,
  server widgets with signature verification and the compiled placeholder, and plugins
  contributing into ADR-082 slots. The fuzz target on the sandbox entry point (libFuzzer,
  clang-only, gated like the existing `tests/fuzz` target) also remains; the cache key is already
  SHA-256 over the source graph (section 10.1).

### 10.4 The `GenUi` component (issue #1566)

`include/tessera/genui/component.hpp` and `tools/poc/genui_spike/genui_component.cpp` are the
app-facing component: one sandbox instance, a stable host node the app's scene owns, and the
scheduler/input plumbing. The library target is `tessera_genui` (an opt-in static library; the
spike-era `tessera_genui_spike` name is an alias), so an app that never uses `GenUi` pays none of
the front end's size. `tests/unit/genui_component_tests.cpp` drives it over `TestApp`.

- **API.** `GenUi::Options` takes the trust profile (untrusted by default), the `Limits` budget, the
  component allow list, the required accessible label, `on_action` and an injected monotonic clock.
  `set_source` / `set_source_streaming` take the complete source seen so far; `build(parent)` adds
  the host node; `attach_scheduler` makes a handler's state change rebuild on the app's next frame;
  `update()` and `press(automation_id)` are the explicit forms. `last_error()` is a named `GENUI_*`
  diagnostic and the previous tree stays on any failure. An empty source clears the tree. A press
  whose handler fails keeps the tree and exactly one click binding per handler node.
- **Host action.** `onAction(name, payload)` lowers to the one synthetic service target
  `svc::genui.onAction` only for a source the host marked as a sandbox unit
  (`ModuleSource::host_actions`), independent of the language tier; a compiled unit keeps the
  unresolved-name error it had. The instance reports the call after the evaluator returns, never
  from inside it, and `GenUi` delivers it from `update()`, so a host may set a new source in
  response without re-entering the sandbox.
- **Limits enforced.** Source bytes before parsing; tokens, nesting and component count in the
  parser; node and depth ceilings in the scene builder (`GENUI_LIMIT_NODES`, `GENUI_LIMIT_DEPTH`);
  the stage deadline between parse/analyze/lower/build/layout (`GENUI_LIMIT_TIME`); and updates per
  rolling second before compiling (`GENUI_LIMIT_UPDATE_RATE`). The profile's ceiling clamps every
  field, so a host can narrow a budget, never widen it.
- **Accessibility.** A non-empty label is required (`GENUI_LABEL`). The host node is an accessible
  `group` with that name, and a polite `aria-live` region is set for the node's lifetime, so a
  platform that supports live regions announces each accepted update.
- **Builder budget fix.** The scene builder's evaluator now resets its step budget for each
  top-level expression. ADR-140 section 5 defines the budget as steps since `reset_steps()`, one
  expression, but the builder never reset it, so a large but ordinary package component
  (`HeatmapCalendar`, `WeekStrip`) accumulated a whole tree's steps and tripped the handler budget
  while evaluating a prop. The node and depth ceilings bound the tree, and `max_build_steps` bounds
  the work of all its expressions together (`eval::WorkMeter`, `GENUI_LIMIT_BUILD_STEPS`): a
  per-expression budget alone multiplies by the node count, enough to block the UI thread.
- **Package sources.** `tessera_genui` opens no file and contains no source-tree path. A trusted
  host passes the `tessera-ui` TSX in `Options::package_sources`; the untrusted profile ignores it
  and resolves through the compiled registry. The checkout paths the tests and benchmarks read are
  compile definitions of `tessera_genui_fixtures`, which no app links.
- **Lifetime.** The scene may be destroyed before the component (it then counts as not mounted and can
  be built again), a move assignment releases the replaced component's node and ticket, and
  `on_action` may destroy or replace the component it is called from.
- **What this slice does not do.** Streaming with keyed reconcile (a complete `set_source`
  rebuilds; a partial tail that does not parse leaves the last good tree), `GenUiHost`
  dormancy/caches, and service brokerage. The interpreted-tier superset is not enabled for the
  sandbox yet: running it surfaces four `tessera-ui` gaps (Form's setter arrow in a function
  value, MultiSelector's spread list initial, and two large-literal props that need a per-expression
  budget) plus the intended `Date`/seeded-`Math.random` acceptance. `onAction` is a host flag rather
  than a tier feature, so staying on the compiled tier is not a second language. `is_list_source`
  now recognizes the interpreted-tier canonical list calls (`arraySlice`, `arrayFilter`, ...), the
  first fix toward turning that tier on.

## 11. Decisions the spike made (for the owner)

- **Where the walk lives.** The sandbox has its own demand-driven import walk instead of extending
  `ProjectWalk` (shared by the diagnostics module) so that nothing in the preview changes.
- **Dispatch by label, not by hit test.** The `Instance` runs the parity runner's scripted click; a real
  `GenUi` node is a node in the app's live tree and uses the app's input router.
- **A state initializer sees its props** (section 9): no spec change, the evaluator now matches the component model. The test that pins "a prop-typed initializer without `<T>` types correctly" found the lowering did not implement the spec rule, so that is fixed too. The same test found the opposite difference: the spec says `<T>` is required for a number literal, but the lowering infers `int` or `float` from the spelling and always has (`initial_literal_type`), and the corpus relies on it. The test pins the code as it is; the spec sentence is the one to correct, an owner call; corrected in `jsx-subset-v1.md` by ADR-124 (integer spelling is `int`, decimal spelling is `float`).
- **Network is explicit** (section 8): an unconsumed `fetch` is a sandbox diagnostic. The front end itself still drops an unreferenced local with a call; putting the same rule in the analyzer would be a front-end change with golden updates, left as a follow-up.
- **Cache key.** FNV-1a 64 plus the length was enough for the spike's first measurements; #1799
  replaced it with SHA-256 over the unit's source, stylesheet and staged import graph, because the
  text is attacker-chosen (ADR-122 decision 9's "use a cryptographic hash" rule).
- **No ADR is added**; ADR-122 on its branch owns the decisions. Findings that change it: package
  resolution is embedded sources through a `PackageRoot` (decision 7 settled); the front end must be
  opt-in linked (decision 10); the evaluator needs a budget (decision 3).

## 12. Reproduce

```sh
cmake -S . -B build-rel -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build-rel --target genui_spike_bench genui_eval_bench genui_spike_tests \
  genui_spike_service_tests genui_spike_limits_tests genui_spike_gaps_tests \
  genui_spike_coverage_tests genui_spike_effects_tests genui_spike_css_tests \
  genui_spike_registry_tests
ctest --test-dir build-rel -R genui_spike
taskset -c 3 build-rel/tools/poc/genui_spike/genui_spike_bench bench 200   # per-stage medians
taskset -c 3 build-rel/tools/poc/genui_spike/genui_spike_bench cache 200   # wake versus recompile
build-rel/tools/poc/genui_spike/genui_spike_bench memory                   # heap bytes
build-rel/tools/poc/genui_spike/genui_spike_bench package                  # whole package lowered
build-rel/tools/poc/genui_spike/genui_spike_bench coverage                 # tessera-ui table
taskset -c 3 build-rel/tools/poc/genui_spike/genui_spike_bench registry 200  # registry vs sources
build-rel/tools/poc/genui_spike/genui_spike_bench gaps                     # gap table
build-rel/tools/poc/genui_spike/genui_eval_bench 200                       # evaluator + allocation benchmark
```

The size build adds `-DCMAKE_CXX_FLAGS="-ffunction-sections -fdata-sections"` and
`-DCMAKE_EXE_LINKER_FLAGS=-Wl,--gc-sections` and builds `genui_size_base`, `genui_size_compile` and
`genui_size_full`; compare them stripped. A link map (`-Wl,-Map`) gives the per-library table.
