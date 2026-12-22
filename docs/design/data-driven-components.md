# Data-driven generated components

Status: opt-in, issue #1893. `tessera_codegen --data-driven-template` (`CodegenOptions::data_driven_template`)
selects this output; the default output is unchanged. The decision and its gates are
[ADR-149](../../decisions/ADR-149-data-driven-generated-components.md), which stays Proposed until the
owner accepts the measurements below. The default shape is
[ADR-040](../../decisions/ADR-040-generated-base-and-developer-class.md) and
[`compiler.md`](compiler.md) section 11.

## The non-template core

The default base is a class template over the developer class, so its bodies live in the header. With
the switch a component is two files:

| File | Holds |
|---|---|
| `<Name>.g.hpp` | `gen::<Name>BaseCore` (state, props, accessors, member declarations), `gen::<Name>BaseSlots`, the thin `gen::<Name>Base<Self>`, the `<Name>Contract` concept, the locator ids |
| `<Name>.g.cpp` | every member body of the core, its helpers, the build-time names of ADR-120 |

`emit_core.cpp` reshapes the same legacy texts as `emit_base.cpp`; `base_parts.cpp` takes them apart for
both, so there is one emitter set and the two outputs cannot drift in behaviour.

- **Developer class.** Unchanged: `class X final : public gen::XBase<X>` with the friend declaration, and the
  `extern template` / `template struct` pair in the scaffolded files. No developer file is edited.
- **Slot table.** `XBaseSlots` has one function pointer per `bind::` id. `XBase<Self>` fills a `constexpr`
  table and passes it to the core's constructor; the core calls `tessera_slots_->on_click(*this, event)`.
  The function casts the core back to `Self`, so no object pointer is stored and a component that has not
  been built can still be moved. The cost is one pointer per component and one indirect call per handler or
  effect. A component without bindings has no table.
- **Contract.** The `static_assert` per binding runs where the table is filled, so
  `TESSERA_CG_MISSING_BINDING` is reported when the component is constructed or explicitly instantiated
  (the default base reports it when `build()` is instantiated).
- **Build.** `<Name>.g.cpp` must be compiled into the target. `tessera_add_app()` and
  `tessera_add_component_library()` compile an amalgamation that lists every generated `.cpp`; a
  hand-written target lists the files. `TESSERA_GALLERY_DATA_DRIVEN` builds the gallery this way.
- **Names.** The suffixes keep `Base` in them (`MapBaseCore`, not `MapCore`): lookup inside `gen` would
  otherwise find the core of `Map` where a page means the component `MapCore`.
- **`#line`.** Each file resolves its own markers, so the contract maps to the TSX from the header and the
  mapped statements of the bodies map from the `.g.cpp`.

## Constant props

An owner gives a child instance constants, callbacks and values it computes. In the gallery 970 of the
props are constants and 289 are callbacks; 560 read state or props. The default output writes each constant
behind its own dirty gate and its own `bool`, then marks the child dirty and schedules it.

With the switch the constants and callbacks of a component are one block at the top of `apply_props()`,
behind one flag (`emit_constant_props.cpp`). `apply_props()` first runs at the start of `build()`, before
the child is built or attached: the child's dirty mask is all ones and scheduling a detached component does
nothing, so the block only assigns. Strings and lists of strings go through the out-of-line
`assign_constant()` (`constant_props.hpp`), the list values as `constexpr` arrays. Instances in a lazy branch
or a list item are created later and keep their own passes. A prop that reads a cell keeps its gate and hash.

The assignments are calls, not rows of a table. A `constexpr` row table with a target array and one framework
applier was measured beside this form and is not smaller (below).

## Tests

`core_parity_tests.cmake` compiles existing runtime tests a second time, unchanged, against the data-driven
output of the same modules (`codegen_*_core`, `library_*_core`): bindings, effects, scheduling, context
handlers, slots, per-item callbacks, behaviors and two library controls. `codegen_core_*_fails` hold the
contract; `codegen_template` holds the text.
