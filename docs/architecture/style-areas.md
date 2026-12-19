# Style areas

The CSS-compatible style engine lives in `src/ui/style/` and `include/tessera/ui/style/`, split into
twelve **areas**. Each area is a folder in both trees and its own static library, so an edit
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
| `properties` | `tessera_style_properties` | `text`, `layout`, `var`, `selector` | 41 | 17 | 15 |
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
- **properties**: property registry and shorthands, cascade, computed style, `@supports`, and the
  typed readers over a computed style. The registry, the cascade and the `property_*` value hooks
  reference each other (one strongly connected include cycle of 21 stems), so they are one library.
- **stylesheet**: compiled, prepared and static stylesheets, the blob format, the UA sheet, scene
  attachment and capture.
- **theme**: theme assets, the seed-to-token generator, contrast, theme sources, font packs.

`tessera_style` is an `INTERFACE` target linking every area, so a consumer that wants "the style
engine" still writes `tessera_style`; a consumer that needs one area (the tokenizer, colour math)
may link that area alone.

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
