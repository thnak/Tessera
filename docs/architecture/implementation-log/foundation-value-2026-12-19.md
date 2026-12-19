# Foundation value layer (2026-12-19)

Part of the [implementation log](../implementation-log.md). After the [style seam](style-seam-2026-12-19.md)
an edit to the `values` or `color` area still relinked about 910 of 1807 executables, because every
reader of a style linked them. This step adds a layer below the style engine so the readers link a small,
rarely edited library and the parsers are linked only by programs that parse text. The architecture is
[foundation-value.md](../foundation-value.md), the decision [ADR-148](../../../decisions/ADR-148-foundation-value-layer.md).

## Measured first

`nm` over the reader archives (scene, layout, paint, text, accessibility, frame, `style_apply`) against the
style archives, object by object, before any change:

- The readers called 41 distinct symbols outside `ComputedStyle` members: `interpolate_color`,
  `BackgroundLayer::operator==`, `AggregateTable::at`, `ComputedValue::as_float`,
  `resolve_stop_positions`, three `is_initial_layer_*`, `outline_style_paints`, two `compute_transform`,
  the grid, text-decoration, cursor and touch-action readers, four query evaluators, the font-variant
  parsers, and 11 `*_from_text` boundary readers.
- Their object closure was 57 objects: all 23 of `values`, all 9 of `color`, 10 of 10 `computed`. The
  parsers came in through 5 edges: `computed_value.cpp` (accessor next to `parse_typed_value`),
  `color.cpp` (`interpolate_color` next to `parse_color`), `gradient.cpp`, `background_layers.cpp`, and the
  `text_readers` boundary (paint parsing raw text). Two more edges were found only by the link: the
  `StyleDefaults` constructor and `ComputedStyle::set_normalized` parse text.
- A linker simulation over all 1808 executables (own objects plus archive members, `nm`) gave the floor
  for a design where only programs that parse text link the parsers: 657 pull a heavy object, 459 of them
  through the cascade or `tessera_animation`, 198 through their own calls (tests that call
  `ComputedStyle::set`).

## What changed

- `tessera_value`: 16 objects, 89 symbols, standard library only. It absorbed the symbol, class-list,
  static-name and inline-value tables from `tessera_scene`, the `core` style area's headers, the value
  types and their small functions (see [the page](../foundation-value.md)). `tessera_scene` links it.
- 13 headers were split into a foundation type header and a `*_parse.hpp`; `color.hpp` became
  `color_value.hpp` plus a parse header; `typed_parse.hpp` kept the parsers and gave `typed_print.hpp` to
  the foundation. `parse_and_intern` became a free function. Includes were rewritten by identifier use
  (a file gets the parse header only if it uses a parse function), then stripped of includes that only a
  comment justified.
- New areas `transform` (transform grammar and Mat3 evaluation) and `assign` (`ComputedStyle::set`,
  `set_normalized`, `merge_missing`, the `StyleDefaults` constructor). `core` is deleted;
  `math_function` went to `color`, `blob_io.hpp` to `stylesheet`; `restyle_log.hpp` and `slot_index.hpp`
  to `ui/scene`.
- `value_codec.hpp`: three parser slots for paint's raw-text fallback, installed by the parsers.
- `tessera_easing` (the two easing objects) split out of `tessera_animation`: the chart tween linked the
  cascade through animation for one easing function (about 140 executables).
- Link lines: the reader libraries link `computed`, `text`, `transform` and `query` and no `values` or
  `color`; `computed` and `text` link `tessera_value`; `properties` links `values`, `transform` and
  `assign`. About 110 test and tool targets that call `ComputedStyle::set` or the transform text grammar got
  `tessera_style_assign` or `tessera_style_transform` from the link errors, found by a script over the
  ninja log (symbol to defining archive).

## Measured (Linux box, `-j26`, `ci` preset, touch one leaf `.cpp`)

Relinked executables of 1807 (`Linking CXX executable` lines of a `ninja -k 0` run). "Before" is the
tree at the seam entry.

| Edit | Before | After |
|---|---|---|
| `color/color_oklch.cpp` (colour science) | 920 | 644 |
| `values/computed_value.cpp` (typed parse) | 908 | 632 |
| `values/gradient_radial.cpp` (a grammar leaf) | 908 | 632 |
| `transform/transform.cpp` | 908 | 632 |
| `assign/computed_style_assign.cpp` | n/a | 625 |
| `properties/cascade.cpp` | 624 | 518 |
| `selector/selector_match.cpp` | 627 | 521 |
| `stylesheet/compiled_stylesheet.cpp` | 368 | 368 |
| `theme/theme_solve.cpp` | 268 | 268 |
| `computed/computed_style.cpp` (reader side) | 903 | 823 |
| `foundation/value/color_value.cpp` | n/a | 1025 |

One leaf edit and the rebuild of the 1 object and the relinks takes 5 to 9 seconds on this box with
mold (the 35 second figures of the consumers entry included the codegen ripple, removed by the generator
step). Executables that link an area versus those whose objects pull one, by `nm`: colour linked 644 /
pulled 586, `values` 632 / 578, `properties` 518 / 353, `assign` 625 / 520.

Static header reach (4061 translation units): the colour parse header 443 to 59, `typed_parse.hpp`
1079 to 23, the foundation type headers unchanged by design (`property_id.hpp`, `typed_value.hpp` 1509,
`name_ids.hpp` 1254, `value_fwd.hpp` 1136, `style_value.hpp` 1091, `typed_print.hpp` 1058);
`rendering/rhi/types.hpp` fell from 1897 to 1802 because `transform_types.hpp` no longer includes it.
`include_reach_budget.json` was updated to match (the moved entries, `rhi/types.hpp` and `typed_parse.hpp`
lowered; no existing entry raised).

## Honest reading

- **Colour and value parser edits relink about 30 percent fewer executables** (920 to 644, 908 to 632).
  It is not lower because three groups really parse text: the cascade and `tessera_animation` (353),
  tests that build styles with `ComputedStyle::set` (167), and parser tests (66). The floor for this
  design is about 586.
- **The gap between 644 and 586 is `tessera_animation`.** It links `properties` publicly, so every
  executable linking animation relinks on a colour edit; only four of its 38 objects (`keyframe_text`,
  `style_bridge`, `style_overlay`, `view_transition_pseudo_style`) call the cascade. Splitting them
  from the curves and the runtime is the next lever; `tessera_easing` is the first piece of it.
- **Editing the foundation relinks 1025 executables.** That is the price of a layer everyone links; it is
  five times the object count of its smallest reader and edited rarely.
- **The text fallback is a runtime seam, not a link error.** A program that hands raw text to a paint
  reader without any parser linked now reads nothing. `ctest` found the four tests that did this
  (`clip_path`, `clip_polygon`, `clip_path_interpolation`, `clip_path_animation`); the first two call
  `install_text_parsers()`, the others link the parser objects whose initializers install it.

## Verification

- Full `ci` build, warnings as errors, 0 failures; the `assign` and `transform` links came from the
  link errors of the first build.
- `ctest --preset ci -j20`: 25 of 1845 fail, exactly the baseline set (accent_color, analysis_index,
  animation_contact_sheet, app_capture_prepared_sheet, app_window_prepared_sheet,
  codegen_image_tsx_runtime, codegen_layering, codegen_typed_style, cold_path, container_query_settle,
  corpus_measure, debug_printers_gdb, fmt_check_samples, genui_spike_coverage, harness_window_backdrop,
  interaction_style, ir_layering, ir_record_table, library_stage1, memory_budget, polygon_clip,
  rules_hooks, scene_canvas_session, shim_forms, window_x11). For `accent_color`, `interaction_style`,
  `container_query_settle` and `codegen_typed_style` the output and exit code were compared against a
  build of the previous commit: identical. The pixel and codegen goldens that run on this lane are unchanged,
  `InlineStyleDeclaration` is still 40 bytes (its `static_assert` compiles), and no allocation or
  virtual call was added to a frame path (the codec is a pointer load on a cold fallback).
- `scripts/gates.py`: all gates pass except `source-size` on `emit_component.cpp` (506 lines, pre-existing).
- New: `check_foundation_layering.py` with `scripts/tests/test_check_foundation_layering.py`,
  `value_codec_tests` (links only `tessera_value`). Windows/MSVC and Wasm were not built (the Wasm link
  lists link the umbrella, which now includes `tessera_value`, `transform` and `assign`).
