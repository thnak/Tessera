# Header reach diet (2026-12-19)

Part of the [implementation log](../implementation-log.md). Editing one CSS value header rebuilt a
quarter of the repository: `include/tessera/ui/style/color/color.hpp` was reached by 1531 of 4043
translation units, and about fifteen style headers (colour, gradient, background layers, transform,
clip path, layer geometry, filter, mask, backdrop filter, `aggregate_values.hpp`, `computed_value.hpp`)
each reached more than 1480. The cause was one chain: `scene/node_metadata.hpp` (so every scene
`Node`) included `style/computed_value.hpp`, which held the small eight-byte `ComputedValue` **and**
`ColorTable`/`AggregateTable`, whose by-value members need every aggregate type.

## Tool

[`scripts/include_reach.py`](../../../scripts/include_reach.py) counts, per header, the translation
units that include it directly or transitively (the objects ninja rebuilds when it changes). It reuses
the include graph of [`include_fanin.py`](../../../scripts/include_fanin.py) over `src include tests
tools samples`. `--check` fails a header over its entry in
[`scripts/include_reach_budget.json`](../../../scripts/include_reach_budget.json) (default 600 TUs;
headers above it are listed with their reach plus 2% headroom), `--update` rewrites the file. It runs
as the `include-reach` gate of `scripts/gates.py`. Lower an entry when a refactor shrinks a header;
raising one needs a reason in the commit message.

## What moved

- `computed_value.hpp` is deleted. The eight-byte `ComputedValue`, `ValueTag` and `Unit` were already
  in `typed_value.hpp`. The tables are `typed_tables.hpp` (`KeywordTable`, `ColorTable`,
  `AggregateTable`, `TypedTables`, `inline_typed_tables()`) and the parse/print entry points are
  `typed_parse.hpp` (`parse_typed_value`, `value_to_text`, `inline_keyword_value`, ...). Only code that
  reads or builds table entries includes `typed_tables.hpp`.
- `name_ids.hpp` holds the `Symbol` and `ClassList` handles. `symbol.hpp` and `class_list.hpp` (the
  tables, with locks and containers) are included by code that interns. `NodeNames` text accessors
  moved out of line to `src/ui/scene/node_names.cpp` for that reason.
- `node_metadata.hpp` includes `name_ids.hpp`, `property_id.hpp`, `typed_value.hpp` and
  `typed_parse.hpp` (the generated code calls `inline_keyword_value`, so the codegen goldens did not
  change). The 40-byte `InlineStyleDeclaration` assert is unchanged.
- `AggregateValue` is now a struct deriving from the variant, so `cascade.hpp` forward-declares it
  (`ComputedStyle::aggregate`, `typed_color`, the paint overlay) instead of including every aggregate
  type. `SampledPaintValues`, `ColorRgba` and `TypedTables` are forward-declared the same way.
- `StyleDefaults` and `PreparedStyleSheet` keep their typed tables behind a pointer
  (`unique_ptr`, and `TypedTablesBox`, a value-semantics deep-copy box). `CompiledStyleSheet` creates
  its shared tables in its constructors instead of a default member initializer.
- `paint_pass.hpp`, `keyframes.hpp` and `frame_interpolation.hpp` forward-declare what they only
  point to (`BackgroundLayerCache`, `SampledPaintValues`, `SampledRawPaintValues`).

No behaviour change: the codegen goldens and the ctest set are unchanged (only the failures that
already fail on main fail). The public API baseline records the moved declarations; the removed
`computed_value.hpp` lines were deleted by hand, as the gate requires.

## Numbers

Static reach (this tool, 4043 TUs), before -> after:

| header | before | after |
|---|---|---|
| `style/color/color.hpp` | 1531 | 443 |
| `style/values/gradient.hpp` | 1511 | 358 |
| `style/values/background_layers.hpp` | 1503 | 348 |
| `style/values/transform.hpp` | 1503 | 408 |
| `style/values/clip_path_values.hpp` | 1503 | 75 |
| `style/values/layer_geometry.hpp` | 1501 | 75 |
| `style/values/filter_value.hpp` | 1500 | 87 |
| `style/values/mask_layers.hpp` | 1500 | 72 |
| `style/values/backdrop_filter.hpp` | 1499 | 85 |
| `style/values/aggregate_values.hpp` | 1498 | 66 |
| `style/computed_value.hpp` | 1491 | split into the two below |
| `style/values/typed_tables.hpp` | new | 33 |
| `style/values/sampled_paint_values.hpp` | 1132 | 20 |
| `style/core/symbol.hpp` | 1482 | 1164 |
| `style/core/class_list.hpp` | 1098 | 714 |

Real objects (`ninja -t deps` on the Linux CI build tree, 4507 objects): editing `color.hpp`
rebuilds 454, was 1707; `aggregate_values.hpp` 66, was 1674. (`ninja -n` cannot be used for the count:
the glob re-check stops its dry run at "Re-running CMake" on this tree.)

## What stays above 600, and why

`property_id.hpp`, `typed_value.hpp` and `name_ids.hpp` (about 1480-1500): the scene `Node` stores a
`PropertyId`, a `ComputedValue` and the name handles by value, so they are part of its layout. They
are small, stable value types. The `scene/node*.hpp` family (about 1035), `style/properties/cascade.hpp`,
`style_defaults.hpp`, `typed_theme_tokens.hpp`, `selector.hpp`, `parser.hpp` and
`property_registration.hpp` (about 1087-1146) are reached by every translation unit that has a node
and a computed style; further cuts mean splitting `ComputedStyle`, which is a separate change.
`style/query/media_query.hpp`, `keyframes.hpp`, `property_registry.hpp`, `prepared_stylesheet.hpp`,
`compiled_stylesheet.hpp` (about 670-880) are the stylesheet engine's own headers; the paint headers
(`paint_data.hpp`, `image_*.hpp`, about 720) and the text headers (about 550-840) follow the same
rule. All of them are listed in the budget file at their current reach.
