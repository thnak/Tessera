# Animation without the cascade (2026-12-19)

Part of the [implementation log](../implementation-log.md). After the [foundation value layer](foundation-value-2026-12-19.md)
a leaf edit to the cascade or the selector matcher still relinked 518 and 521 of 1807 executables, because
`tessera_animation` linked `tessera_style_properties` publicly and every executable that links animation
(330) took the cascade with it. The areas are in [style-areas.md](../style-areas.md).

## Measured first

`nm -u` over the 40 objects of `tessera_animation` against the style archives, symbol by symbol:

- **One object runs the cascade**: `view_transition_pseudo_style.cpp` (`CascadeTable::add`,
  `PropertyRegistry::compute_with_initial`, `resolve_variables`, `parse_selector_list`, `specificity`). The
  guess of four (`keyframe_text`, `style_bridge`, `style_overlay`) was too many: those three call only
  `ComputedStyle::set` (`assign`), `parse_color` (`color`) and `interpolate_registered_value_into` (`var`).
- The other objects need `value`, `easing`, `computed`, and the parsers `values` (clip path, gradient, shadow
  lists, `parse_inline_typed_value`), `color` (`parse_color`), `var` and `assign`. They parse declaration text
  by nature, so `tessera_animation` keeps those links.
- The headers name one stylesheet-area type, `KeyframeBlock`/`KeyframeStep` (`keyframes.hpp`,
  `property_dirty.hpp`, `style_bridge.hpp`). It is AST over `Declaration`, and `parse_keyframes` needs only
  `syntax`.
- Consumers: 330 executables link animation; only 173 of them also need the pseudo-element resolver
  (through the app host).

## What changed

- `tessera_animation_style` (`src/ui/animation_style`, `include/tessera/ui/animation_style`): the
  `::view-transition-*` resolver (`view_transition_pseudo_style.{hpp,cpp}`), `git mv`'d, no forwarding
  header, linking `tessera_animation` and `tessera_style_stylesheet`. `tessera_app` and
  `view_transition_pseudo_style_tests` link it.
- `keyframes.{hpp,cpp}` moved from the `stylesheet` area to `syntax`; 13 includes rewritten.
- `tessera_animation` links `tessera_easing`, `tessera_value`, `computed`, `assign`, `values`, `color` and
  `var`, no `properties`. The full build needed no other link line to change: every executable that calls
  the cascade already linked the stylesheet itself.
- Gate: `style-layering` has a second rule table; `src/ui/animation`, its public headers and the libraries
  named `tessera_animation*` in its `CMakeLists.txt` may not include or link `properties`, `stylesheet`,
  `theme` or `selector`. Self-tests in `scripts/tests/test_check_style_layering.py`. `tessera_frame` links no
  cascade either (nm) but `layout_motion.hpp` still includes `compiled_stylesheet.hpp` for a type, so it is
  not under the new rule yet.
- Public API baseline updated (moved header paths only, +0 additive).
- Docs: [style-areas.md](../style-areas.md), the module map, and a wrong sentence in the
  [seam entry](style-seam-2026-12-19.md) (`sync_interaction_style` lives in `tessera_style_apply`, not paint).

## Measured (Linux box, ccache off, `-j26`, `ci` preset, touch one leaf `.cpp`)

Relinked executables of 1807 (`Linking CXX executable` lines of a `ninja -k 0` run) and wall seconds of that
run. Before is `10a6c7586`, after is the split.

| Edit | Before | After | Wall s before / after |
|---|---|---|---|
| `color/color_oklch.cpp` | 644 | 644 | 6.3 / 6.0 |
| `syntax/parser.cpp` | 637 | 637 | 6.4 / 6.6 |
| `query/media_query.cpp` | 833 | 833 | 9.1 / 8.4 |
| `transform/transform_eval.cpp` | 632 | 568 | 7.0 / 6.6 |
| `values/computed_value.cpp` | 632 | 632 | 7.5 / 6.4 |
| `text/counters.cpp` | 823 | 766 | 8.7 / 7.6 |
| `layout/touch_action.cpp` | 824 | 824 | 8.6 / 8.3 |
| `var/var_scan.cpp` | 518 | 518 | 6.2 / 7.0 |
| `selector/selector_match.cpp` | 521 | 415 | 6.2 / 6.4 |
| `computed/computed_style.cpp` | 823 | 823 | 10.0 / 8.4 |
| `assign/computed_style_assign.cpp` | 625 | 625 | 7.8 / 8.0 |
| `properties/cascade.cpp` | 518 | 412 | 6.9 / 6.6 |
| `stylesheet/compiled_stylesheet.cpp` | 368 | 368 | 8.6 / 8.8 |
| `theme/theme_solve.cpp` | 268 | 268 | 5.8 / 5.8 |
| `animation/runtime_tick.cpp` | 330 | 330 | 6.9 / 6.1 |
| `animation_style/view_transition_pseudo_style.cpp` | n/a | 173 | n/a / 5.0 |

Executables that link each area after the split (the same numbers, by leaf edit): `theme` 268, `stylesheet`
368, `properties` 412, `selector` 415, `var` 518, `transform` 568, `assign` 625, `values` 632, `syntax` 637,
`color` 644, `text` 766, `computed` 823, `layout` 824, `query` 833; `tessera_animation` 330,
`tessera_animation_style` 173. A relink is 5 to 10 seconds either way (mold); the gain is executables, not
seconds per edit.

## Honest reading

- **Cascade and selector edits relink 20 percent fewer executables** (518 to 412, 521 to 415). The 106 are the
  animation consumers that never cascade.
- **Colour, values, assign and `var` did not move.** `tessera_animation` parses declaration text, so
  `parse_color`, the typed value parsers, `ComputedStyle::set` and the registered-property interpolation keep
  those links. Of the 625 executables linking `assign`, 209 call `ComputedStyle::set` (or its siblings) in
  their own objects, 273 get it only through `tessera_animation`, 143 through another library. Removing it
  from animation means giving `style_bridge` and `style_overlay` a typed or injected setter instead of
  CSS text; that is a behaviour-bearing change to the runtime's text boundary and was not taken here.
- **`transform` and `text` fell** (632 to 568, 823 to 766) because `properties` was the only path from
  animation to them.
- **The 167 tests that pull `assign`** were not narrowed: each builds fixtures with
  `ComputedStyle::set("prop", "text")`, and the typed alternative changes what the test asserts. The remaining
  levers by size: animation's text setter (273 executables), those tests (209), the `layout`/`query`/`text`
  areas that `computed` links (766 to 833).

## Verification

- Full `ci` build, warnings as errors, 0 failures; no link line outside the two edited needed a fix.
- `ctest --preset ci -j20`: 24 of 1846 fail, a subset of the baseline set (`window_x11` passed this run); no new
  failure. `InlineStyleDeclaration` is still 40 bytes, no hot-path code changed (a file move, one link line and
  one header move).
- `scripts/gates.py` (pinned clang-format 22.1.3): all pass except `source-size` on `emit_component.cpp`
  (506 lines, pre-existing). `public-api` baseline updated. Windows/MSVC and Wasm were not built.
