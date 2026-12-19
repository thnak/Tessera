# Style consumers (2026-12-19)

Part of the [implementation log](../implementation-log.md). The [style areas](style-areas-2026-12-19.md)
split left `tessera_style` as an `INTERFACE` umbrella that every consumer linked, so an edit to any
area still relinked every style-linked executable. This step narrows the consumers: each target links
the `tessera_style_<area>` libraries it uses, and a gate keeps the umbrella out of new targets.

## Method

- **Link graph.** `cmake --graphviz` on the `ci` build tree gives the direct `target_link_libraries`
  edges (the CMake file API flattens interface libraries and lists transitive target dependencies, so it
  is not usable for "who links what directly"). Edges into executables (`add_dependencies` on a tool)
  are not link edges and are dropped.
- **Needs.** For every target, `nm -u` over its own object files (from `compile_commands.json`)
  against the strong definitions of the twelve area archives gives the areas whose symbols the target
  really calls. The set is reduced by the area dependency table, so a target that needs `values` and
  `properties` links `properties`.
- **Rewrite.** The umbrella token in every `target_link_libraries`, `tessera_add_test_executable
  (... LIBS ...)` and shared list variable was replaced by the reduced area set (about 220
  occurrences in 30 CMake files; the three shared lists use the union of their consumers). `tessera_responsive`, an
  interface library, lost the umbrella outright.
- **Coverage check.** A second pass over every target (not only former umbrella consumers) looked for
  symbols whose archive was no longer reachable: five targets that got style through a library they
  link needed an explicit area (`tessera_appfw_i18n`, `tessera_capsule`, `animation_custom_property_tests`,
  `hook_cost_probe` -> `stylesheet`; `media_query_match_tests` -> `query`), and six tests that got
  `tessera_scene` or `tessera_css_tokenizer` only through `tessera_style_core` / `tessera_style_syntax`
  now name them. No link order, `LINK_GROUP` or cycle workaround is involved: every target declares
  the archives its own objects call.
- **Gate.** [`scripts/check_style_consumers.py`](../../../scripts/check_style_consumers.py)
  (`style-consumers` in `gates.py`, tests in `scripts/tests/test_check_style_consumers.py`) fails a
  CMake target that links the umbrella unless it is in
  [`scripts/style_consumers_allow.txt`](../../../scripts/style_consumers_allow.txt). The allowlist is the
  four Wasm targets (`gallery_web`, `tessera_scene_preview_wasm`, `tessera_canvas_wasm`,
  `tessera_theme_wasm`), which the Linux `nm` analysis does not cover.

## Consumer matrix

1807 executables on the Linux `ci` configuration. "Before" is the umbrella: every one of the 942
style-linking executables reached all twelve areas.

| Area | Executables linking it, before | after | Fewer |
|---|---|---|---|
| core | 942 | 931 | 11 |
| color | 942 | 921 | 21 |
| syntax | 942 | 914 | 28 |
| query | 942 | 914 | 28 |
| values | 942 | 909 | 33 |
| text | 942 | 904 | 38 |
| layout | 942 | 905 | 37 |
| var | 942 | 904 | 38 |
| selector | 942 | 907 | 35 |
| properties | 942 | 904 | 38 |
| stylesheet | 942 | 616 | 326 |
| theme | 942 | 268 | 674 |

Direct links after: 119 targets link `stylesheet`, 48 `properties`, 28 `theme`, 6 `values`, 6 `color`,
5 `query`, 4 `selector`, 3 `syntax`, 2 `layout`, and one each `core`, `text`, `var`; about 40 umbrella
occurrences became no style link at all (tests of header-only code that needed only the include path).

## Measured (Linux box, ccache off, `-j26`, `ci` preset, Release, GCC, mold)

Touching one leaf `.cpp` of an area and running `ninja -k 0` (relinked executables counted from the
build log; "objects" is the edited file plus the generated codegen sources it ripples into).

| Edit | Relinked executables before | after | Wall time before | after |
|---|---|---|---|---|
| `theme/theme_solve.cpp` | 1185 | 534 | 35.1 s | 29.8 s |
| `values/computed_value.cpp` | 1185 | 1154 | 36.0 s | 34.5 s |
| `selector/selector_match.cpp` | 1185 | 1152 | 36.0 s | 34.5 s |
| `color/color_oklch.cpp` | 1185 | 1164 | 34.5 s | 33.6 s |
| `properties/computed_style.cpp` | 1185 | 1149 | 34.7 s | 33.4 s |

## Honest reading

- **Theme and stylesheet edits relink far fewer executables** (theme 1185 -> 534, 55 percent fewer;
  the 268 that still link it are the app, the codegen driver and what builds on them).
- **A values, selector, colour or properties edit barely changes (1185 -> about 1150).** The libraries
  almost every test links really call into `properties`: `tessera_layout` reads `ComputedStyle`
  (`effective_typed`, `grid_parsed_style`, `layout_digest`) and drives `SceneStyleTree::compute` from
  `layout_settle.cpp`; `tessera_paint` and `tessera_text` read computed style too. That is a real
  dependency, not an umbrella artefact, and `values`, `color`, `selector` sit under `properties`.
  Narrowing further means moving code (a layout-side style view that does not need the cascade), not
  CMake.
- **About half of the remaining relinks are not style links at all.** Every style edit relinks
  `tessera_codegen` (its driver needs the theme and stylesheet areas), which re-runs the ~70 codegen
  custom commands, recompiles ~55 generated or generated-fed objects and relinks 270-odd emitters and
  runtime tests that do not link any style area (272 of the 534 theme relinks). Those commands are
  `restat`, but the amalgamation and IR writers in `tools/codegen` rewrite their output
  unconditionally, so the mtime moves. Making them write only on change is the next lever and is not
  part of this step.

## Verification

- Full `ci` build: 0 failures, warnings as errors. The first build after the rewrite found six
  executables that had relied on the umbrella for `tessera_scene` or the tokenizer; they are fixed
  above, and an `nm` pass over every target (symbols whose providing archive is not in the target's
  link closure) now reports none.
- `ctest --preset ci -j20`: 25 of 1844 fail, all in the pre-existing set except `window_x11`, which
  failed once under `-j20` (shared Xvfb) and passes on its own with the neighbouring `window_x11_*` tests.
- `scripts/gates.py`: every gate passes except `source-size` on `emit_component.cpp` (506 lines,
  pre-existing). `style-layering` was also missing from the `test_gates.py` stand-in table, so the
  aggregator test now lists it and `style-consumers`.
- Windows/MSVC was not built: the narrowed set comes from Linux objects, and no platform folder
  (`src/platform/*`, `src/hal`) includes a style header, so a Windows-only source cannot add an area need.
