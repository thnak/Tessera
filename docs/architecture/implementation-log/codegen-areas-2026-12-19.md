# Codegen areas (2026-12-19)

Part of the [implementation log](../implementation-log.md). `src/compiler/codegen/src` was one flat
folder of 213 files (137 `.cpp`, 76 private headers) built as one `tessera_codegen` library, with
one public header. It is now fourteen area folders and fourteen static libraries; the layout, the
dependency table and the rules for adding a file are in
[`architecture/codegen-areas.md`](../codegen-areas.md).

## What changed

- **Move.** Every file went through `git mv` into `<area>/` (history follows; 211 of the files are
  detected as renames). Includes were rewritten mechanically: a header of another area is
  `"<area>/<name>.hpp"`, a header of the same area a bare name. The five tests that include a private
  header, the docs and the ADR metadata links were updated; there are no forwarding headers.
- **Areas** were derived from the include graph and the `nm` symbol graph of the old archive, not from
  name prefixes. The symbol graph was one strongly connected block of 119 of the 137 translation units;
  the include graph alone had almost no cycle, so the block was made of definitions in the wrong file,
  not of real recursion. The areas are the bottom-to-top order that leaves the fewest such definitions
  upward (a prototype of the assignment printed every upward edge and its symbol; the final
  assignment has none).
- **Definitions moved, not shimmed.** `CppWriter::line/open/close` out of `codegen.cpp` into
  `core/emit_writer.cpp`; the IR lookups and small predicates (`find_record_type`, `find_component`,
  `find_module_component`, `instance_member`, `reads_prop`, `state_seeded_name`,
  `literal_string`, `parse_automation_id`, `slot_ident`, `slot_entries_count`,
  `observes_size`/`component_observes`, `innermost_record_name`, `find_local`,
  `fail_unsupported`) into `core/emit_common.cpp`; `item_table_prefix`, `virtual_integer_literal`,
  `list_parks_rows`, `list_is_windowed`, `plan_has_*` and `list_locals` into
  `plan/emit_dynamic_plan_query.cpp`; `callback_prop_type` into `events/emit_event_payloads.cpp`; the
  stop/prevent-default flags into `events/emit_event_flow.cpp`; `has_transition_surface` and
  `emit_run_marked_set` into `hooks/emit_transition.cpp`; `emit_resource_ref` into
  `expr/emit_expr_calls.cpp`; `emit_dynamic_item_structs_with_captures` into
  `children/emit_dynamic_header.cpp`; `uses_record_types` into `component/emit_header.cpp`.
- **Two files split.** `interpolation.cpp` into the collection half (`plan/emit_dynamic_collect.cpp`:
  dynamic text and element metadata sites) and `children/interpolation.cpp` (`apply_state()`), and
  `emit_component.cpp` (506 lines, over the 500 hard limit) into `component/emit_component.cpp` (193)
  and `component/emit_source.cpp` (394). `hooks/emit_async_effects.cpp` was nudged back under 500 after
  the include rewrite.
- **Hub headers dissolved.** `codegen_internal.hpp` (491 lines) and `emit_dynamic.hpp` (476)
  declared functions defined in thirty files of other areas. Each declaration now sits in the header
  of the file that defines it (49 relocations); an area header declares only its own functions.
- **Includes cleaned.** A trial compile of every translation unit with each project include removed one
  at a time dropped 193 includes nobody used. (The same trial over headers breaks their dependents'
  transitive reliance, so headers were left as the relocation produced them.)
- **Libraries.** `tessera_codegen_<area>` per area linking the area beneath it; `tessera_codegen` is an
  `INTERFACE` over `tessera_codegen_module` so no consumer's CMake had to change. The five tests that use
  an internal seam link the area they exercise (`plan`, `expr`, `core`).
- **Gate.** `scripts/check_codegen_layering.py` (`codegen-layering` in `gates.py`) with unit tests.
- **Two failing layering tests fixed.** `codegen_layering` and `ir_layering` failed on
  `emit_vector_gradient.hpp` including `tessera/compiler/svg_gradient.hpp`. That header is the
  standard-library-only gradient descriptor the `<svg>` rewrite and codegen share, so both tests now
  allow it (like `spelling.hpp` and `image_capabilities.hpp`) and recognise the `<area>/x.hpp` include
  form; `codegen_layering` checks that `core` links exactly `tessera_ir`.

## Measured (Linux box, ccache off, `-j26`, `ci` preset, Release, GCC)

| Measure | Before | After |
|---|---|---|
| Codegen library from scratch (objects / wall / CPU) | 137 / 24.4 s / 536 s | 143 / 24.9 s / 542 s |
| Touch a leaf `.cpp` in `media`, `nodes` or `module`: objects / executables relinked | 1 / 216 | 1 / 211 |
| Touch an `expr` leaf: executables relinked | 216 | 215 |
| Touch a `plan` leaf: executables relinked | 216 | 214 |
| Touch a `core` leaf: executables relinked | 216 | 216 |
| Sum over private headers of codegen objects including it | 1661 | 1463 |
| `emit_events.hpp` / `emit_controlled.hpp` reach | 81 / 81 | 59 / 60 |
| `emit_custom_elements.hpp` reach | 65 | 22 |
| `emit_dirty.hpp` / `binding_reads.hpp` reach | 73 / 76 | 68 / 71 |
| `emit_dynamic.hpp` reach | 62 | 60 |
| `codegen_internal.hpp` reach (core header; six more core-or-higher files exist) | 134 of 137 | 139 of 143 |

Honest reading: **the split does not make the codegen compile faster from scratch** (the translation
units are the same; the six new ones add 6 s of CPU), and **relinks barely move**, because almost
every executable that links codegen calls `generate()`, which needs every area. Only the five
narrowed tests (binding reads, hoister, static-name hash pin, ARIA constants, layering) stop
relinking when a higher area changes. What the split buys is smaller header reach (the hub headers no
longer drag unrelated areas: -12% summed reach, and a custom-element edit now rebuilds 22 objects
instead of 65), an archive of 4-27 objects to rebuild instead of 137, and a gate that keeps the
direction from eroding. A real relink win needs a second consumer of the generator that wants less
than `generate()` (a "check only" or "list outputs" tool); none exists today.

## Verification

- Generated output is unchanged: the 388 generated sources of the `ci` build tree (the gallery sample,
  the codegen fixtures, the TSX and add-on tests, regenerated from a clean tree by the new
  `tessera_codegen`) are byte-identical to the ones the old binary wrote, and the committed codegen
  goldens pass.
- Full `ci` build with warnings as errors: 0 failures. `scripts/gates.py`: all 26 gates pass
  (`format-version` with the pinned clang-format 22.1.3 first on `PATH`).
- `ctest --preset ci`: 23 of 1846 fail, all of them in the 25 that fail on the untouched tree
  (`codegen_layering` and `ir_layering` now pass). No new failure.
