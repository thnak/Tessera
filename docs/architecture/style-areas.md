# Style areas

The CSS-compatible style engine lives in `src/ui/style/` and `include/tessera/ui/style/`, split into
fifteen **areas**. Each area is a folder in both trees and its own static library, so an edit
rebuilds and relinks its own area and the areas above it, not the whole engine. The split replaced
one flat folder of 196 files (and one `tessera_style` library) on 2026-12-19; the measured effect is in
[the implementation-log entry](implementation-log/style-areas-2026-12-19.md).

## Areas, bottom to top

Beneath every area is the [foundation value layer](foundation-value.md) (`tessera_value`): the value types, tables
and small reader functions the areas and the scene are built from.

An area may include and link only the areas beneath it. [`scripts/check_style_layering.py`](../../scripts/check_style_layering.py)
(the `style-layering` gate) enforces the include rule; the area `CMakeLists.txt` files carry the
link edges, listed here as the direct (transitively reduced) dependencies.

| Area | Library | Links | .cpp | private .hpp | public .hpp |
|---|---|---|---|---|---|
| `color` | `tessera_style_color` | foundation | 10 | 8 | 2 |
| `syntax` | `tessera_style_syntax` | foundation | 4 | 0 | 5 |
| `query` | `tessera_style_query` | foundation | 6 | 1 | 5 |
| `transform` | `tessera_style_transform` | foundation | 2 | 0 | 1 |
| `values` | `tessera_style_values` | `color`, `syntax`, `query` | 18 | 4 | 12 |
| `text` | `tessera_style_text` | foundation, `query` | 9 | 3 | 6 |
| `layout` | `tessera_style_layout` | `query` | 5 | 2 | 2 |
| `var` | `tessera_style_var` | `color`, `syntax`, `query` | 5 | 5 | 1 |
| `selector` | `tessera_style_selector` | `syntax` | 10 | 4 | 3 |
| `computed` | `tessera_style_computed` | foundation, `layout` | 10 | 0 | 7 |
| `assign` | `tessera_style_assign` | `computed`, `values` | 2 | 0 | 0 |
| `properties` | `tessera_style_properties` | `assign`, `computed`, `values`, `transform`, `text`, `layout`, `var`, `selector` | 29 | 16 | 8 |
| `stylesheet` | `tessera_style_stylesheet` | `properties` | 23 | 3 | 9 |
| `theme` | `tessera_style_theme` | `stylesheet` | 13 | 1 | 5 |

What lives where:

- **color**: colour *parsing*, colour spaces and conversion, relative colour syntax, OKLCH, named
  colours, `calc()` helpers (`math_function`). The colour value, its text and its blend are the foundation.
- **syntax**: tokenizer (also the standalone `tessera_css_tokenizer`, which the compiler's CSS-module
  scan links without the scene), the stylesheet AST parser, `@import` and the `@keyframes` block parser (`KeyframeBlock`, which the animation headers name).
- **query**: media and container queries, viewport units and the style/window environments.
- **values**: the typed value *parsers*: gradients, background and mask layers, filters, transforms,
  shadows, clip paths, outlines, SVG paint, aggregates and `typed_parse`. The value types, the tables
  and the eight-byte typed value are the [foundation](foundation-value.md), not an area.
- **transform**: the transform text grammar and `compute_transform` (Mat3); self-contained, read by paint
  and the frame.
- **assign**: `ComputedStyle::set` from text, `set_normalized`, `merge_missing` and the `StyleDefaults`
  constructor. They parse CSS text, so a program that only reads a style does not link them.
- **text**, **layout**: font/text/list value grammars; grid, scroll-snap and touch-action value
  grammars. ("layout" here is style-side value parsing; the layout engine is `src/ui/layout`.)
- **var**: custom properties, `var()` scanning and substitution, `@property` syntax.
- **selector**: parse, specificity, index, match, `:has()`, `::part()`, printing.
- **computed**: the value-only result of the cascade and its readers: `ComputedStyle` (copy-on-write,
  delta over the registry's defaults), `StyleDefaults`, `SyncMemo`, the typed readers, the layout
  digest, the grid, text-decoration and cursor readers. No registry, cascade or stylesheet.
- **properties**: property registry and shorthands, the cascade that produces a computed style and
  `@supports`. The registry, the cascade and the `property_*` value hooks
  reference each other (one strongly connected include cycle of 21 stems), so they are one library.
- **stylesheet**: compiled, prepared and static stylesheets, the blob format, the UA sheet, scene
  attachment and capture.
- **theme**: theme assets, the seed-to-token generator, contrast, theme sources, font packs.

## Linking the areas

`tessera_style` is an `INTERFACE` umbrella over all fifteen areas. **Do not link it.** A target links
the `tessera_style_<area>` libraries whose symbols it calls, at the highest area it needs (the area
dependency table above supplies the lower ones): the tokenizer test links `tessera_css_tokenizer`,
colour math `color`, the cascade `properties`, the stylesheet pipeline `stylesheet`, themes `theme`.
Headers are not a link reason: every area carries the `include/` path.

- Libraries link an area `PUBLIC` when their public headers expose it, else `PRIVATE`; both carry the
  archive to the final executable.
- Find what a target needs with `nm -u` over its objects against the area archives (the method of
  [the consumers log entry](implementation-log/style-consumers-2026-12-19.md)); a missing area is an
  undefined-symbol link error, an extra one only costs relinks.
- [`scripts/check_style_consumers.py`](../../scripts/check_style_consumers.py) (the `style-consumers`
  gate) fails a CMake target that links the umbrella, except the Wasm targets in
  [`scripts/style_consumers_allow.txt`](../../scripts/style_consumers_allow.txt).
- **Scene-side libraries do not link the cascade.** `tessera_layout`, `tessera_paint`, `tessera_text`,
  `tessera_accessibility`, `tessera_scene`, `tessera_style_apply` and `tessera_frame` read a node's style through
  `ComputedStyle` (the `computed` area) and link `computed` and the value areas below it, never
  `properties`, `stylesheet` or `theme`. The `style-layering` gate enforces it (no include of those
  areas from `src/ui/{layout,paint,text,accessibility,scene}`, no link line naming them). Whatever
  has to ask a `SceneStyleTree` for a style lives in `tessera_scene_style`
  (`src/ui/scene_style`), above both sides: the paint pass's `SceneStyleProvider`, `sync_scroll_style`
  and the layout settle loop's container registration (`layout::register_containers`). Link it from a
  host, a tool or a test that drives a stylesheet over a scene; `tessera_layout` takes a
  `ContainerSheet` and hands out a `ContainerBinding` instead of touching the stylesheet, and the
  computed-style-to-scene writers (`style_apply::apply_scroll_style`, `style_apply::sync_interaction_style`) are in
  `tessera_style_apply` (`src/ui/style_apply`, also cascade-free). `tessera_animation` is cascade-free too: it samples, ticks and bridges a
  `ComputedStyle` and links `computed`, `assign`, `values`, `color`, `var` and the foundation, never `properties`,
  `stylesheet`, `theme` or `selector` (the gate bans them from `src/ui/animation` and its libraries). The one piece
  that cascades over a sheet, the `::view-transition-*` pseudo-element resolver, is `tessera_animation_style`
  (`src/ui/animation_style`), linked by the app host and its test. What still links the cascade is that
  library, the app host, the harness, the stylesheet tools and the tests that compile a sheet.
- **The readers link the foundation, not the parsers.** The value types, the tables and the small functions a
  reader calls are `tessera_value` ([foundation-value.md](foundation-value.md)); `values`, `color`,
  `assign`, `syntax` and `var` are the parsers, and the `style-layering` gate also bans them from the
  scene-side libraries. `tessera_paint` links `style_apply`, `computed`, `text`, `transform` and `query`.
  A program that calls `ComputedStyle::set` links `tessera_style_assign`, one that hands text to the
  boundary readers links a parser (or calls `install_text_parsers()`).
- Effect, measured (relinked executables of 1807 after touching one leaf `.cpp`; method and tables in
  [the foundation entry](implementation-log/foundation-value-2026-12-19.md),
  [the seam entry](implementation-log/style-seam-2026-12-19.md) and
  [the animation entry](implementation-log/animation-split-2026-12-19.md)): `theme` 268, `stylesheet` 368,
  `properties` 412, `selector` 415, `var` 518, `transform` 568, `assign` 625, `values` 632, `color` 644,
  `syntax` 637, `text` 766, `computed` 823, `layout` 824, `query` 833, the foundation 1025. Before the
  animation split `properties` was 518 and `selector` 521. What is left of the 412 is the app host, the
  harness, the tests that compile a sheet and the tools; the colour, value and assign parsers are still
  linked by `tessera_animation` (it parses declaration text), which is why `color` and `values` did not move.

## Include conventions

- Public headers: `#include "tessera/ui/style/<area>/<name>.hpp"`. There are no forwarding headers
  at the old flat paths.
- Private headers (`*_internal.hpp`, `blob_io.hpp`, ...) stay in `src/ui/style/<area>/`. Inside the
  same area they are included by bare name; from another area as `"<area>/<name>.hpp"` (every area
  library has `src/ui/style` as a private include root).
- Tests, tools and samples include only public headers.

## Adding or moving a file

1. Put the header and source in the area whose dependencies they already need; if the include
   would point upward, the code belongs in the higher area (or the dependency in a lower one).
2. Add the `.cpp` to that area's `CMakeLists.txt`; a new area also needs an entry in `AREAS` in
   `check_style_layering.py` and in the `foreach` of `src/ui/style/CMakeLists.txt`.
3. Run `python scripts/check_style_layering.py`. A link cycle that the include rule cannot see (a
   function declared in one area and defined in another) shows up as an undefined symbol when a
   test links; fix it by moving the definition next to its declaration.
