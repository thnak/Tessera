# Style seam: computed style below the cascade (2026-12-19)

Part of the [implementation log](../implementation-log.md). After the
[style consumers](style-consumers-2026-12-19.md) step a `values`, `selector`, colour or `properties` edit
still relinked about 1150 executables, because `tessera_layout`, `tessera_paint` and `tessera_text`
called into the `properties` area. This step cuts that dependency: they read a node's style through a
value-only seam and never link the cascade. The first half of the step, making the build-time generators
write only on change, is [its own entry](generator-writes-2026-12-19.md).

## What the layout, paint and text libraries actually used

`nm -u` over the three archives against the style area archives: 25, 61 and 12 undefined symbols into
`properties`, of which every one but a handful was a `ComputedStyle` member (`find`, `find_typed`,
`effective_typed`, `typed_keyword`, `aggregate`, the derived-slot cache) or a free reader of one
(`layout_digest`, `grid_parsed_style`, the text-decoration helpers). The rest was two real cascade
calls: `SceneStyleTree::compute` / `set_container_source` in `layout_settle.cpp`, and
`SceneStyleProvider` and `apply_scroll_style` in paint. Computing the object closure of those readers
inside `properties` showed it was closed except for one function (`normalize_property`, a lower-casing
helper), so the cut is a move, not a redesign.

## The seam

- **A new `computed` style area** (`src/ui/style/computed`, `include/tessera/ui/style/computed`,
  `tessera_style_computed`, between `selector` and `properties`; links `values` and `layout`): `ComputedStyle`
  (extracted from the 500-line `cascade.hpp`), `StyleDefaults` (the table is in `core`; the one
  registry-owned member, `PropertyRegistry::build_defaults`, moved to the registry file),
  `normalize_property`, the typed readers, `layout_digest`, the grid and text-decoration readers, the
  cursor grammar and `SyncMemo`. `cascade.hpp` keeps what produces a style and includes the new header.
  73 files that needed only the value now include `computed/computed_style.hpp`;
  `cascade.hpp` reach fell from 1109 to 781 translation units. The hot-path shape is unchanged: the same
  class, the same copy-on-write storage and 40-byte `InlineStyleDeclaration` (nothing in it moved
  between structs), no new allocation or virtual call on a read.
- **Computed-style-to-scene writers are their own small library**, `tessera_style_apply`
  (`src/ui/style_apply`): `style_apply::apply_scroll_style` with its scroll-snap half and
  `style_apply::sync_interaction_style` write the scene graph from a `ComputedStyle`; they were in
  `properties`/`stylesheet` only by history. They stay a library of their own, not part of
  `tessera_paint`, because they read keyword text and aggregates the way the style engine did: moved
  into `src/ui/paint` they land inside the hot-path-strings gate's scope (`literal-compare`, `parse`)
  and fail it, and the gate does not let an allowlist grow. Paint and frame link it. The cursor diagnostic (`report_unsupported_cursor_value`)
  went to the validator that uses it.
- **`tessera_scene_style`** (`src/ui/scene_style`) is the glue above both sides: `SceneStyleProvider` (the
  paint pass's default `StyleProvider`; the interface stays in `paint_pass.hpp`), `sync_scroll_style` and
  `layout::register_containers` / `layout::install_container_source`.
- **The layout settle loop** no longer holds a `SceneStyleTree`: `LayoutSettle::register_containers` takes a
  `ContainerSheet` (two gate booleans, the `@container` conditions and a function pointer that returns a
  node's computed style) and `container_binding()` hands out the size source for the host to install on
  its tree. Same walk, same order, same gate behaviour; the adapter in `tessera_scene_style` fills it.
- **Links.** `tessera_layout` links `computed` and `query`; `tessera_paint` `style_apply`, `computed`, `text`,
  `values`, `color`, `query`; `tessera_text` `computed` and `text`; `tessera_accessibility` `computed`. Targets that
  had the cascade only through them now name it (the gallery pages, the app host links
  `tessera_scene_style`, and 27 tests).
- **Gate.** `style-layering` (`scripts/check_style_layering.py`, tests in
  `scripts/tests/test_check_style_layering.py`) now also fails an include of a `properties`, `stylesheet`
  or `theme` header from `src/ui/{layout,paint,text,accessibility,scene}` and a link line of those
  libraries that names one of the areas. `nm` over the final archives: `tessera_layout`,
  `tessera_paint`, `tessera_text`, `tessera_accessibility`, `tessera_scene` reference no symbol of
  `properties`, `stylesheet` or `theme`; `tessera_frame` none either (its one use,
  `sync_interaction_style`, lives in `tessera_style_apply`, not in paint).

## Measured (Linux box, ccache off, `-j26`, `ci` preset, touch one leaf `.cpp`)

Relinked executables (of 1807). "Before" is the tree after the generator-writes step (so the codegen
ripple is already gone); the five rows are the ones the task named, plus the two new areas.

| Edit | Before | After |
|---|---|---|
| `theme/theme_solve.cpp` | 268 | 268 |
| `values/computed_value.cpp` | 908 | 908 |
| `selector/selector_match.cpp` | 906 | 627 |
| `color/color_oklch.cpp` | 920 | 920 |
| `properties/computed_style.cpp` (now `computed/`) | 903 | 903 |
| `properties/cascade.cpp` | 903 | 624 |
| `stylesheet/compiled_stylesheet.cpp` | not measured | 368 |

## Honest reading

- **`selector`, `properties` and everything above them drop by about 280 executables (31 percent)**:
  the libraries every scene test links no longer pull the cascade in.
- **`values` and `color` do not move.** They are below the seam: `ComputedStyle`'s typed values and every
  reader are built from them, so a value or colour edit has to reach everything that reads a style.
  The only way to shrink that is a smaller value layer, not a different link graph.
- **`computed/` edits reach what `values` edits reach** (903), by design: it is the reader side.
- **What is left of the 624.** 437 of them link `tessera_animation`, which links `properties` publicly:
  it builds styles from declarations (`CascadeTable::add`, `PropertyRegistry::compute_with_initial`,
  `resolve_variables`, `parse_selector_list`) for keyframe and transition overlays. Removing that is a
  separate design (an animation-side style builder over the computed seam). The other 187 are the
  harness, the app host, the stylesheet tools and the tests that compile a sheet, which really use the
  cascade.

## Verification

- Full `ci` build with warnings as errors: 0 failures. ctest: 24 of 1845 fail, all in the known
  baseline set (`custom_element_host` and `custom_element_semantics`, which failed before, now pass; the
  pixel goldens that run on this lane are unchanged).
- `scripts/gates.py`: all pass except the pinned-`clang-format` PATH check on the box and `source-size`
  on `emit_component.cpp` (506 lines, pre-existing). Include-reach budgets were lowered, and the public
  API baseline records the new headers and the deliberate removals (the moved headers and
  `SceneStyleProvider`/`apply_scroll_style`/`sync_interaction_style` in their old places).
- Windows/MSVC was not built; Wasm was skipped (the Wasm link lists got `tessera_scene_style` blind).
