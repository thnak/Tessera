# Codegen areas

The C++ code generator lives in `src/compiler/codegen/` and is split into fourteen **areas**. Each
area is a folder under `src/compiler/codegen/src/` and its own static library, so an edit rebuilds its
own area and the areas above it, not the whole generator. The split replaced one flat folder of 213
files and one `tessera_codegen` library on 2026-12-19; the measured effect is in
[the implementation-log entry](implementation-log/codegen-areas-2026-12-19.md).

Codegen reads the IR only (AGENTS.md non-negotiable 4): every area links `tessera_ir` and nothing
else from the project. The one public header is
`include/tessera/compiler/codegen/codegen.hpp` (`generate()`, `scaffold()`, `required_bindings()`,
`codegen_warnings()` and the option and embed types); everything under `src/` is private.

## Areas, bottom to top

An area may include and link only the areas beneath it.
[`scripts/check_codegen_layering.py`](../../scripts/check_codegen_layering.py) (the `codegen-layering`
gate) enforces the include and link rule; the area `CMakeLists.txt` files carry the link edges, listed
here as the direct (transitively reduced) dependencies.

| Area | Library | Links | .cpp | private .hpp |
|---|---|---|---|---|
| `core` | `tessera_codegen_core` | `tessera_ir` | 8 | 11 |
| `expr` | `tessera_codegen_expr` | `core` | 14 | 4 |
| `reads` | `tessera_codegen_reads` | `expr` | 4 | 3 |
| `plan` | `tessera_codegen_plan` | `reads` | 11 | 11 |
| `events` | `tessera_codegen_events` | `plan` | 7 | 5 |
| `elements` | `tessera_codegen_elements` | `events` | 7 | 1 |
| `hooks` | `tessera_codegen_hooks` | `elements` | 27 | 27 |
| `forms` | `tessera_codegen_forms` | `events` | 7 | 2 |
| `media` | `tessera_codegen_media` | `events` | 8 | 6 |
| `props` | `tessera_codegen_props` | `hooks` | 8 | 4 |
| `nodes` | `tessera_codegen_nodes` | `forms`, `media`, `props` | 13 | 13 |
| `children` | `tessera_codegen_children` | `nodes` | 15 | 10 |
| `component` | `tessera_codegen_component` | `children` | 8 | 8 |
| `module` | `tessera_codegen_module` | `component` | 6 | 4 |

What lives where:

- **core**: the deterministic C++ writer (`CppWriter`), IR type and name spelling, literals, the
  `#line` map, the IR lookups and small predicates every emitter asks (`find_component`,
  `instance_member`, `observes_size`, ...), locator ids and record hashes. The vocabulary types
  (`ExprEmission`, `ComponentInstance`, `DynamicText`) are in `core/codegen_internal.hpp`.
- **expr**: one IR expression to one C++ expression: the `emit_expr` switch and its operand, call,
  message, list, map and initializer pieces, value typing and the expression hoister.
- **reads**: which cells and props a binding reads (the dependency masks) and the dirty-bit naming.
- **plan**: the dynamic plan (`DynamicPlan`), the walk that builds it, its queries, the collectors of
  dynamic text and element metadata, and the build-time name tables.
- **events**: scene event adapters, payload records, handler captures, controlled inputs, size
  observation, the stop/prevent flags.
- **elements**: generated `<CustomElement>` mounting, prop bags and event/input sink dispatch.
- **hooks**: handler actions and the hook surfaces they reach (services, stores, timers, resources,
  mutations, async effects, behaviors, storage, environment, focus) and the per-item instance
  lifecycle calls.
- **forms**: form-state binding, field rules, submit and reset buttons.
- **media**: images, vector paths, gradients, strokes and canvases.
- **props**: component instances and their props: collection, application, record props, provider push
  and forwarded context.
- **nodes**: one IR node into `build()`: element kinds, attributes, behaviors, overlays, stages, flow
  figures, markdown, composition, slots and Suspense.
- **children**: the dynamic child sets of a node and `apply_state()`: conditionals, lists, presence,
  virtual and windowed lists, per-item content.
- **component**: one component: the generated header and source, the base reshaping, lifecycle and
  snapshot.
- **module**: `generate()`, `scaffold()`, the types header and the stylesheet, theme and vector-asset
  embeds.

## Where the recursion is

The emitters are mutually recursive, and the area order puts that recursion where it belongs: the
expression switch calls itself (`expr`), and a node emits its children and a child set emits nodes
(`nodes` and `children`). The old flat library was one 119-file strongly connected component in
the symbol graph. What made it one were small definitions in the wrong file, not real recursion:
`CppWriter::line` lived in `codegen.cpp`, `instance_member` in the composition emitter,
`static_text_value` in the interpolation pass, `callback_prop_type` in the props emitter. Those moved to
the area that owns them or below it; no shim, no callback seam. What is left is two genuine
cycles, kept whole inside an area: `emit_node` with the suspense, composition, slot-list and
item-capture emitters (`nodes`), and the expression switch with its pieces (`expr`).

## Linking the areas

`tessera_codegen` is an `INTERFACE` umbrella over `tessera_codegen_module`, which links every area
beneath it. A target that calls `generate()`, `scaffold()` or `required_bindings()` links it. A target that
needs one piece links the area: the read-set tests link `tessera_codegen_plan`, the hoister test
`tessera_codegen_expr`, the static-name and ARIA-constant tests `tessera_codegen_plan`, the layering
test `tessera_codegen_core`. Find what a target needs with `nm -u` over its objects against the area
archives; a missing area is an undefined-symbol link error, an extra one only costs relinks.

Area libraries link their lower areas `PUBLIC` (their headers include the lower headers) and only
`core` links `tessera_ir`. The gate fails an area that links the umbrella, a higher area or a
library outside the generator.

## Include conventions

- The public header is the only one under `include/`: `#include "tessera/compiler/codegen/codegen.hpp"`.
  There are no forwarding headers at the old flat paths.
- Private headers live next to their source in `src/compiler/codegen/src/<area>/`. Inside the same
  area they are included by bare name; from another area as `"<area>/<name>.hpp"` (every area
  library has `src/compiler/codegen/src` as a private include root).
- A header declares only the functions its own area defines. `core/codegen_internal.hpp` declares the
  vocabulary and the core functions; the expression emitters are declared in `expr/emit_expr.hpp`, the
  plan in `plan/emit_dynamic.hpp`, and so on.
- Tests include private headers (`reads/binding_reads.hpp`, `plan/emit_static_names.hpp`) only when
  they test an internal seam, and add `src/compiler/codegen/src` as an include directory.

## Adding or moving a file

1. Put the header and source in the area whose dependencies they already need. If the include would
   point upward, the code belongs in the higher area (or the dependency in a lower one). A function
   that two areas ask for and one defines too high moves down, to the lowest area that is not below
   any of its own dependencies.
2. Add the `.cpp` to that area's `CMakeLists.txt`; a new area also needs an entry in `AREAS` in
   `check_codegen_layering.py`, in the `foreach` of `src/compiler/codegen/CMakeLists.txt` and a
   `src/<area>/CMakeLists.txt` with its own library.
3. Run `python scripts/check_codegen_layering.py`. A link cycle the include rule cannot see (a
   function declared in one area and defined in another) shows up as an undefined symbol when a
   test links; fix it by moving the definition next to its declaration.
4. Generated output must not change: the codegen goldens (`tests/golden/codegen`) and the generated
   gallery sources are the check.
