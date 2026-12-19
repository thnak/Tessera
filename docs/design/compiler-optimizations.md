# Compiler optimizations: what exists, where it lives, what is missing

Part of [compiler.md](compiler.md). An inventory of every optimization and derived analysis the compiler has on
2026-12-07 (`main` at `8c6a7720d`), taken from the code, so that new ones are added to a structure and not beside
it. The proposal that follows from the gaps in section 3 is [ADR-097](../../decisions/ADR-097-compiler-analysis-and-pass-pipeline.md).

Pipeline ([compiler.md](compiler.md) section 2): parse, Tier-1 rules, lowering, IR validation, codegen, and the
**optimize stage** of ADR-097 slices 0 and 1: an ordered list of named passes over the IR with cached analyses,
remarks and a switch per pass ([implementation notes](../../decisions/ADR-097-compiler-analysis-and-pass-pipeline.md#implementation-notes);
user-facing keys in [compiler-config-v1.md](../specs/compiler-config-v1.md)). The inventory below was taken before
the stage existed; the rows it changes say so. The stage lives in `src/compiler/ir/` (`optimize_*.cpp`,
`tessera/compiler/ir/optimize/`), and the list of passes is `optimize_standard_pipeline.cpp`. Today it has two passes.

## 1. Inventory

"Kind" is **rewrite** (changes the program), **analysis** (derives a fact, changes nothing), **strategy** (a choice
inside the generated C++), or **check** (reports, changes nothing).

| Stage | What | Kind | Where | Visible to the author |
|---|---|---|---|---|
| Front end | Custom hooks expanded into the component | rewrite | `analyzer/src/hook_expansion_*.cpp` (ADR-065) | no |
| Front end | Shims rewrite `Routes`, `Store`, i18n, `NavLink`, tables before analysis | rewrite | `analyzer/src/shim_*.cpp` | no |
| Front end | SVG shapes turned into path geometry at build time | rewrite | `analyzer/src/svg_*.cpp` | no |
| Rules | Dependencies of effects and memos | analysis, check | `rules/src/effect_deps.cpp`, `memo_deps.cpp` | diagnostics |
| Optimize | Which `.map` lists may be windowed: the **`windowing` pass**, run from lowering once the project is lowered (slice 1) | analysis, rewrite (clears the `windowing` mark) | `ir/src/optimize_windowing.cpp` (ADR-087); the `windowing` attribute of a parent stays in `lowering/src/windowing.cpp` | `TESSERA_WINDOWING_INELIGIBLE` warning; `--remarks` |
| Optimize | Dead-hook elimination: the **`dead-hooks` pass** removes write-only state, empty inline effects, uncalled mutations and unreachable handlers (issue #1559 item 4) | rewrite, check | `ir/src/optimize_dead_hooks*.cpp` | `TESSERA_HOOK_NO_EFFECT` warning; `--remarks` |
| Optimize | Selectors that see sibling position (conservative CSS scan), the `sibling-sensitive-selectors` analysis of the pipeline | analysis | `ir/src/optimize_windowing_selectors.cpp` | no |
| Lowering | Size and member count of records | check | `lowering/src/record_cost.cpp` (#1392) | warnings |
| Lowering | Inline `style` objects checked and normalized to the shared style table | rewrite | `lowering/src/style_lowering.cpp` | diagnostics |
| IR | Which Suspense boundary covers which resource | analysis | `ir/src/suspense_reads.cpp` | no |
| IR | Structural and type validation | check | `ir/src/validate_*.cpp` | diagnostics |
| Codegen | Cells and props each binding reads, as dependency masks; a binding runs only when `dirty_.intersects(mask)`; an unseen read counts as reading everything | analysis, strategy | `codegen/src/binding_reads*.cpp`, `emit_dirty.cpp` (ADR-056) | no |
| Codegen | Field-wise record hash and prop hash guards, no allocation on an unchanged prop | strategy | `emit_record_hash.cpp` (ADR-051) | no |
| Codegen | Keyed list: hash the key list first, reconcile by key, hash each item's content, repaint only on change; rows removed by the filter are parked and revived (`ParkedRows`, at most 512) | strategy | `emit_list.cpp`, `emit_dynamic_header.cpp` (ADR-095) | no |
| Codegen | Static children built once, dynamic groups described by a `DynamicPlan` | analysis, strategy | `emit_dynamic_plan*.cpp`, `emit_dynamic.hpp` | no |
| Codegen | Conditional branches attach and detach by position; a conditional component instance is built on its first show | strategy | `emit_conditional.cpp`, `emit_composition.cpp` (`mark_lazy_branches`, ADR-080) | no |
| Codegen | A state setter marks the component dirty only when the value changed; updates run once per scheduler flush | strategy | `emit_schedule.cpp` | no |
| Codegen | TSX line map into the generated file | strategy | `emit_line_map.cpp` | debugger |

## 2. How `items.filter(p).map(...)` flows today

1. `lowering/src/call_lowering.cpp` (`lower_filter`) accepts `list.filter(item => <bool>)` (ADR-066 item 3): one
   arrow, one parameter, a single expression. It builds `ir::ExprKind::ListFilter` with the list, the item name and
   the predicate.
2. `ir/expr.hpp` (`is_list_source`, `list_source_ref`) lets a `loop` repeat over a `Ref` or a `listFilter`,
   `listSlice`, `listSort`, `listMap`, `listConcat` or `unique` derivation of an allowed source, or a
   `mapKeys` call (issue #1533). The validator and codegen share the predicate.
3. `codegen/src/expr/emit_expr.cpp` emits the filter as `tessera::ui::filter_list(list, [&](const auto& item) {...})`:
   a **new vector** each time the expression is evaluated.
4. `emit_list.cpp` reconciles that vector by key against the row table: a key that left is parked (ADR-095), a key
   that is new is revived from the park or built.

So the compiler already recognizes the pattern. What it does with it is "membership": a hidden row is removed from the
scene and, past 512 rows, destroyed. Nothing says the filter is only hiding rows that exist.

## 3. Gaps

- **No stage for IR-to-IR work** (closed by slice 0). The one rewrite on IR, `decide_windowing`, ran inside lowering
  as a post-pass because there was nowhere else to put it. It is now the first pass of the stage, still called from
  `lower_project` because its warnings and result belong to the lowered module every caller receives.
- **Analyses are private to where they were first needed.** Binding reads and `DynamicPlan` are in codegen, Suspense
  reads in IR; only the selector scan has moved behind the `AnalysisManager` (slice 1). A new pass cannot ask for "the sibling-sensitive selectors" or "the
  loop source facts" without including another component's internals.
- **Decisions are invisible** (the mechanism exists: remarks, `--remarks`). Only windowing reports why a list was not optimized. A rewrite that did not fire (a
  predicate the compiler could not prove pure, a key that is not stable) leaves no trace.
- **No uniform way to prove a rewrite equivalent.** The evaluator (`src/compiler/eval`) runs IR expressions and
  actions and tests already compare it with generated code, but it does not run node trees; each optimization has
  invented its own test.
- **No switch** (closed by slice 0 for passes: `compiler.optimize`, `compiler.passes.<name>`). The optimizations that are
  strategies inside codegen still cannot be turned off.
