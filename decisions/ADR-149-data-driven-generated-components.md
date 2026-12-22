# ADR-149: Data-driven generated components

- Status: Proposed
- Date: 2026-12-19
- Area: compiler
- Issues: #1893
- Evidence: Phase 0 baseline (2026-12-19, Clang 21, `-O3 -DNDEBUG`, no PCH): `WaveCPage.g.hpp` 5,507 lines, 88 static nodes, 684,376-byte object, 27.8 s to instantiate; `Countdown.g.hpp` 5,073 lines, 29 nodes, 304,016-byte object, 6.9 s. The row-table runtime and its test are [`component_template.hpp`](../include/tessera/ui/scene/component_template.hpp), [`component_template.cpp`](../src/ui/scene/component_template.cpp) and `component_template_tests`. The Phase 0 emitter exists behind `--data-driven-template` (off by default): it captures a fully static View/Text subtree as one `constexpr` table (`src/compiler/codegen/src/nodes/emit_template.cpp`, `codegen_template_tests`). On the gallery closure that strict rule captures 6 nodes in 4 of 42 components (WaveCPage 1 of 88, Countdown 0 of 29), and TU time and object size are unchanged within noise. Hand-gutted copies bound the ceiling: removing `build()` saves 0.4% (Countdown) and 7.8% (WaveCPage); `build` + 8 item builders + `apply_state` together save 11% (Countdown); `apply_props` alone saves 7% and 14% of WaveCPage's object; the engine-header include floor is 3.07 s of Countdown's 6.9 s and the generated header's own parse is 0.44 s. Static node construction is not where generated-header compile time goes: a table cannot remove the per-instance `apply_props` and child `build` calls. Numbers in [build-time-analysis.md](../docs/design/build-time-analysis.md) Phase D.
- Related: [ADR-040](ADR-040-generated-base-and-developer-class.md) (generated base and developer class), [ADR-085](ADR-085-typed-style-values.md) (typed style values), [ADR-120](ADR-120-build-time-names-and-style-tables.md) (build-time names and style tables), [ADR-140](ADR-140-tsx-interpreter-tier.md) (interpreter tier), [ADR-148](ADR-148-foundation-value-layer.md) (foundation value layer), [compiler.md](../docs/design/compiler.md) section 11.

## Context

Compile cost grows with application size because generated code is *code*. `WaveCPage.g.hpp` is
5,878 lines from 411 lines of TSX: `apply_props` is 37% (158 prop blocks, 145 of them constants that
need no dirty tracking), `build` is 719 lines, `apply_state` 307, and every child component adds
about eight lifecycle lines. The same pages compile once per translation unit that includes their
base, and the component PCH only hides the framework headers, not the generated bodies.

The content of almost all of that code is known when the compiler runs: a static node tree with
constant attributes, constant props, class lists, and a small set of expressions that read state.
Only the expressions and the developer's bindings are genuinely dynamic. Emitting the known part as
C++ hands the same information to every build of every application, and the C++ compiler must parse,
instantiate and optimise it again.

The owner direction on issue #1893 accepts a large architecture change, with one constraint: the
compiler's own speed and ability must not regress, and the generated application's steady-frame
behaviour (no hidden allocation on the hot path, the 40-byte `InlineStyleDeclaration`) is fixed.

## Decision

1. **A static template is data.** The generated `<Name>.g.data.cpp` holds one `constexpr`
   component template: one row per node with kind, parent index, element/class symbol, id, role,
   aria and event slot, plus the constant prop rows. One framework `instantiate(template, node)`
   builds the tree. Constant props and node attributes are applied by framework functions from the
   same table; only expressions that read state or props stay as generated code.
2. **A non-template core compiled once.** The component core (props, state, `build`, `apply_*`) is a
   non-template class defined in `<Name>.g.cpp`; the `gen::<Name>Base<Self>` header is a thin layer
   that forwards to it, and handlers and bindings are reached through a small slot table. The
   compile-once pair (`extern template` in the header, `template struct` in the developer `.cpp`)
   stays. The header keeps declarations only; bodies leave it.
3. **Split the generated output by kind.** `<Name>.g.hpp` declares, `<Name>.g.cpp` holds dynamic
   bodies, `<Name>.g.data.cpp` holds tables. An edit recompiles only the part that changed, and the
   data unit is cheap to compile. A per-project unit may hold tables shared by several components.
4. **The foundation value layer is the value vocabulary.** Table values are `PropertyId` plus the
   typed value types of ADR-085/ADR-148; the applier is the same one the stylesheet engine uses.
   No table row allocates on apply; aggregates live in the process-wide tables.
5. **Child lifecycle is a framework list.** A child component row instantiates and schedules through
   one framework helper, replacing the per-child lines in every generated file.
6. **Source mapping is preserved.** Every table row carries its TSX file/line/column, and the
   generated units keep the existing `#line` directives so a diagnostic or debugger frame still
   points at the TSX statement.

## Consequences

- Generated text per component falls sharply, and the C++ compiler parses declarations and
  expressions instead of whole trees. The expected effect is a smaller per-component TU and a
  gallery cold build that scales with bindings rather than nodes.
- A generated frame is harder to step through than straight-line code; the line map and a
  readable `--dump-template` mode are the mitigation, and the issue flags this as a risk.
- `instantiate()` runs at mount time instead of the generated straight-line `build`; it must stay
  within the steady-frame and fixed-step budgets. This is measured before the decision moves from
  Proposed to Accepted.
- The codegen golden corpus changes shape. The goldens are regenerated once and the codegen tests
  assert the table form; the runtime tests keep asserting behaviour.
- Web and Wasm are out of scope for this decision; the native pipeline is the target.

## Result of the second slice (2026-12-22)

Behind `--data-driven-template`; numbers and method in
[data-driven-components.md](../docs/design/data-driven-components.md#measurements).

- **Item 2 is implemented.** The slot table has one function pointer per `bind::` id and is passed to the
  core's constructor. The layout is not frozen until this ADR is accepted.
- **Item 1's prop rows are implemented as direct assignments**, one block per component, because a
  `constexpr` table with an applier was not smaller. Static node rows are no longer a goal (owner, 2026-12-21).
- **Item 5 was prototyped and is not kept**: the gallery objects grew by 3% with no compile-time gain.
- **Item 3 is reduced** to `<Name>.g.hpp` and `<Name>.g.cpp`; there is no table to put in a data unit.
- The default output's bodies were `inline`, which defeated its `extern template`. The word is removed
  (owner, 2026-12-22), which gives most of the WaveCPage compile gain without this ADR. What the core
  still adds is smaller objects and a body-only edit that recompiles one unit.

## Phases and gates

- **Phase 0 (measure):** done 2026-12-20: the row runtime, the `--data-driven-template` emitter and
  `codegen_template_tests`. The strict static-subtree rule does not move compile time, and the
  ceiling probes put the seconds in `apply_props` (per-instance prop tables), the child `build`
  calls and the engine-header floor. The next slice is therefore decision items 1's prop rows and
  2/5's non-template core and child list, not static node rows.
- **Phase 1:** this ADR accepted; table format and slot layout frozen.
- **Phase 2:** framework runtime (`instantiate`, prop applier, child list) with tests, on
  `tessera_value` and the scene API, keeping the hot-path rules.
- **Phase 3:** codegen emits tables and slots; shrink `apply_list`, `build`, `apply_state`; split the
  generated files; regenerate goldens and the gallery.
- **Phase 4:** full ctest, pixel goldens, MSVC, gallery from-scratch time and binary size; a
  generated-size budget gate.

## Alternatives considered

- **Keep the current emitter and lean on compiler flags** (the PCH and `-O2` work): already landed;
  it buys a constant factor and does not change the per-node cost.
- **A fluent builder instead of tables:** the issue expects it to be no better than today's
  straight-line code and asks the spike to include it as a control.
- **Run everything through the ADR-140 interpreter:** removes the C++ compile from the inner loop
  entirely, but its hot reload is not implemented and it trades steady-frame predictability for
  interpretation; the table form keeps AOT code for the dynamic parts.
