# List markers: `list-style-image`

Design note for `list-style-image` and the `url()` component of the `list-style` shorthand (issue
#1037, split from #1004). It extends [`list-style.md`](list-style.md) and
[`list-style-inside.md`](list-style-inside.md).

## 1. Grammar

`list-style-image` is `none` or one `url()` (`parse_list_style_image`,
`include/tessera/ui/style/text/list_style.hpp`). The url is unquoted or single/double quoted, names an
embedded asset the way an `Image` source does, and keeps its case. `image-set()`, a gradient, an empty
url or a second image drops the declaration with a diagnostic. The property is inherited, initial
`none`, a layout property (an inside marker reserves a box) and discrete under animation. The
`list-style` shorthand takes the url as one of its components and resets an omitted image to `none`.
`@supports (list-style-image: url(a.png))` follows the same grammar.

## 2. Paint

- **Replaces the type's glyph.** With an available image the marker is that image and the type is
  not drawn; with `list-style-type: none` the image still draws (CSS).
- **Fallback.** `PaintContext::marker_image_available` (with `marker_image_user`) tells paint whether an
  asset can be drawn. When it says no, the marker falls back to its type, as CSS does. Null assumes
  every named asset loads (a missing asset is then the sink's documented `draw_image` no-op).
- **Placement.** `draw_list_marker` gets an image branch: an `ImageDraw` square of 1 em
  (`kImageEm`), its right edge 0.55 em before the anchor (the shape gap) and its bottom edge on the
  first baseline. Outside the anchor is the item's left edge; inside it is the end of the first-line
  box, so both placements share the branch.
- **Inside.** `inside_marker` carries the asset and reserves `1 + 0.55` em as the box width.
  An item whose type is `none` but has an image still hosts a marker. Paint clears the image when the
  probe reports it unavailable, and the type is drawn right-aligned in the same box.

## 3. Limits

- The marker is a 1 em square, not the image's intrinsic size: neither layout nor paint can read an
  asset's dimensions (decode lives in the sink). A non-square asset is stretched to the square.
- Layout cannot see the availability probe, so an inside marker that falls back to its type keeps the
  image-sized box.
- The shipped hosts do not set `marker_image_available` yet: a missing asset draws nothing instead of
  the type. Wiring it to the asset bundle is the follow-up.
- No `::marker`, `image-set()` or gradient markers.

Tests: `tests/unit/list_style_image_tests.cpp` (`list_style_image`: grammar, shorthand, outside,
inside, fallback).
