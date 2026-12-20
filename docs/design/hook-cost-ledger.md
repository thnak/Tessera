# Hook cost ledger: what each hook costs, and the gate that keeps it declared

Status: first slice measured 2026-12-10 (issue #1559, bundle "lazy and ledgers"). Tessera uses the React API only as an
authoring surface: TSX compiles ahead of time to C++ with no JS runtime and no virtual DOM
([ADR-040](../../decisions/ADR-040-generated-base-and-developer-class.md)), and the generated code already pays only
for the hooks a component calls (behavior, service and include emission is conditional on the call). What was missing
was the number per hook and the check that keeps the rule true as hooks are added. This note is that number, the gate,
and what the first measurement found.

## 1. Method

| Part | What it does |
|---|---|
| `tests/fixtures/hook_cost/*.tsx` | One baseline (`Plain`, no hook) and one file per probe that adds exactly one hook and the one binding that reads it |
| `tessera_codegen_cli` (build time, host only) | Generates the real `<Name>.g.hpp` base of each fixture, so the numbers are those of code an app compiles |
| `tests/benchmarks/memory/hook_cost_probe.cpp` | Prints `<Name>_sizeof` (the generated component object) and `<Name>_allocs` (`operator new` calls of constructing it and calling `build()`, from a replaced global `operator new`) |
| `tests/golden/perf/hook_cost.json` | The ledger: baseline, one pinned row per probe (bytes and allocations over the baseline) and one row per hook |
| `scripts/check_hook_cost.py` | `--coverage` (static, in `scripts/gates.py` as `hook-cost`) and `--check` (runs the probe; CTest `hook_cost`) |

A probe is the **minimum useful use**: the hook and one binding that reads it. A state cell alone would be a number nobody
ships. The cost of the binding (the text node's value string, hash and set flag) is therefore inside the row, and the row
says so. Both measures are deterministic: `sizeof` is the ABI, and the allocation count is a count in one process.

## 2. The ledger (GCC 15, x86-64, Release)

The baseline `Plain` (a `View` with one `Text`, no hook) is **96 bytes and 8 allocations**: the dirty mask, the update
ticket, the node pointers and the generated tree. Each row is the difference over it.

| Hook | Probe | Bytes over baseline | Allocations over baseline |
|---|---|---|---|
| `useState<int>` | `StateInt` | 64 | 0 |
| `useState<string>` | `StateString` | 88 | 0 |
| `useState<bool>` | `StateBool` | 48 | -1 (the one conditional child is built on its first show, ADR-087) |
| `useRef` | `Ref` | 8 | 0 |
| `useAnimatedValue` | `Animated` | 192 | 2 |
| `useId` | `Id` | 88 | 0 |

Reading it: a ref is one pointer; an int state cell with its read costs 64 bytes and no allocation; a string state
costs 24 more than an int (a `std::string` cell, 32 bytes on libstdc++, in place of a 4 or 8 byte one); the animated value is the expensive one (an animation
cell and two allocations at build), which is what the ledger exists to show next to the cheap ones.

## 3. The gate

1. **Coverage (static).** The required set is the core hooks named in the `TESSERA_REACT_UNKNOWN_HOOK` message of
   `src/compiler/rules/src/hook_unknown.cpp` plus every hook of `src/compiler/analyzer/hooks-manifest.json`. Each needs a row
   in the ledger: `measured` (naming probes that exist, with their fixtures) or `unmeasured` (with a written reason).
   A new hook cannot land without one of the two, so its cost is declared, or the lack of a number is stated where a
   reviewer reads it. This runs in `scripts/gates.py`, which has no build tree.
2. **Comparison (built).** CTest `hook_cost` runs the probe and compares exactly, two-sided like
   `memory_budget.json`: a probe that got more expensive fails, a probe that got cheaper while the pin stayed fails
   (lower it with `--update`, which refuses to raise a pin). A probe printed without a row fails, so adding a fixture
   means declaring its cost. The label `uninstrumented_baseline` excludes the sanitizer lanes, and the test is not
   registered on Apple, whose libc++ changes some `sizeof`.

To add a hook: add its fixture and an entry to the probe list in `tests/benchmarks/memory/CMakeLists.txt` and
`hook_cost_probe.cpp`, run `check_hook_cost.py --update`, and add the `hooks` row.

## 4. Pay-for-use, what is verified

- **Generated code.** The baseline carries no hook member, include or method of any hook it does not call: the 104 bytes
  are what every generated component carries (dirty mask, update ticket and node pointers; the
  update ticket grew by one presence callback pointer in ADR-139). The rows above are differences over it,
  so a component that uses no hook adds 0 bytes and 0 allocations by construction (`Plain` is the zero row).
- **Engine link audit (issue #1559 step 2, 2026-12-18; app level 2026-12-20).** Three probes in
  `tests/benchmarks/memory/CMakeLists.txt` are checked by `scripts/check_hook_link.py` (CTest `hook_link`) with
  `nm -C --defined-only` and, for the app probe, the linker map:
  - `hook_link_plain_probe` is a generated component with no hook, linked against `tessera_scene` only. Its symbol
    table has **0** `tessera::ui::behavior::` symbols: no behavior engine, no registry and no behavior
    translation unit is pulled in. (The earlier `hook_cost_probe` data point still holds: 0 behavior symbols there,
    while its `Animated` probe pulls `tessera::ui::animation`.)
  - `hook_link_press_probe` is a generated component calling `usePressFeedback`, linked against `tessera_scene` and
    `tessera_behavior`. Its symbol table defines `tessera::ui::behavior::PressFeedback::*` and
    `create_press_feedback()`, and **no other behavior's factory**, no `create_behavior()` and no
    `tessera::ui::behavior::registry()`; the string-view `Instance::attach` overloads are absent too. This is what
    the fix below buys; before it, every generated attach named the behavior in a string and went through the
    registry's constexpr table of factories, whose function pointers pulled all seventeen behavior translation
    units and `registry.cpp` into any binary using one behavior.
  - `hook_link_app_probe` is the same no-hook component inside a real `AppHost`, linked against the archives a window
    app links: `tessera_app`, `tessera_behavior`, `tessera_appfw_core` and `tessera_appfw_net` (the query layer and
    mutation port). Its symbol table has no `tessera::ui::behavior::`, no `MutationPort`, no `QueryClient` and no
    mutation-core symbol. The probe is linked with `-Map=`, so a violation names the extracted archive member
    (`libtessera_behavior.a(press_feedback.cpp.o)`), not just a symbol. The press probe's map is the positive
    control: the audit must find exactly `press_feedback.cpp.o` and the shared `instance.cpp.o` there, so an empty
    app map cannot pass for the wrong reason. `--coverage` (the `hook-link` gate, no build) keeps every manifest
    behavior's source and header and the probe's archive list in place.

  The fix is at translation-unit granularity, not section garbage collection: codegen emits the one behavior header
  and passes that behavior's `create_<behavior>()` factory pointer to `Instance::attach` / `attach_untargeted`
  (`include/tessera/ui/behavior/<name>.hpp`, `src/compiler/codegen/src/hooks/emit_behavior_providers.cpp`). The name
  registry stays for the preview session and name-based callers, in its own path (`registry.cpp`,
  `instance_named.cpp`), so a generated component never references it. The audit found **no static registrar** in
  the hook engines: the behavior registry is already a constexpr table, and the registry, mutation port and query
  layer are reached only from the code paths that use them. The repository's build conventions do not use
  `-ffunction-sections`/`--gc-sections`, and measured here they are not needed: the static archive already yields
  only the referenced translation units, including at app level. `--gc-sections` effect remains unmeasured and no
  flag was added; a future registrar would be caught by `hook_link` rather than absorbed by section garbage
  collection.
- **Dead-hook elimination in IR (issue #1559 item 4, 2026-12-18).** The `dead-hooks` optimize pass
  (`src/compiler/ir/src/optimize_dead_hooks*.cpp`, second in the standard pass list after `windowing`) removes
  hooks that cannot do observable work and reports each removed state, effect and mutation as the warning
  `TESSERA_HOOK_NO_EFFECT` (decision remarks use `TESSERA_OPT_DEAD_HOOKS`; unreachable inline handlers are dropped
  without a separate finding; tests `optimize_dead_hooks`, `optimize_pipeline`):
  - **Write-only state.** A state cell that is never read anywhere (JSX, handler values and guards, effect
    dependencies, behavior arguments, resources, bindings' previews) loses its `state[]` entry; every `set` writing
    it is pruned, recursively, and branches/loops/tries left with no actions are pruned too. A cell persisted with
    `useStorage`, a reducer state targeted by `dispatch`, a `useNow` clock cell, and a kept mutation's
    `pending`/`failed`/`error` cells are pinned and stay.
  - **Empty effects.** An inline effect (`handler::N`) whose handler actions and cleanup actions are both empty is
    dropped; an effect with a `bind::` handler is developer C++ the IR cannot see, so it is never treated as empty.
    A state removal can empty an effect (a setter-only effect), and the fixed point drops the effect next.
  - **Uncalled mutations.** A mutation with no `mutate` action reachable from an external root (node event,
    effect, behavior, dispatch table or binding preview) is removed, along with its callback handlers; its three
    generated state cells are removed too if unread and do not add duplicate warnings. A mutation called only
    from its own `onSuccess`/`onError` callback is uncalled (least fixed point).
  - **Unreachable handlers.** After removals, `handler::N` records nothing references (including nested
    `onComplete`/timer callback references) are dropped. Components with a `bind::` binding keep all state,
    mutations and handlers, because developer C++ can read the generated state accessors and call handler
    members; only empirically empty inline effects are removed there.
  - The pass runs its checks on a deep copy when switched off (`compiler.optimize: false` or
    `compiler.passes.dead-hooks: off`), so the warnings do not depend on the switch while the module stays
    unchanged. The tests cover the warnings, the IR validity after the rewrite, and a lowered TSX fixture.

- **Used-hook set in the app variant manifest (issue #1559 item 3, 2026-12-18).** The single built-in
  hook inventory (`src/compiler/analyzer/hooks-inventory.json`, embedded in the front end) lists the
  13 core hooks, the 23 manifest hooks and the 18 source-to-source shim hooks; rules recognition, the
  project allowlist and used-hook reporting share it. `tessera_codegen --used-hooks FILE` writes the
  sorted unique names a clean run calls at either level (source spelling and the canonical hooks its
  shims/custom hooks produced), and `tessera_add_app()` merges that set into the app's
  `tessera-variant.json` (`"hooks"`, template from the engine manifest) for store packaging, with a
  non-empty hook set exercised by `codegen_cli_hooks` and `hook_inventory`, the merge by
  `app_variant_manifest`, and the hook-free consume fixture checked by `scripts/check_consume.py`.
  The report is an over-approximation before dead-hook elimination, not a variant selector yet.

## 5. Not done, and why

| Item of #1559 | State |
|---|---|
| 1. Per-hook ledger and gate | Done for the hooks that compile without a developer member or a host (above); the rest are `unmeasured` rows with reasons |
| 1b. Unmeasured hooks | `useEffect`, `useLayoutEffect` (need a `bind::` member, so a scaffolded developer class per fixture), `useReducer` (a reducer declaration), the 16 manifest behavior hooks (an `Instance` plus an argument vector per use, needs a target ref) and the 6 environment-kind hooks (need a host environment in the probe). Next slice |
| 2. Engine link audit | Done for the minimal no-hook binary, the one-behavior binary and the no-hook app binary (`hook_link`, plus the static `hook-link` gate); per-behavior factories replace registry calls in generated code and no static registrar exists in the hook engines. `--gc-sections` is not used and its effect is unmeasured |
| 3. Provider check at compile time | Done for built-in hooks: codegen rejects a behavior not in the engine registry (`TESSERA_BEHAVIOR_UNKNOWN`) and an environment provider the engine does not provide (`TESSERA_HOOK_PROVIDER_MISSING`), `hook_provider_manifest` pins the manifest/registry/codegen contract, `useService`/`useMutation` reject a provider the app's `ui/services.json` does not declare with a diagnostic naming the hook, the provider and the entry to add (`TESSERA_REACT_SERVICE_UNKNOWN` / `TESSERA_REACT_SERVICE_METHOD`), `ui.hooks.allowed` enforces the project-manifest hook allowlist (`TESSERA_REACT_HOOK_NOT_ALLOWED`, strict or warning; `project_hardening`), and `--used-hooks` feeds the app variant manifest's sorted `"hooks"` array via `tessera_add_app()`. Selecting/shipping a variant from the hook set is not built |
| 4. Dead-hook elimination in IR | Done (`dead-hooks` pass): write-only state, empty inline effects, uncalled mutations and unreachable handlers are removed with `TESSERA_HOOK_NO_EFFECT`; components with developer `bind::` bindings conservatively keep their state, mutations and handlers |
| 5. Rare per-node state in a side table | Not started; the node side of the byte ledger is [node-footprint.md](node-footprint.md) section 6 |

The built-in inventory now lists the shim-lowered hooks (`useService`, `useObservable`, `useMutation`, `useQuery`, the
timer family and the other DOM/shim spellings) in one table for recognition and used-hook reporting. The hook-cost
coverage gate still derives its required set from the core-hook diagnostic text plus the manifest, so ledger rows for
the other built-in hooks (step 1b) remain the next work.
