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
applier was measured beside this form and is not smaller ([Measurements](#measurements)).

## Tests

`core_parity_tests.cmake` compiles existing runtime tests a second time, unchanged, against the data-driven
output of the same modules (`codegen_*_core`, `library_*_core`): bindings, effects, scheduling, context
handlers, slots, per-item callbacks, behaviors, media elements and two library controls. `codegen_core_*_fails` hold the
contract; `codegen_template` holds the text.

## Measurements

2026-12-22, Clang 21, `ci-clang` (`-O3`), Linux. CPU seconds per translation unit are the lowest of three
interleaved single-job runs on a shared machine; object sizes are exact. "Default" is the output of that
day, whose member definitions were `inline`; "strong default" is without the word, which **is the default
output since then** ([compile once](../architecture/implementation-log/codegen-compile-once-2026-12-19.md)).

| | Default | Strong default | Data-driven |
|---|---|---|---|
| WaveCPage, generated lines | 5,507 | 5,507 | 772 `.hpp` + 2,894 `.cpp` |
| WaveCPage, compile CPU | 28.95 s | 10.14 s | 6.38 s `.g.cpp` + 2.08 s `.cpp` |
| WaveCPage, objects | 684,376 B | 666,256 B | 329,912 B |
| Countdown, generated lines | 5,073 | 5,073 | 772 `.hpp` + 4,173 `.cpp` |
| Countdown, compile CPU | 4.72 s | 4.75 s | 4.62 s + 0.26 s |
| Countdown, objects | 304,016 B | 304,016 B | 251,416 B |
| Gallery (196 components), objects | 16.89 MB | 16.72 MB | 11.79 MB |

- **Where WaveCPage's time went.** Every default member definition was `inline`, and `extern template` does not
  suppress the implicit instantiation of an inline function. Each parent therefore instantiated and optimised
  the bodies of its children again, and the compile-once pair of ADR-040 had no effect. Most of the gain is
  that one word; the core gets it because its bodies are not in a header.
- **Clean gallery build.** The core has two units per component (392, not 196). Total CPU was 362-475 s
  against 437-492 s for the default and 345-427 s for the strong default, on a loaded machine: a small gain,
  and none over the strong default.
- **Incremental build.** From the include graph (not timed), an edit that changes only bodies recompiles one
  unit instead of every includer: 17 page units for Button, 19 for Icon and Spinner, 3 for Dialog.
- **Constant props** take WaveCPage from 4,457 to 2,894 body lines and its objects from 355,072 to 329,912
  bytes; the gallery goes from 12.00 to 11.79 MB. Countdown has no child instances and does not change.
- **Code generator.** The whole gallery takes 0.72 s with the previous binary, 0.75 s with this one and
  0.73 s with the switch on (lowest of seven; the medians overlap).

Runtime, median of 400 samples, as the range over three interleaved rounds (the first default round ran
under heavy load and is left out); the allocation counts are the same in both forms:

| | Default | Data-driven |
|---|---|---|
| WaveCPage construct and build | 2,519-2,549 us | 2,531-2,615 us |
| WaveCPage attach, mount, flush | 37-40 us | 41-43 us |
| WaveCPage `update()`, all dirty | 0.27 us | 0.12 us |
| WaveCPage state change and flush | 1.91-1.94 us | 1.82-1.83 us |
| Countdown construct and build | 19.4-22.1 us | 17.0-17.2 us |
| Countdown `update()`, all dirty | 2.80 us | 1.14 us |
| Countdown prop change and flush | 3.57-3.60 us | 0.94-0.95 us |
| Idle flush | 3 ns | 3 ns |

Countdown's update runs the same statements in both forms. The default's hoisted expression helpers are weak
symbols, so the compiler may not infer that they are pure and evaluates them again (155 call sites); as
strong symbols of the core, 47 call sites remain. The gain follows the number of hoisted expressions and is
not a general figure. WaveCPage's mount is up to about 3 us slower in the median.

## Tried and not kept

- **Framework child list** (ADR-149 decision item 5). The per-child lifecycle lines are 2,282 of 142,973
  body lines, for 441 instances in 59 of 196 components. A list with an operations table per child type made
  the gallery objects 360 KB (3%) larger, WaveCPage 10 KB smaller, and did not change compile CPU.
- **Prop rows as a table** (item 1). Over the core, the gallery's text and read-only data were 160,996 bytes
  for WaveCPage with direct assignments and 163,388 with a `constexpr` table and one applier; its object was 2 KB
  smaller and the gallery total equal. The assignments keep type checking and need no applier.
