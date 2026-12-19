# Generator writes (2026-12-19)

Part of the [implementation log](../implementation-log.md). The
[style consumers](style-consumers-2026-12-19.md) step left about half of every style edit's rebuild in
code that has nothing to do with style: an edit relinks `tessera_codegen`, which re-runs the
build-time generators, and generators that rewrite an unchanged output move its mtime, so ninja
recompiles and relinks everything downstream. This step makes every build-time generator write only
when the content differs.

## What changed

- **One helper.** [`tessera::detail::write_if_changed`](../../../include/tessera/detail/write_if_changed.hpp)
  (header-only, `include/tessera/detail/`) compares the target's bytes with the new text, skips an
  identical file, and otherwise writes a sibling temp file and renames it over the target. The temp
  name carries the process id: two generators share an output directory (and its
  `automation.manifest.json`) and ninja runs them in parallel, so a fixed temp name made one rename
  fail. It creates no directories. Tests: `write_if_changed_tests` (no-op keeps the mtime, longer,
  shorter and same-length replacement, empty and binary text, a missing parent and a directory at the
  target fail and leave the old state, no temp file left behind).
- **`tessera_codegen`** writes through it everywhere it writes a file: the generated bases and
  manifests, `--emit-ir`, `--style-coverage`, `--emit-library-cpp` (also `tessera_library_ir_gen`), the
  `--amalgamate` unit, `--list-outputs`, the diagnostics document, the i18n catalogs, the scaffolded
  developer files and `--codemod-forms --in-place`. Before this step the generated bases already
  compared first; the amalgamation, IR, list-outputs and library-component writers did not.
- **The 40 build-time emitters** in `tests/unit/` (`codegen_*_emit`, `library_*_emit`, `tour_tsx_emit`,
  `static_stylesheet_corpus_emit`, the shared `codegen_record_prop_pipeline.hpp`) all used a bare
  `std::ofstream`, so each re-run rewrote every generated header and the tests that include it were
  recompiled. They use the helper too.
- Not touched: `cmake/embed_assets.cmake` already writes through `configure_file`, which skips an
  identical file; the shader (`glslc`) and `wayland-scanner` commands depend only on their inputs, never
  on `tessera_codegen`; the Direct3D 12 and Metal embed scripts do not run on this lane; the
  `tools/theme`, `tools/icons`, `tools/schema_dump`, `tools/identity` and `tools/fmt` writers are not part
  of any build graph.

## Measured (Linux box, ccache off, `-j26`, `ci` preset, touch one leaf `.cpp`)

| Edit | Relinked executables before | after | Objects compiled before | after | Custom commands re-run before | after | Wall before | after |
|---|---|---|---|---|---|---|---|---|
| `theme/theme_solve.cpp` | 534 | 268 | 56 | 1 | 71 | 27 | 30.3 s | 4.9 s |
| `values/computed_value.cpp` | 1154 | 908 | 58 | 1 | 72 | 28 | 34.4 s | 9.4 s |
| `selector/selector_match.cpp` | 1152 | 906 | 57 | 1 | 72 | 28 | 33.7 s | 13.9 s |
| `color/color_oklch.cpp` | 1164 | 920 | 58 | 1 | 72 | 29 | 37.8 s | 16.4 s |
| `properties/computed_style.cpp` | 1149 | 903 | 57 | 1 | 72 | 28 | 36.4 s | 23.5 s |

The 246 to 266 relinks saved per edit are the emitters and generated-code tests that were relinked
because a regenerated (but identical) header made their object look new; what remains is the real
link closure of the edited area.

## What remains

- About 27 generator commands still run after a `tessera_codegen` relink. They depend on the
  `tessera_codegen` executable, and CMake's link rules are not `restat`, so ninja cannot see that the
  relinked binary is byte-identical. Each takes tens of milliseconds, writes nothing, and the
  `restat` of the custom command prunes every downstream compile and link; the cost is the commands
  themselves (a few seconds in total at `-j26`).
- The remaining relinks are style consumers; narrowing them is the layout/paint/text seam of the next
  step.
