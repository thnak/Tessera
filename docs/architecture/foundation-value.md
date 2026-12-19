# Foundation value layer

`include/tessera/foundation/value/` and `src/foundation/value/` are the layer below the style engine and
the scene: the small, stable, hot types every other layer is built from, and the few functions a reader
of a computed style calls. It is one static library, `tessera_value`, that depends on nothing but the
standard library. The decision and its alternatives are
[ADR-148](../../decisions/ADR-148-foundation-value-layer.md); the measured effect is in
[the implementation-log entry](implementation-log/foundation-value-2026-12-19.md).

## Why a layer

Before it, every reader of a style (layout, paint, text, accessibility, the frame, every scene test)
linked the `values` and `color` areas, because `ComputedStyle` called into them. `nm` over the reader
libraries showed why: the readers themselves called about 40 symbols outside `ComputedStyle`, but
`computed_value.cpp`, `color.cpp`, `gradient.cpp` and `background_layers.cpp` each held one tiny
accessor beside a large parser, and the object-level closure of the readers pulled 57 objects, all 23
of `values` and all 9 of `color`. An edit to a colour parser therefore relinked 920 of 1807 executables.
The split puts the tiny accessors in a library that is edited rarely, and the parsers in libraries
only the programs that parse text link.

## What is in it

| Group | Headers (`include/tessera/foundation/value/`) | Sources (`src/foundation/value/`) |
|---|---|---|
| Ids and names | `property_id.hpp`, `property_list.def`, `name_ids.hpp`, `symbol.hpp`, `class_list.hpp`, `static_names.hpp`, `value_fwd.hpp` | `symbol_table.cpp`, `class_list.cpp`, `static_names.cpp` |
| The eight-byte typed value | `typed_value.hpp`, `typed_tables.hpp`, `typed_print.hpp`, `typed_semantics.hpp`, `style_value.hpp`, `typed_theme_tokens.hpp` | `computed_value.cpp`, `aggregate_table.cpp`, `typed_print.cpp`, `inline_value_tables.cpp` |
| Colour | `color_value.hpp` (`ColorRgba`, `format_color`, `interpolate_color`) | `color_value.cpp` |
| Aggregate value types | `aggregate_values.hpp`, `gradient.hpp`, `background_layers.hpp`, `layer_geometry.hpp`, `mask_layers.hpp`, `filter_value.hpp`, `backdrop_filter.hpp`, `clip_path_values.hpp`, `transform_types.hpp`, `outline_values.hpp`, `svg_paint_values.hpp`, `blend_mode.hpp`, `sampled_paint_values.hpp` | `background_layer_equal.cpp`, `gradient_stops.cpp`, `gradient_mixed.cpp`, `layer_geometry.cpp`, `outline_values.cpp`, `svg_stroke.cpp`, `blend_mode.cpp` |
| Counters and containers | `parse_counters.hpp`, `string_op_counters.hpp`, `inline_list.hpp`, `stable_vector.hpp` | none (header-only) |
| Boundary readers | `value_codec.hpp` | `value_codec.cpp` |

The rule for what belongs: **a type, a table, or a function a reader of a computed style calls, that
needs no parser.** The measured set is 16 objects and 89 exported symbols (the `values` area is 18
objects, `color` 10).

Not in it, and why: `restyle_log.hpp` and `slot_index.hpp` name `ui::Node`, so they moved to
`include/tessera/ui/scene/`; the Mat3 evaluation of a transform needs `rendering/rhi/types.hpp`, so it is
the `transform` style area; `ComputedStyle` is the `computed` area (a copy-on-write class over the
foundation's tables, not a value type).

The namespace stays `tessera::ui::style`. Renaming it would touch every use for no layering gain; the
folder and library are the boundary, and the gate below enforces it.

## What stayed above it

Headers that held a type next to a parser were split: the type is the foundation header, the parse and
format declarations are a `*_parse.hpp` header in `include/tessera/ui/style/values/` (colour parsing is
`style/color/color.hpp`, the transform matrix evaluation is `style/transform/transform.hpp`).
A file includes the parse header only when it uses a parse function. Include reach of the parse headers
is 2 to 59 translation units (colour was 443).

- **`color`**: `parse_color`, colour spaces, relative colour, OKLCH, named colours.
- **`values`**: gradient, background, mask, filter, clip-path, shadow, transform and aggregate
  *parsers*, `parse_typed_value` and friends (`typed_parse.hpp`), `parse_and_intern`.
- **`transform`** (new area): the transform text grammar and `compute_transform` (Mat3).
- **`assign`** (new area): `ComputedStyle::set(name, text)`, `set_normalized`, `merge_missing` and the
  `StyleDefaults` constructor. They parse CSS text, so a program that only *reads* a style never links them.
- **`text`**: `parse_font_feature_values` moved to its own object so the table readers do not link the
  stylesheet parser.

## Boundary readers

Paint still reads a raw-text fallback on hand-built scenes (`color_from_text`, `aggregate_value_from_text`,
`clip_path_value_from_text`). The parsers are not in the foundation and paint does not link them, so
`value_codec.hpp` holds three function-pointer slots. A parser installs itself in two ways: a static
initializer in its own object (`parse_color`, `parse_aggregate_value`, `parse_clip_path_value`: linking the
object is enough) and `install_text_parsers()` (`values/text_parsers.cpp`), which every entry that turns
text into a typed value calls on first use. A program that links no parser has no text values, so an
empty slot reads nothing. A test that hands raw text to a paint reader without parsing anything calls
`install_text_parsers()` itself (the clip-path tests do). The call is a pointer load and one indirect call
on a cold path; nothing on a steady frame.

The keyword and px grammars that need no parser (`blend_mode_from_text`, `outline_*_from_text`,
`stroke_*_from_text`) are inline forwards in the same header, so a hot pass reads every fallback
through one spelling (the `hot-path-strings` gate allows it).

## Gates

- `foundation-layering` ([`scripts/check_foundation_layering.py`](../../scripts/check_foundation_layering.py)):
  the foundation includes only the standard library, `tessera/foundation/` and `tessera/detail/`, and its
  CMake links no other `tessera_*` target.
- `style-layering` ([`scripts/check_style_layering.py`](../../scripts/check_style_layering.py)): a style area includes only
  the areas beneath it; the scene-side libraries (layout, paint, text, accessibility, scene, `style_apply`)
  include no header of `properties`, `stylesheet`, `theme`, `assign`, `values`, `color`, `syntax` or `var`
  and link none of those areas.
- `include-reach`: the foundation headers are budgeted at their measured reach
  (`property_id.hpp` and `typed_value.hpp` 1509, `name_ids.hpp` 1254, `value_fwd.hpp` 1136,
  `style_value.hpp` 1091, `typed_print.hpp` 1058, `symbol.hpp` 684).
- `public-api`: the baseline records the moved headers and the deliberate removals
  (`AggregateTable::parse_and_intern` became a free function, `text_readers.hpp` shrank).

## Rules for editing it

Edits here relink about 1025 executables (every program with a scene), so they are meant to be rare and
may be large. Keep a function here only if a reader calls it and it needs no parser. A new parser, a new
colour space or a new aggregate grammar goes in `color` or `values`; if its *type* is read by paint or
layout, the type goes in the foundation and the grammar above it, the way `gradient.hpp` and
`gradient_parse.hpp` are split.
