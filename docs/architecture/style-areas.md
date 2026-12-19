# Style areas

The CSS-compatible style engine lives in `src/ui/style/` and `include/tessera/ui/style/`, split into
thirteen **areas**. Each area is a folder in both trees and its own static library, so an edit
rebuilds and relinks its own area and the areas above it, not the whole engine. The split replaced
one flat folder of 196 files (and one `tessera_style` library) on 2026-12-19; the measured effect is in
[the implementation-log entry](implementation-log/style-areas-2026-12-19.md).

## Areas, bottom to top

An area may include and link only the areas beneath it. [`scripts/check_style_layering.py`](../../scripts/check_style_layering.py)
(the `style-layering` gate) enforces the include rule; the area `CMakeLists.txt` files carry the
link edges, listed here as the direct (transitively reduced) dependencies.

| Area | Library | Links | .cpp | private .hpp | public .hpp |
|---|---|---|---|---|---|
| `core` | `tessera_style_core` | — | 1 | 2 | 16 |
| `color` | `tessera_style_color` | `core` | 9 | 7 | 2 |
| `syntax` | `tessera_style_syntax` | `core` | 3 | 0 | 4 |
| `query` | `tessera_style_query` | `core` | 6 | 1 | 5 |
| `values` | `tessera_style_values` | `color`, `syntax`, `query` | 23 | 5 | 15 |
| `text` | `tessera_style_text` | `values` | 8 | 2 | 6 |
| `layout` | `tessera_style_layout` | `query` | 5 | 2 | 2 |
| `var` | `tessera_style_var` | `color`, `syntax`, `query` | 5 | 5 | 1 |
| `selector` | `tessera_style_selector` | `syntax` | 10 | 4 | 3 |
| `computed` | `tessera_style_computed` | `values`, `layout` | 10 | 0 | 7 |
| `properties` | `tessera_style_properties` | `computed`, `text`, `layout`, `var`, `selector` | 29 | 16 | 8 |
| `stylesheet` | `tessera_style_stylesheet` | `properties` | 24 | 2 | 10 |
| `theme` | `tessera_style_theme` | `stylesheet` | 13 | 2 | 5 |

What lives where:

- **core**: ids and symbols (`property_id`, `symbol`, `name_ids`), the eight-byte typed value
  (`typed_value`), small containers and counters, `value_fwd.hpp`. Everything includes it.
- **color**: colour parsing and formatting, colour spaces and conversion, relative colour syntax,
  OKLCH, named colours.
- **syntax**: tokenizer (also the standalone `tessera_css_tokenizer`, which the compiler's CSS-module
  scan links without the scene), the stylesheet AST parser and `@import`.
- **query**: media and container queries, viewport units and the style/window environments.
- **values**: typed value grammars and tables: gradients, background and mask layers, filters,
  transforms, shadows, clip paths, outlines, SVG paint, aggregates, `typed_parse`/`typed_tables`
  and the computed-value representation.
- **text**, **layout**: font/text/list value grammars; grid, scroll-snap and touch-action value
  grammars. ("layout" here is style-side value parsing; the Yoga adapter is `src/ui/layout`.)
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

`tessera_style` is an `INTERFACE` umbrella over all thirteen areas. **Do not link it.** A target links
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
  `tessera_style_apply` (`src/ui/style_apply`, also cascade-free). What still links the cascade is `tessera_animation` (it builds styles from
  declarations), the app host, the harness, the stylesheet tools and the tests that compile a sheet.
- Effect, measured (relinked executables of 1807 after touching one leaf `.cpp`; method and tables in
  [the seam log entry](implementation-log/style-seam-2026-12-19.md)): `theme` 268, `stylesheet` 368,
  `properties` 624, `selector` 627, `values` 908, `color` 920. `values` and `color` sit below the
  `computed` seam, so every style reader still relinks on them; `properties` and above no longer reach
  layout, paint, text and frame. The largest part of what is left is `tessera_animation` (437 of the
  624 `properties` relinks).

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
