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
| `layout` | `tessera_style_layout` | `query` | 4 | 2 | 2 |
| `var` | `tessera_style_var` | `color`, `syntax`, `query` | 5 | 5 | 1 |
| `selector` | `tessera_style_selector` | `syntax` | 10 | 4 | 3 |
| `computed` | `tessera_style_computed` | `values`, `layout` | 9 | 0 | 5 |
| `properties` | `tessera_style_properties` | `computed`, `text`, `layout`, `var`, `selector` | 32 | 17 | 11 |
| `stylesheet` | `tessera_style_stylesheet` | `properties` | 25 | 2 | 11 |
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
  delta over the registry's defaults), `StyleDefaults`, the typed readers, the layout digest, the
  grid and text-decoration readers. No registry, cascade or stylesheet. Layout, paint and text link
  this area, so an edit to the cascade does not relink them.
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
- Effect, measured: a `theme` edit relinks 534 executables instead of 1185 and a `stylesheet` edit
  326 fewer than before in the link closure; `values`, `color`, `selector` and `properties` edits
  still reach about 1150 because `tessera_layout`, `tessera_paint` and `tessera_text` call into
  `properties`. Roughly half of any style edit's relinks are codegen emitters and generated-code
  tests downstream of `tessera_codegen`, not style consumers.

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
