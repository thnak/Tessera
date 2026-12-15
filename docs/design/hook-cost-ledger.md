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
   `src/compiler/rules/src/hooks.cpp` plus every hook of `src/compiler/analyzer/hooks-manifest.json`. Each needs a row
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
- **Engine link audit (one data point).** `hook_cost_probe` links all seven probe components and no behavior hook.
  `nm` finds **0 defined symbols** in `tessera::ui::behavior` in it (54 in `tessera::ui::animation`, which the
  `Animated` probe uses), so the behavior engine and its registry are not pulled in by components that call no behavior
  hook. Not verified: a `Plain`-only binary (the `Animated` probe masks the animation row), the app-level link of a
  real project, and `--gc-sections` effect.

## 5. Not done, and why

| Item of #1559 | State |
|---|---|
| 1. Per-hook ledger and gate | Done for the hooks that compile without a developer member or a host (above); the rest are `unmeasured` rows with reasons |
| 1b. Unmeasured hooks | `useEffect`, `useLayoutEffect` (need a `bind::` member, so a scaffolded developer class per fixture), `useReducer` (a reducer declaration), the 16 manifest behavior hooks (an `Instance` plus an argument vector per use, needs a target ref) and the 6 environment-kind hooks (need a host environment in the probe). Next slice |
| 2. Engine link audit | One data point above; a minimal-app map file and `--gc-sections` are not measured |
| 3. Provider check at compile time | Not started. `useService` against `ui/services.json` and behavior targets already report errors (`TESSERA_BEHAVIOR_TARGET_UNUSED`); a hook whose provider is absent from the app manifest has no general check, and the used-hook set is not yet in `tessera-variant.json` (ADR-119) |
| 4. Dead-hook elimination in IR | Not started |
| 5. Rare per-node state in a side table | Not started; the node side of the byte ledger is [node-footprint.md](node-footprint.md) section 6 |

Shim-lowered hooks (`useService`, `useObservable`, `useMutation`, `useQuery`, the timer family) are recognized by
passes that have no single table, so completeness for them is not gated; adding one table for them is the first step of
item 3.
