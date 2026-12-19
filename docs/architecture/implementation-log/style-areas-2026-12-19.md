# Style areas (2026-12-19)

Part of the [implementation log](../implementation-log.md). `src/ui/style` was one flat folder of 196
files (147 `.cpp`, 49 private headers) with 81 public headers in `include/tessera/ui/style`, built as
one `tessera_style` library. It is now twelve area folders in both trees and twelve static
libraries; the layout, the dependency table and the rules for adding a file are in
[`architecture/style-areas.md`](../style-areas.md).

## What changed

- **Move.** Every file went through `git mv` into `<area>/` (history follows). Includes were
  rewritten mechanically in 898 files (sources, tests, tools, samples, android, docs, scripts, the
  public-API baseline and the include-reach budget). There are no forwarding headers: the old flat
  paths no longer exist. Private cross-area headers are included as `"<area>/<name>.hpp"`.
- **Areas** were derived from the real include graph, not from name prefixes alone. The 191 stems
  (header + source pairs) form one strongly connected block of 21 (registry, cascade, the
  `property_*` hooks, `supports`, ...) plus a few small ones (colour, gradient, media query,
  selector match, theme generate). Everything else is acyclic, so the areas are a bottom-to-top
  order (`core`, `color`, `syntax`, `query`, `values`, `text`, `layout`, `var`, `selector`,
  `properties`, `stylesheet`, `theme`) with the 21-stem block kept whole inside `properties`.
- **Libraries.** `tessera_style_<area>` per area, each linking only the areas beneath it (direct,
  transitively reduced edges). `tessera_style` is now an `INTERFACE` target over all twelve, so no
  consumer's CMake changed. `tessera_css_tokenizer` is unchanged and lives in `syntax/`.
- **Gate.** `scripts/check_style_layering.py` (`style-layering` in `gates.py`) fails an include
  that points from an area to a higher one.
- **One symbol-level cycle fixed.** The include rule cannot see a function declared in one area and
  defined in another. `nm` over the twelve archives found a single upward reference:
  `layout` (`grid_values`) called `parse_grid_areas`, which was defined in `properties/grid_areas.cpp`.
  The `grid-template-areas` parser moved to `layout/grid_template_areas.cpp`; the `grid-area` shorthand
  stays in `properties`. After that the symbol graph is a DAG (0 upward edges).

## Measured (Linux box, ccache off, `-j26`, `ci` preset, Release, GCC)

| Edit | Rebuilt objects | Relinks | Wall time |
|---|---|---|---|
| before: touch `color.hpp` | 499 | 1351 | 180 s |
| after: touch `color/color.hpp` | 500 | 1357 | 182 s |
| before: touch `theme_solve.cpp` | 58 (57 are generated codegen sources) | 1187 | 35 s |
| after: touch `theme/theme_solve.cpp` | 57 | 1187 | 36 s |

Honest reading: **the split changes neither header reach nor relink counts.** Reach is decided by
`#include`, which this change does not touch (see [header-reach-2026-12-19.md](header-reach-2026-12-19.md)
for that). Relinks are unchanged because every executable still links the `tessera_style` umbrella,
so any style archive that changes relinks all of them (the six extra "link" steps are the new
archives themselves). What the split buys is the structure the next steps need: a target that
needs only colour math, the tokenizer or the selector engine can now link just that area, an area
edit rebuilds a 1-41 object archive instead of a 146 object one, and the layering gate keeps
the dependency direction from eroding. Narrowing the consumers (tests first) is the follow-up that
turns this into fewer relinks.

## Verification

- Full `ci` build: 3629 steps, 0 failures, warnings as errors.
- `ctest --preset ci`: 24 of 1844 fail, the pre-existing set. Nine of them are not on the
  usual list (interaction_style, codegen_typed_style, scene_canvas_session, codegen_image_tsx_runtime,
  app_capture_prepared_sheet, container_query_settle, accent_color, harness_window_backdrop,
  app_window_prepared_sheet); each was rebuilt from `a2b4d399d` in a separate tree and fails the same way
  there.
- `nm` over the archives: 0 upward symbol dependencies between areas.
