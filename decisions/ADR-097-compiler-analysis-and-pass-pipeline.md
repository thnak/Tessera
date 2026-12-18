# ADR-097: A named analysis and pass pipeline between IR validation and codegen

- Status: Accepted
- Date: 2026-12-07
- Area: compiler
- Issues: none
- Evidence: Accepted (slices 0 and 1 implemented): [pipeline.hpp](../src/compiler/ir/include/tessera/compiler/ir/optimize/pipeline.hpp) and [optimize_windowing.cpp](../src/compiler/ir/src/optimize_windowing.cpp) implement the pass pipeline and its first pass.
- Related: [compiler optimizations inventory](../docs/design/compiler-optimizations.md),
  [compiler.md](../docs/design/compiler.md), [ir-v1.md](../docs/specs/ir-v1.md),
  [compiler diagnostics](../docs/specs/compiler-diagnostics-v1.md), [ADR-056](ADR-056-update-dependency-masks-and-scheduled-children.md) (dirty masks),
  [ADR-051](ADR-051-ir-record-types-and-record-values.md) (records), [ADR-080](ADR-080-conditional-instance-keeps-state.md),
  [ADR-085](ADR-085-typed-style-values.md), [ADR-086](ADR-086-symbols-not-strings.md),
  [ADR-087](ADR-087-dormant-subtrees-and-windowing.md), [ADR-088](ADR-088-build-time-style-resolution.md),
  [ADR-095](ADR-095-park-removed-list-rows.md), [native GPU comparison](../docs/design/perf-native-gpu/README.md)
- History: **Proposed** (the owner agreed to the structure on 2026-12-07; slices 0 and 1 are implemented, see Implementation notes)

## Context

The compiler is about 69,000 lines and already optimizes ([inventory](../docs/design/compiler-optimizations.md)):
dependency masks, hash guards, keyed reconciliation with parked rows, a static/dynamic plan, lazy branches,
windowing eligibility. Each arrived where it was first needed. There is no stage between IR validation and codegen,
analyses are private to the component that computes them, a rewrite that did not fire leaves no trace, and every
optimization invented its own test.

Five accepted or proposed ADRs add compiler work on the same IR (typed style values, symbols, windowing, build-time
style resolution, parked rows). The profile of the slow steps
([native GPU comparison](../docs/design/perf-native-gpu/README.md), section 7) adds one more: `items.filter(p).map(...)`
is recognized (`ir::ExprKind::ListFilter`, emitted as `filter_list`) but treated as list membership, so hidden rows
are removed from the scene and, past 512, destroyed, which costs about 100 ms of UI-thread CPU at 3000 rows (search, Linux box).
Fixing it is a rewrite on the IR, and it needs two existing analyses (the selector scan of windowing and the loop
source facts) that cannot be reached without including another component's internals.

Adding that rewrite beside the others would make the scatter worse. A structure comes first.

## Decision

### 1. A stage and a pipeline

A stage "optimize" runs after IR validation and before codegen. It is a fixed, ordered list of passes in one file
(`src/compiler/ir/.../pass_pipeline.cpp`); the order is code, reviewed like code. The existing `decide_windowing`
is its first member (slice 1) and moves out of lowering without changing behavior.

### 2. Analyses are named and cached

An analysis is a pure function of a const `IrModule` with a typed key. The `AnalysisManager` computes it on first
request and caches it for the module's current revision. A pass declares which analyses it **preserves**; the
manager drops the rest when the pass reports a change. Passes and codegen ask the manager; they do not include each
other's internals. Existing analyses move opportunistically, when next touched, not in one sweep: the selector scan
and the loop-source facts first, binding reads and the `DynamicPlan` last because they depend on codegen types.

### 3. A pass has one contract

```text
name            kebab-case, unique ("list-filter-visibility")
code            TESSERA_OPT_<NAME>, listed in compiler-diagnostics-v1.md
requires        analyses it asks for
preserves       analyses it keeps valid
run(module, analyses, remarks) -> Changed | Unchanged
```

- **Deterministic and pure:** no clock, path or random input, same IR in, same IR out (as codegen already requires).
- **The result is valid IR.** The pipeline re-runs `validate` after every pass in tests and in CI, and once at the end
  of a normal build. A pass that needs a construct the source cannot produce (such as a visibility predicate on a
  loop) amends `ir-v1.md` first; the validator and codegen accept both forms.
- **A switch.** `tessera.json` gets `compiler.optimize` (default `true`) and `compiler.passes.<name>` (`on`/`off`).
  A pass that is off still runs its analyses' checks, so diagnostics do not depend on the switch.

### 4. Remarks make decisions visible

A pass reports `Remark{pass, kind: applied | missed | note, code, span, message, reason}` through the report the
compiler already writes. Remarks are not warnings: they are off in the console and on with
`--remarks[=<pass>]`. A **missed** remark says why (the predicate reads a mutable member, the key is not stable, a
sibling-sensitive selector matches the rows). Only what an author should act on is promoted to a warning, as
`TESSERA_WINDOWING_INELIGIBLE` is today.

### 5. Every pass is verified the same way

1. **Golden IR before and after**, as JSON, in `tests/golden/`; `--dump-ir-after=<pass>` writes the same.
2. **Expression-level equivalence with the evaluator** (`src/compiler/eval`) for a pass that rewrites expressions:
   evaluate the IR before and after on a set of inputs and compare the values. The evaluator runs expressions and
   actions, not node trees, so it does not cover structure.
3. **Compile-and-compare for structural passes:** build the golden component with the pass off and on, run both
   against the same inputs and compare the scene tree dump. This is what the per-pass switch is for.
4. **A measurement gate** for a pass whose reason is speed: the probe it claims to move is named in the ADR or
   issue, measured on `samples/guibench`, and the pass does not land unless it moves.

### 6. The first rewrite: list-filter-visibility (pilot)

`loop(source = ListFilter(ref, p))`, keyed, becomes `loop(source = ref, visibleWhen = p)`. Rows exist for every key
of `ref`; a row whose predicate is false is dormant (ADR-087 `park()`) instead of removed. Legal only when:

- the loop body does not read the loop **index** (positions in the filtered list would shift),
- the selector scan finds no sibling-sensitive selector that can match the rows (the same check as windowing),
- the predicate is pure, which every IR expression is, and its reads are in `binding_reads`,
- the list is eager and not windowed or virtual (those realize by position).

Not decided here: the `ir-v1.md` amendment for `visibleWhen`; the runtime change that makes `park()` journal one
record per subtree instead of one per child; accessibility of a dormant row; whether the 512-row bound of ADR-095
applies to rows that are dormant and still owned. These are the pilot's slices, each gated by (5).

## Slices

0. The pipeline skeleton: the stage, `AnalysisManager`, the pass contract, remarks in the report,
   `--dump-ir-after`, `compiler.passes`, with no pass.
1. `decide_windowing` as a pass: behavior-preserving, goldens unchanged, proves the contract on existing code.
2. The loop-source facts and the sibling-sensitive selector scan as analyses.
3. The pilot (section 6), after the ADR-087 runtime work it names.
4. Binding reads and the `DynamicPlan` behind the manager.

## Consequences

- A new optimization is a pass with a name, a code, a switch, remarks and tests, in one place. A reviewer can check the
  list, not read the compiler.
- Bisecting a wrong result is `compiler.passes.<name>: off`.
- A small fixed cost: one cached analysis lookup and one validation per pass per build. Debug builds validate after
  every pass; release builds once at the end.
- The existing scattered analyses stay where they are until touched; there will be two ways of doing it for a while.
- The IR gains forms the source cannot produce. `ir-v1.md` must say so, and the JSON writer and validator accept
  them.

## Alternatives considered

- **Keep adding rewrites in lowering or codegen.** Rejected: that is how the scatter happened, and a rewrite needs
  facts from both.
- **Rewrite at the TSX level.** Rejected: spans and types are already resolved in the IR, and the shims show how much
  each source-to-source rewrite costs in diagnostics.
- **A full pass manager with analysis invalidation, dependency solving and a plugin API.** Rejected as too heavy for
  one compiler with one IR. This keeps three ideas that earn their keep (named passes, cached analyses, remarks) and
  leaves out the rest.
- **A dialect and rewrite-rule framework in the style of MLIR.** Rejected: one IR, one target, and the passes are
  few.
- **Do the filter change in the runtime only (raise the 512 bound).** Cheaper and measurable first, but it keeps the
  rows' destroy-and-rebuild cost and the `filter_list` vector. It can be done in parallel; it is not a substitute.

## Implementation notes

### Slices 0 and 1 (2026-12-07)

What landed: the pipeline skeleton and `decide_windowing` as its first pass, with every public result unchanged.
There is no new golden and no golden or existing test expectation changed.

- **Where it lives.** `src/compiler/ir/` (`optimize_*.cpp`, public headers `tessera/compiler/ir/optimize/`,
  namespace `tessera::compiler::ir::optimize`), not a library of its own. Lowering runs the windowing pass and
  `lowering_layering` allows it exactly one project dependency besides the front end, the analysis, the schema and
  the CSS-module scan: the IR. A separate `tessera_compiler_optimize` library would have to be linked by
  `tessera_lowering_core`, whose link list is closed on purpose, so the stage sits in the one library lowering
  already links. This is also where the Decision text placed it (`src/compiler/ir/`). The layering tests are
  untouched. The cost: `tessera_ir` now holds code, not only data and validation, and must stay free of every
  other project library, which its CMake check enforces.
- **The contract** is as in section 3: `Pass` (`name`, `code`, `requires_analyses`, `preserves`, `run`),
  `AnalysisManager` (typed keys by a `kName` and a `Result`, computed on demand, dropped by what a changing
  pass does not preserve, a revision counter), `PassPipeline` (the list is `optimize_standard_pipeline.cpp`),
  `Remark`/`RemarkSink`, and the validate-after-each-pass and `--dump-ir-after` hooks of `PipelineConfig`.
  A pass reports `Changed` or `Unchanged`; the pipeline invalidates only after `Changed`.
- **Project inputs.** A pass gets the stylesheets through `AnalysisManager::inputs()`
  (`ProjectInputs`): the stage's analyses are pure functions of the module and these inputs. The selector scan
  of ADR-087 is already the first analysis (`sibling-sensitive-selectors`), because it was moved with the pass; the
  loop-source facts of slice 2 are not.
- **Windowing as a pass** is the old code moved, not rewritten (`git mv`, namespace and the `Remark` plumbing
  changed). It runs where `decide_windowing` ran, inside `lower_project`, after every component and sheet is
  known, because its warnings travel in `LoweredModule::warnings` and its result is part of every caller's
  module. It is therefore **not** after IR validation yet, as section 1 says it will be for later passes; the
  dumps of `--dump-ir-after` show the module before ids are assigned. A remark with `warning` set is promoted by
  lowering into the warning with the same code, text (`message + ": " + reason`), suggestion and span as before;
  that conversion is the only change in the diagnostics path.
- **Remarks.** A list that is not windowed gets a `missed` remark under `TESSERA_WINDOWING_INELIGIBLE` with the
  reason of the warning; a windowed list gets `applied` under `TESSERA_OPT_WINDOWING`. A list the author set to
  `windowing="off"` is not a decision of the pass and gets none. `Remark` gained two members beyond section 4,
  `suggestion` and `warning`, so a remark can carry what the warning carries; `code` is a string literal view,
  because it ends up in a `jsx::Diagnostic`.
- **Public entry points.** The four `lower_project` overloads and `lower_module` run the stage with its
  defaults. A fifth overload takes the `PipelineConfig` and a `PipelineReport*`; only `tessera_codegen` uses it.
  The scene walk, the MCP adapter and the preview call the old ones, so `compiler.*` of `tessera.json` does not
  reach them (they window as before).
- **A pass that is off.** Section 3 says it "still runs its analyses' checks". For windowing that is: the
  eligibility checks run and report their warnings, and then no list stays windowed (the state of
  `windowing="off"` on every parent), which is the safe state; leaving the `auto` marks would have let codegen
  window rows that keep state. `Pass::run_disabled` is that hook and does nothing by default.
- **User-facing parts.** `compiler.optimize` and `compiler.passes.<name>` ([compiler-config-v1.md](../docs/specs/compiler-config-v1.md);
  a new spec because `project-config-v1.md` is at the 600-line limit), `--remarks[=<pass>]` and
  `--dump-ir-after=<pass>`, remarks as `severity: "remark"` records of the diagnostics document, and the reserved
  `TESSERA_OPT_*` space in [compiler-diagnostics-v1.md](../docs/specs/compiler-diagnostics-v1.md) section 3.3.
  An unknown pass name is a config error (exit 1) or a usage error (exit 2).
- **Tests.** `optimize_pipeline`, `optimize_analysis`, `optimize_remarks`, `optimize_windowing` (the default entry
  and explicit default settings give the same marks and warnings, byte for byte, on the inputs of
  `lowering_windowing`; the text of the warning is asserted word for word) and `optimize_config` (the CLI).

Not done, as planned: slice 2 and later, the `ir-v1.md` amendment, and the once-at-the-end validation of a normal
build (the pipeline can validate after every pass for tests; the CLI already validates the module once).
