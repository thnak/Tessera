# Stylesheet property status (V1)

Every property the registry accepts, and what it actually does. This is the normative companion to
[`stylesheet-v1.md`](stylesheet-v1.md) section 11: that section says which *areas* V1 implements,
this one says, per registered longhand, whether a consumer reads the computed value and which test
proves it.

The registry is the source of truth for the *set* of properties
(`PropertyRegistry::longhand_names()`); this table is the source of truth for their *status*. The
two are cross-checked by `tests/unit/property_status_tests.cpp`, so a property added to the
registry without a row here, a row for a property that is not registered, or an `applied` row with
no named test all fail the test run. That is the enforcement behind issue #213: a property cannot
quietly lose its consumer.

## 1. Status values

| Status | Meaning |
|---|---|
| **applied** | A consumer reads the computed value on a real path (layout box, paint output, hit test, accessibility tree, scroll runtime, or window material). The evidence column names the test that observes the effect through that path. |
| **parsed only** | The registry accepts the property, the cascade computes it, `@supports` reports it, and it inherits or not as CSS says — but nothing reads the value, so setting it changes no pixel, box, hit test or accessible node. The reason column says why, and what would have to land for it to become **applied**. |
| **removed** | Not in the registry. No property is in this state in V1; the value exists so a future removal has a recorded place. |

Three legacy declarations are not registered at all and are accepted without a diagnostic
(issue #1883): `-webkit-font-smoothing` and `-moz-osx-font-smoothing` (no effect on this rasterizer)
and `clip` (the legacy half of the visually-hidden idiom; `position: absolute`, a 1px box and
`overflow: hidden` already hide the box, which is exactly what `VisuallyHidden` ships). `@supports`
answers true; there is no computed value.

A `parsed only` property is not a bug by itself: several are correct CSS behaviour for a flex-only
layout engine (`justify-items` is ignored on a flex container in CSS too). What would be a bug is a
property that is *documented* as applied and is not, which is what the cross-check prevents.

## 2. Layout

| Property | Status | Consumer / evidence |
|---|---|---|
| `display` | applied | `src/ui/layout/context/style_resolve.cpp` `resolve_display` maps `none`/`contents`/`flex`/`block`/`grid`/`grid-lanes`/`table`/`list-item` onto the formatting contexts (list-item is the block flow and paint generates its marker, [`counters.md`](../design/counters.md)); `grid-lanes` is the lane context ([`grid-lanes-v1.md`](grid-lanes-v1.md)). The earlier `masonry` value is dropped with an unsupported-value diagnostic; `grid_style`, `grid_lanes_layout` |
| `position` | applied | `layout_style.cpp` `apply_position`; `layout` |
| `box-sizing` | applied | `layout_style.cpp` `YGNodeStyleSetBoxSizing`; `layout` |
| `width` | applied | `layout_style.cpp` `apply_dimension`; `layout` |
| `height` | applied | `layout_style.cpp` `apply_dimension`; `layout` |
| `min-width` | applied | `layout_style.cpp` `apply_dimension`; `layout` |
| `min-height` | applied | `layout_style.cpp` `apply_dimension`; `layout` |
| `max-width` | applied | `layout_style.cpp` `apply_dimension`; `layout` |
| `max-height` | applied | `layout_style.cpp` `apply_dimension`; `layout` |
| `aspect-ratio` | applied | `layout_style.cpp` (skipped when both axes are definite, issue #215); `layout` |
| `top` | applied | `layout_style.cpp` `apply_position`; `layout` |
| `right` | applied | `layout_style.cpp` `apply_position`; `layout` |
| `bottom` | applied | `layout_style.cpp` `apply_position`; `layout` |
| `left` | applied | `layout_style.cpp` `apply_position`; `layout` |
| `anchor-name` | parsed only | `none` or a comma-separated list of `--` dashed idents; no code resolves a named anchor. `anchor()`, `anchor-size()`, `position-area` and the anchor-positioning step are not implemented (`stylesheet-v1.md` section 11 lists anchor positioning as Later), so naming an anchor moves no box and paints nothing. Becomes applied when the positioning pass resolves an `anchor-name` on an ancestor; `ui_misc_style` |
| `position-anchor` | parsed only | `auto` or a `--` dashed ident; it selects the default anchor for the inset `anchor()` functions, which are not registered, so nothing reads it yet. Becomes applied with the same anchor-positioning pass; `ui_misc_style` |
| `margin-top` | applied | `layout_style.cpp` `apply_margin`; `layout` |
| `margin-right` | applied | `layout_style.cpp` `apply_margin`; `layout` |
| `margin-bottom` | applied | `layout_style.cpp` `apply_margin`; `layout` |
| `margin-left` | applied | `layout_style.cpp` `apply_margin`; `layout` |
| `padding-top` | applied | `layout_style.cpp` `apply_padding`; `layout` |
| `padding-right` | applied | `layout_style.cpp` `apply_padding`; `layout` |
| `padding-bottom` | applied | `layout_style.cpp` `apply_padding`; `layout` |
| `padding-left` | applied | `layout_style.cpp` `apply_padding`; `layout` |
| `border-top-width` | applied | `layout_style.cpp` `apply_border` (box size) and `paint_properties.cpp` (edge); `layout` |
| `border-right-width` | applied | `layout_style.cpp` `apply_border`; `layout` |
| `border-bottom-width` | applied | `layout_style.cpp` `apply_border`; `layout` |
| `border-left-width` | applied | `layout_style.cpp` `apply_border`; `layout` |
| `border-top-style` | applied | `layout_style.cpp` `apply_border` (box size); `dashed`/`dotted` paint as segments along the edge (`paint_box.cpp` `paint_dashed_borders`), every other line style as a solid strip; `layout`, `paint_border_dash` |
| `border-right-style` | applied | as `border-top-style`; a logical inline-side longhand maps to this physical side; `layout`, `paint_border_dash` |
| `border-bottom-style` | applied | as `border-top-style`; `layout`, `paint_border_dash` |
| `border-left-style` | applied | as `border-top-style`; a logical inline-side longhand maps to this physical side; `layout`, `paint_border_dash` |
| `border-top-color` | applied | `paint_properties.cpp`; `paint_pass` |
| `border-right-color` | applied | `paint_properties.cpp`; `paint_pass` |
| `border-bottom-color` | applied | `paint_properties.cpp`; `paint_pass` |
| `border-left-color` | applied | `paint_properties.cpp`; `paint_pass` |
| `border-top-left-radius` | applied | `paint_properties.cpp` corner radii; `paint_clip`; a uniform border follows it as one anti-aliased ring (`fill_rounded_ring`, `paint_pass`); per-side widths or colours keep square edge strips |
| `border-top-right-radius` | applied | `paint_properties.cpp` corner radii; `paint_clip`; a uniform border follows it as one anti-aliased ring (`fill_rounded_ring`, `paint_pass`); per-side widths or colours keep square edge strips |
| `border-bottom-right-radius` | applied | `paint_properties.cpp` corner radii; `paint_clip`; a uniform border follows it as one anti-aliased ring (`fill_rounded_ring`, `paint_pass`); per-side widths or colours keep square edge strips |
| `border-bottom-left-radius` | applied | `paint_properties.cpp` corner radii; `paint_clip`; a uniform border follows it as one anti-aliased ring (`fill_rounded_ring`, `paint_pass`); per-side widths or colours keep square edge strips |
| `flex-direction` | applied | `layout_style.cpp`; `layout` |
| `flex-wrap` | applied | `layout_style.cpp`; `layout` |
| `flex-grow` | applied | `layout_style.cpp`; `layout` |
| `flex-shrink` | applied | `layout_style.cpp`; `layout` |
| `flex-basis` | applied | `layout_style.cpp`; `layout` |
| `align-items` | applied | `layout_style.cpp`; `layout` |
| `align-self` | applied | `layout_style.cpp`; `layout` |
| `align-content` | applied | `layout_style.cpp`; `layout` |
| `justify-content` | applied | `layout_style.cpp` (flex) and `grid_tracks.cpp` (grid track alignment); `layout`, `grid_layout` |
| `justify-items` | applied | `grid_layout.cpp` supplies the default item alignment for a grid container; CSS ignores it on a flex container; `grid_layout` |
| `justify-self` | applied | `grid_layout.cpp` aligns one grid item in its area; `grid_layout` |
| `grid-template-columns` | applied | `grid_template.cpp` `parse_grid_template`; `grid_tracks.cpp` `size_axis`; `grid_layout` |
| `grid-template-rows` | applied | `grid_template.cpp` `parse_grid_template`; `grid_tracks.cpp` `size_axis`; `grid_layout` |
| `grid-column` | applied | `grid_template.cpp` `parse_grid_line`; `grid_lines.cpp` `resolve_named_lines`; `grid_placement.cpp` `place_items`; `grid_layout` |
| `grid-row` | applied | `grid_template.cpp` `parse_grid_line`; `grid_lines.cpp` `resolve_named_lines`; `grid_placement.cpp` `place_items`; `grid_layout` |
| `grid-auto-columns` | applied | `grid_tracks.cpp` `track_at` sizes implicit columns; `grid_extras_layout` |
| `grid-auto-flow` | applied | `grid_placement.cpp` `place_items` cursor direction and `dense` restart; `grid_layout`, `grid_extras_layout` |
| `grid-auto-rows` | applied | `grid_tracks.cpp` `track_at` sizes implicit rows; `grid_extras_layout` |
| `grid-template-areas` | applied | `grid_lines.cpp` `parse_areas` explicit grid and `<area>-start`/`-end` lines; `grid_extras_layout` |
| `border-collapse` | applied | `collapse` overlaps adjacent cell borders by the narrower facing width (`table_columns.cpp` `compute_overlaps`); `separate` uses `border-spacing`; inherited; `table_layout` |
| `border-spacing` | applied | One or two px lengths between cells and the table edge in the separate model (`table_model.cpp` `read_style`); inherited; `table_layout` |
| `caption-side` | applied | `top`/`bottom` places a `table-caption` above or below the grid (`table_model.cpp`); inherited; `table_layout` |
| `table-layout` | applied | `fixed` sizes columns from `col` and the first row when the table width is definite (`table_columns.cpp` `size_columns_fixed`); `auto` is content-driven; `table_layout` |
| `row-gap` | applied | `layout_style.cpp` (flex) and `grid_tracks.cpp` `resolve_gap` (grid); `layout`, `grid_layout` |
| `column-gap` | applied | `layout_style.cpp` (flex) and `grid_tracks.cpp` `resolve_gap` (grid); `layout`, `grid_layout` |
| `order` | applied | `layout_engine.cpp` `child_layout_order` orders the layout children in ascending `order` (stable, so ties keep source order) and the box walk uses the same permutation; `property_effects` |
| `field-sizing` | applied | `layout_engine.cpp` makes a `content` field a measured leaf; `layout` |
| `overflow-x` | applied | `layout_style.cpp` (layout overflow) and `paint_pass.cpp` (child clip); `paint_clip` |
| `overflow-y` | applied | `layout_style.cpp` (layout overflow) and `paint_pass.cpp` (child clip); `paint_clip` |
| `scrollbar-gutter` | applied | `layout_style.cpp` `apply_scrollbar_gutter`; `scroll_properties` |
| `scroll-snap-type` | applied | `none` or one of x, y, block, inline or both with mandatory or proximity (`proximity` when omitted, as in CSS), validated by `scroll_snap_values.cpp` and `@supports`. `scroll_snap_style.cpp` records the container in the scroll controller's snap table (`scene/scroll_snap.cpp`, a thread-local side table, so a plain node pays no byte); a drag released slowly (`InputPump::release_pan`) and a fling that comes to rest (`advance_scroll_motion`) start the eased move to the nearest snap position of the container's snap areas, and reduced motion jumps. `mandatory` always snaps; `proximity` only within a quarter of the scrollport. A wheel notch and a keyboard arrow/page step record their direction and settle on the next snap position in that direction (not the nearest behind it) when the move ends; a position already rested on is left unless the gesture overshot it by half the gap to the following one; `scroll_snap_input` |
| `scroll-snap-align` | applied | one or two of `none`, `start`, `end` or `center` (the first is the block axis, the second the inline axis, one value is both): the edge of the snap area that lines up with the matching edge of the snapport (the scrollport inset by `scroll-padding`); the area is the node's border box outset by `scroll-margin`, and descendants of a nested scroll container belong to that container, not this one; `scroll_snap` |
| `scroll-snap-stop` | applied | `normal` or `always`, validated by `scroll_snap_values.cpp` and `@supports`. A directional wheel/keyboard settle is capped at the first `always` position past the gesture origin, so one gesture cannot skip it. The drag/fling nearest settle does not consult it (a fling is steered by momentum, not the gesture's accumulated delta); `scroll_snap_input` |
| `scroll-margin-top` | applied | a length or percentage; the `scroll-margin` shorthand expands to the four sides. Outsets the snap area on that side when `scroll-snap-align` picks a position (px and the absolute units, `em`/`rem` against the node's font size and 16 px, a percentage of the area's own extent). `scroll_into_view` also outsets the revealed rect by it (a percentage there resolves against the scroller's scrollport); `scroll_snap_input` |
| `scroll-margin-right` | applied | a length or percentage; the `scroll-margin` shorthand expands to the four sides. Outsets the snap area on that side when `scroll-snap-align` picks a position (px and the absolute units, `em`/`rem` against the node's font size and 16 px, a percentage of the area's own extent). `scroll_into_view` also outsets the revealed rect by it (a percentage there resolves against the scroller's scrollport); `scroll_snap_input` |
| `scroll-margin-bottom` | applied | a length or percentage; the `scroll-margin` shorthand expands to the four sides. Outsets the snap area on that side when `scroll-snap-align` picks a position (px and the absolute units, `em`/`rem` against the node's font size and 16 px, a percentage of the area's own extent). `scroll_into_view` also outsets the revealed rect by it (a percentage there resolves against the scroller's scrollport); `scroll_snap_input` |
| `scroll-margin-left` | applied | a length or percentage; the `scroll-margin` shorthand expands to the four sides. Outsets the snap area on that side when `scroll-snap-align` picks a position (px and the absolute units, `em`/`rem` against the node's font size and 16 px, a percentage of the area's own extent). `scroll_into_view` also outsets the revealed rect by it (a percentage there resolves against the scroller's scrollport); `scroll_snap_input` |
| `scroll-padding-top` | applied | `auto` (zero) or a non-negative length or percentage; the `scroll-padding` shorthand expands to the four sides. Insets the snapport on that side of the snap container (px and the absolute units, `em`/`rem`, a percentage of the scrollport extent). `scroll_into_view` also shrinks its effective window by it (a percentage there resolves against the scroller's scrollport); `scroll_snap_input` |
| `scroll-padding-right` | applied | `auto` (zero) or a non-negative length or percentage; the `scroll-padding` shorthand expands to the four sides. Insets the snapport on that side of the snap container (px and the absolute units, `em`/`rem`, a percentage of the scrollport extent). `scroll_into_view` also shrinks its effective window by it (a percentage there resolves against the scroller's scrollport); `scroll_snap_input` |
| `scroll-padding-bottom` | applied | `auto` (zero) or a non-negative length or percentage; the `scroll-padding` shorthand expands to the four sides. Insets the snapport on that side of the snap container (px and the absolute units, `em`/`rem`, a percentage of the scrollport extent). `scroll_into_view` also shrinks its effective window by it (a percentage there resolves against the scroller's scrollport); `scroll_snap_input` |
| `scroll-padding-left` | applied | `auto` (zero) or a non-negative length or percentage; the `scroll-padding` shorthand expands to the four sides. Insets the snapport on that side of the snap container (px and the absolute units, `em`/`rem`, a percentage of the scrollport extent). `scroll_into_view` also shrinks its effective window by it (a percentage there resolves against the scroller's scrollport); `scroll_snap_input` |
| `direction` | applied | `layout_style.cpp` (layout direction) and `paint_properties.cpp` (logical edges); `logical_layout` |
| `margin-inline-start` | applied | `layout_style.cpp` Start/End edges; `logical_layout` |
| `margin-inline-end` | applied | `layout_style.cpp` Start/End edges; `logical_layout` |
| `padding-inline-start` | applied | `layout_style.cpp` Start/End edges; `logical_layout` |
| `padding-inline-end` | applied | `layout_style.cpp` Start/End edges; `logical_layout` |
| `inset-inline-start` | applied | `layout_style.cpp` `apply_position`; `logical_layout` |
| `inset-inline-end` | applied | `layout_style.cpp` `apply_position`; `logical_layout` |
| `border-inline-start-width` | applied | `layout_style.cpp` and `paint_properties.cpp`; `logical_layout` |
| `border-inline-start-style` | applied | `layout_style.cpp` and `paint_properties.cpp`; `logical_layout` |
| `border-inline-start-color` | applied | `paint_properties.cpp` `inline_color`; `logical_layout` |
| `border-inline-end-width` | applied | `layout_style.cpp` and `paint_properties.cpp`; `logical_layout` |
| `border-inline-end-style` | applied | `layout_style.cpp` and `paint_properties.cpp`; `logical_layout` |
| `border-inline-end-color` | applied | `paint_properties.cpp` `inline_color`; `logical_layout` |

## 3. Paint

| Property | Status | Consumer / evidence |
|---|---|---|
| `background-color` | applied | `paint_pass.cpp` `paint_background`; `paint_pass`; the colour grammar is the shared one in stylesheet-v1 section 8.2 (relative colour syntax and `color-mix()` in `lab`/`lch`/`oklch`/`hwb` included; `color_spaces`, `color_relative`, `color_functions`) |
| `background-image` | applied | a comma-separated list of gradient layers and `none`, painted bottom to top (#614); each layer is a `linear-gradient()` (2-8 stops, `deg`/`turn`/`rad`/`grad` or `to <side\|corner>`) or a `radial-gradient()` (`circle`/`ellipse`, the four size keywords or explicit radii, an `at` position), each with a `repeating-` form (#613); a stop is `<color> <position>{0,2}` (two positions are two stops) with a percentage or absolute length (`px`, `cm`, `mm`, `Q`, `in`, `pt`, `pc`; px resolves against the gradient line or ray at paint time), a conic stop an angle or percentage, positions outside 0..1 are kept, colour hints and `em` are refused (#617); a stop position `calc(<percentage> +/- <length>)` is accepted, resolved at paint time through a pooled side table (#1881), other `calc()` forms are refused; one `url()` on its own (not in a list with gradients) names an image asset the way an `Image` source does and paints over the background colour, clipped to the rounded border box, with `background-size` `cover`, `contain` or `auto` (`auto` draws the image once at its own size: a decoded size is not known to paint, so it does not tile) or a px/% size (tiles as a gradient does) and `background-position`; the `background` shorthand expands to this and the four other longhands, putting the colour on the final layer only and rejecting `url()`, origin/clip/attachment keywords and invalid geometry with a diagnostic; `paint_gradient.cpp`, `style/values/background_layers.cpp`, `style/values/gradient_radial.cpp`, `property_background.cpp` (#457, #613, #614, #1883) |
| `background-clip` | applied | `border-box` (initial) or `text`; `padding-box`, `content-box` and other values drop the declaration with a diagnostic. `text` paints the node's background (colour, `url()` image and gradients) into an isolated layer masked by the coverage of the node's own glyphs, inline spans included; children, text decorations, borders and shadows are not part of the shape and paint as usual, so `color: transparent` leaves only the background. A sink that cannot isolate or mask paints the background unclipped. Not per-node paint-cached. The `background` shorthand neither accepts `text` nor resets this longhand. `paint_background_clip.cpp`; [design](../design/background-clip-text.md); `paint_background_clip`, `background_clip_text_gpu` |
| `-webkit-background-clip` | applied | Registry alias of `background-clip` (one computed value) |
| `background-size` | applied | Per-layer geometry of the `background-image` list (#1883 slice 5), each a comma-separated list that repeats cyclically over the image layers: `auto`/`cover`/`contain` (the border box, since a gradient has no intrinsic size) or 1-2 px/% lengths; `background-position`: 1-4 values (keywords, px, %, and the `right 10px bottom 20px` edge form); `background-repeat`: `repeat-x`/`repeat-y` or 1-2 of `repeat`/`space`/`round`/`no-repeat`. The positioning area is the border box (the padding box `background-origin` is a follow-up). A repeat past 256 tiles draws the first 256 and counts the layer in `PaintStats::background_layers_truncated`; a tile reaching outside the box is cut to the box's rounded clip; an absent or initial geometry keeps the single-box fast path. Lists are aggregate-backed (`layer_geometry.hpp`); an invalid list drops the declaration with a diagnostic; the `background` shorthand emits all geometry longhands (`property_background.cpp`). `paint_background_geometry.cpp`, `style/values/layer_geometry.cpp`; `paint_background_geometry`, `background_geometry` |
| `background-position` | applied | Per-layer position of the `background-image` tiles; grammar and behaviour under `background-size`. `paint_background_geometry.cpp`, `style/values/layer_geometry.cpp`; `paint_background_geometry` |
| `background-repeat` | applied | Per-layer repeat style (`repeat-x`, `repeat-y`, 1-2 of `repeat`/`space`/`round`/`no-repeat`); see `background-size`. `paint_background_geometry.cpp`, `style/values/layer_geometry.cpp`; `paint_background_geometry` |
| `fill` | applied | Colour, `none` or `currentColor` on a `Path` node (`PaintKind::Vector`), inherited with an empty initial so an undeclared value keeps the SVG document's own fill; `paint_vector.cpp` threads the tri-state override into `VectorDraw`, `paint_sinks.cpp` applies it to the decoded shape paint (colour resolved against the node's `color`) and keys the texture by the override identity so distinct overrides do not alias; `property_registry`, `paint_vector_css` |
| `stroke` | applied | Colour, `none` or `currentColor` on a `Path` node, inherited with an empty initial; same paint path as `fill`, with `stroke-width`/`stroke-linecap` updating or creating the shape stroke and CSS overrides beating the SVG document paint; `property_registry`, `paint_vector_css` |
| `stroke-width` | applied | Non-negative px length or bare number (a bare number is a px length in V1; other units are diagnosed and dropped), inherited with an empty initial; updates an existing shape stroke or a CSS `stroke` stroke in `paint_sinks.cpp`/`paint_vector.cpp`, and 0 removes the stroke; `property_registry`, `paint_vector_css` |
| `stroke-linecap` | applied | `butt`, `round` or `square`, inherited with an empty initial; updates the shape stroke cap through `VectorDraw::stroke_cap`; `property_registry`, `paint_vector_css` |
| `stroke-dasharray` | applied | `none` or 1-16 non-negative px lengths/bare numbers (more is diagnosed and dropped), inherited with the `none` initial; applied to the shape stroke through `StrokeStyle::dash`, which the ThorVG and GPU backends normalize (an odd list repeats, an all-zero list is solid); a dashed vector is painted live because the paint-cache op encoding cannot carry a borrowed pattern; `property_registry`, `paint_vector.css`, `path_dash` |
| `stroke-dashoffset` | applied | A finite px length or bare number (negative allowed), inherited with the `0` initial; sets `StrokeStyle::dash_offset`; an animated phase is grounded out of the GPU document encoding and re-applied per raster, so a line-draw reuses the flattened geometry; `property_registry`, `paint_vector.css`, `path_dash` |
| `d` | applied | Absolute path data using M/L/H/V/C/S/Q/T/Z (relative forms resolve at parse; arcs are refused with a diagnostic), not inherited, empty initial; replaces the embedded document's geometry while keeping its paint, so a `Path` can morph from CSS; a `d`-overridden vector is painted live; `property_registry`, `paint_vector.css`, `vector_paint_override`, `path_data_parse`; `svg_animation`, `svg_animation_golden` |
| `mask-image` | applied | Same layer-list grammar as `background-image` (linear, radial and conic gradients, `none`), or one `url()` on its own (PNG/JPEG/WebP asset or `https://` source, as `background-image`; not SVG): an alpha mask of the image, whatever `mask-mode` says, with `mask-size`/`-position`/`-repeat`/`-origin`/`-clip`; `auto`, `cover` and `contain` draw it once (no tiling), a px/% size tiles (give both lengths: one with `auto` stretches), and an image not loaded or missing is transparent, so the node is hidden (`paint_background_clip`, `mask_image_url_gpu`). `paint_pass.cpp` opens an isolated layer for the node, paints it, then draws the mask image (`paint_gradient.cpp` `paint_mask_image`) into a second target and multiplies the layer by its alpha (`mask-mode: alpha`, RHI 1.19; [`offscreen-layers.md`](../design/gpu/offscreen-layers.md) 5.2). The mask covers the border box by default (`mask-clip`), unrounded; `mask-composite` combines the layers (below). A sink that cannot isolate or mask paints the node unmasked. A masked node is never per-node paint-cached; its mask rides in the subtree draw list. Measured against Chromium (linear, radial and conic masks, opacity 1 and 0.5): a linear ramp is within 2 of 255, radial within about 8 (32x32 cells) and conic within 5 (64x64 cells); see offscreen-layers.md 5.2, 5b. The `mask` shorthand (`<mask-reference> || <position> [/ <size>] || <repeat-style> || <masking-mode>` per layer) expands to `mask-image` and the seven longhands below, emitting every longhand so unnamed ones reset; `margin-box` rejects the whole declaration with a diagnostic (`property_mask.cpp`; `mask_layers`). `paint_mask` |
| `mask-size` | applied | Per-layer geometry of the `mask-image` list (#617), each a comma-separated list that repeats cyclically over the layers. `mask-size`: `auto`/`cover`/`contain` (all the border box, since a gradient has no intrinsic size) or 1-2 px/% lengths; `mask-position`: 1-4 values (keywords, px, %, and the `right 10px bottom 20px` edge form); `mask-repeat`: `repeat-x`/`repeat-y` or 1-2 of `repeat`/`space`/`round`/`no-repeat`; `mask-mode`: `alpha`, `luminance` (sRGB coefficients folded into each stop's alpha before the ramp is sampled, exact for opaque stops) and `match-source` (alpha, for gradients). Lengths are px and % only (no em/rem/calc). A repeat that needs more than 256 tiles draws the first 256 and is counted in `PaintStats::mask_layers_truncated`; a zero-size tile paints nothing; a tile reaching outside the `mask-clip` box is clipped to it. An invalid list drops the declaration with a diagnostic. `paint_gradient.cpp`, `paint_mask_tiles.cpp`, `style/values/mask_layers.cpp`; `mask_layers`, `paint_mask_geometry` The `mask` shorthand (`property_mask.cpp`) expands each layer into the eight longhands (every one emitted, so unnamed ones reset) and rejects `margin-box` with a diagnostic. |
| `mask-position` | applied | Per-layer position of the `mask-image` tiles; grammar and behaviour under `mask-size`. `paint_mask_tiles.cpp`; `paint_mask_geometry` |
| `mask-repeat` | applied | Per-layer repeat style (`repeat-x`, `repeat-y`, 1-2 of `repeat`/`space`/`round`/`no-repeat`); see `mask-size`. `paint_mask_tiles.cpp`; `paint_mask_geometry` |
| `mask-mode` | applied | Per-layer `alpha`, `luminance` or `match-source` (alpha for gradients); see `mask-size`. `paint_gradient.cpp` `emit_gradient`; `paint_mask_geometry` |
| `mask-origin` | applied | Per-layer positioning area of the `mask-image` tiles: `border-box` (initial), `padding-box` or `content-box` (`fill-box` is the content box, `stroke-box` and `view-box` the border box, as for an element with a CSS layout box; `margin-box` is refused). The padding box is inside the borders and the content box inside the padding; the tiles of `mask-size`/`mask-position`/`mask-repeat` are laid out in it. `paint_gradient.cpp` `resolve_mask_boxes`; `mask_layers`, `paint_mask_geometry` |
| `mask-clip` | applied | Per-layer painting area: the `mask-origin` values or `no-clip`. A tile reaching outside the box is cut to it (unrounded); `no-clip` paints the tiles whole; an empty box paints nothing for the layer. In the `mask` shorthand one box is both origin and clip, two are origin then clip. `paint_gradient.cpp` `emit_layers`; `paint_mask_geometry` |
| `mask-composite` | applied | Per-layer `add` (initial), `subtract`, `intersect` or `exclude`: how a layer combines with the layers below it (source-over, source-out, source-in, xor); the bottom layer's value is ignored, as in Chromium, and a `none` layer that intersects or subtracts empties what is below. A non-`add` layer is drawn into its own pooled target and combined once (`PaintSink::begin_mask_layer`; RHI 1.21 `SourceOut`/`Xor`, `DestinationIn` for intersect; [`offscreen-layers.md`](../design/gpu/offscreen-layers.md) 5.2e); a sink or renderer that cannot (no pipeline, no free pooled target) drops that layer and counts it in `layer_masks_unsupported()`. `paint_gradient.cpp` `emit_layers`, `batched2d_mask_part.cpp`; `mask_layers`, `paint_mask_geometry`, `layer_mask_composite` |
| `filter` | applied | A `var()` anywhere in the list (a `drop-shadow()` colour) is substituted and judged at computed-value time, not rejected at parse time. `none` or a list of `blur(<length>)`, `drop-shadow(<color>? <length>{2,3})` (px or bare numbers; the drop-shadow blur is a standard deviation, as in CSS) and the colour functions `brightness()`, `contrast()`, `saturate()`, `grayscale()`, `sepia()`, `invert()`, `opacity()` (`<number>|<percentage>`, never negative, an omitted argument is 1, and grayscale/sepia/invert/opacity clamp at 1) and `hue-rotate(<angle>|0)` (deg, grad, rad, turn). Adjacent blurs fold and up to three adjacent colour functions share one renderer step; a list may need at most three steps (nine colour functions in three runs); an identity (`brightness(1)`, `grayscale(0)`, `hue-rotate(360deg)`) is dropped; an argument may be `calc()`, `min()`, `max()` or `clamp()` of typed operands (numbers, px, percentages of 1, angles; `filter_calc`): a context unit such as `em`, a type mismatch, a division by zero or a negative blur or amount drops the declaration; `url()` and every other function is `UnsupportedValue` and drops the declaration, as `backdrop-filter` does. The argument rules are measured in Chromium (`tests/fixtures/chromium_color_filter.hpp`). `filter_value.cpp` parses; `paint_filter.cpp` resolves the chain (sigma clamped to `glassMaxBlurRadius`, an omitted colour is `currentcolor`) and `paint_pass.cpp` opens an isolated layer whose `LayerDraw` carries it. `Batched2DRenderer` runs it on the layer's target before the mask and the opacity (`batched2d_layer_filter.cpp`, `glass_filter.cpp`; the glass blur program, mode 3 for the colour functions, no new pipeline or RHI feature; [`offscreen-layers.md`](../design/gpu/offscreen-layers.md) 5.2d). Its reach (3 sigma, plus the shadow offset; a colour function moves no pixel and adds none) is folded into the node's paint outsets and its damage dependency sigma, so damage and culling cover the halo. A sink that cannot isolate, or a renderer without the blur pipeline (or the mask pipeline, for a shadow) or a free pooled target, paints the node unfiltered and counts it. Not per-node paint-cached. `CpuPaintSink` (the CPU twin) runs the colour functions on its layer pair (`cpu_layer.cpp`) and ignores blur and drop-shadow. `filter_value`, `filter_color`, `paint_filter`, `layer_filter_null`, `layer_filter_gpu`, `layer_color_filter_gpu`, `cpu_color_filter` |
| `color` | applied | `paint_pass.cpp` `current_color` (also the `currentColor` base); `paint_text`; a relative colour (`oklch(from currentColor ...)`, stylesheet-v1 section 8.2) reads this element's resolved `color` (the inherited one for a self-reference), supplied by `var_color.cpp` `color_context_for`; `::selection` `color` recolours the selected glyphs (`paint_selection.cpp` `selection_text_color`; undeclared keeps the element colour); `color_relative`, `color_functions`, `selection_style` |
| `color-scheme` | applied | inherited; `var_resolve.cpp` `color_context_for` reads it to pick the `light-dark()` branch (issue #620); `color_functions` |
| `opacity` | applied | `paint_pass.cpp` effective-opacity product; `paint_opacity` |
| `mix-blend-mode` | applied | One keyword (`normal` initial, not inherited); `blend_mode.hpp` grammar shared by the validator, `@supports` and paint. A non-`normal` value isolates the node (`paint_pass.cpp` opens a layer whatever `isolate_group_opacity` says) and the layer composites into the backdrop with the mode's blend function (Compositing 1 section 5; premultiplied form `co = (1-as)*Cb + (1-ab)*Cs + B(Cb,Cs)`, `ao = as + ab - as*ab`): `paint_pass` (isolation), `layer_blend_null`, `layer_blend_gpu`, `layer_blend_golden`, `cpu_blend` (the CPU twin). Separable modes (`multiply`, `screen`, `overlay`, `darken`, `lighten`, `color-dodge`, `color-burn`, `hard-light`, `soft-light`, `difference`, `exclusion`, `plus`) and the non-separable `hue`/`saturation`/`color`/`luminosity` run on Vulkan through a dedicated fullscreen composite (`blend_composite.frag`, RHI 1.27 two sampled targets) over a backdrop copy, and on the CPU twin; a sink or backend without that pass (WebGPU, D3D12, Metal, a presentable or multisampled frame, a pooled target that ran out) composites the layer as `normal` and counts it in `layer_blends_unsupported()` — the content is never dropped. A blended node is never per-node paint-cached; its mask and blend ride in the subtree draw list, and damage under its box repaints it whole (`DamageTracker::add_blend_dependencies`). |
| `box-shadow` | applied | `paint_pass.cpp` `paint_box_shadows` and `scene_style_sync.cpp` outsets; `paint_shadow`; outer shadows are carved to the rounded border box (#461) and `inset` shadows paint inside it above the background (#612); transitions and keyframes interpolate the list (`shadow_interpolation.cpp`, #462) |
| `text-shadow` | applied | `paint_text.cpp` installs `TextShadowSink` (`paint_text_shadow.cpp`) around the payload emission, so every run - wrapped lines, span slices, the ellipsized line, the preedit - gets its shadows behind its glyphs; `scene_style_sync.cpp` folds the reach into the paint outsets; transitions and keyframes interpolate the list (`interpolate_text_shadow`, #616); `paint_text_shadow`, `text_shadow_interpolation` |
| `z-index` | applied | `scene_style_sync.cpp` → `Node::set_z_index`, read by `for_each_by_z`; `z_order` |
| `clip-path` | applied | `clip_path.cpp` parses `inset()` (with `round`), `circle()` and `ellipse()` into a clip record; the fragment shader and `CpuCanvas` share `gpu::clip::covers_pixel` (ADR-068 slice 4, #672). `polygon([nonzero|evenodd,] x y, …)` parses into a `Polygon` record with a pooled vertex run (slice 5, #673; 256 vertices per polygon and 4096 per frame, over-limit degrades to the bounding box and is counted). `url()`/`path()` are out of scope and report `unsupported` rather than being silently ignored, so the gap is counted instead of painted unclipped. Transitions and keyframes interpolate same-kind shapes (`clip_path_interpolation.cpp`, #674; `inset()` edges and radii, `circle()`/`ellipse()`, `polygon()` of equal size and fill rule) and switch discretely otherwise. The paint pass reads `clip-path` (issue #615): a node with a basic shape and a shape-capable sink (`PaintSink::supports_shape_clip`) pushes the shape around its whole rendering — backdrop, shadow, box, content and children — inside its layer and outside the overflow clip, and pops it after outline/collapsed borders. The shape resolves against the border box (the CSS reference box) and maps through axis-scale/quarter-turn frames like the overflow clip; other frames, `none`, malformed and `url()`/`path()` values paint unclipped. The shape is part of the paint-cache record (side table) and the child clip fingerprint, so a replay is byte-identical. Hit testing applies the same shape: `sync_scene_style` stores it on the node (`NodeClip` slot, box-local) and `hit_test`/`hit_test_deep` reject points outside it for the whole subtree. `clip_path`, `clip_polygon`, `clip_path_interpolation`, `paint_clip`, `cpu_rounded_sink` |
| `transform` | applied | `scene_style_sync.cpp` → `Node::set_transform`; `transform` |
| `transform-origin` | applied | `scene_style_sync.cpp` resolves the matrix around the origin; `scene_style_sync` |
| `translate` | applied | `none` or 1-2 length/percentage values; `scene_style_sync.cpp` composes translate, rotate, scale, then `transform` in one origin (`transform.cpp`); `scene_style_sync`, `individual_transform_scroll_snap` |
| `rotate` | applied | `none`, an angle or `z <angle>`; `x`/`y`/vector forms are 3D and rejected; same composition as `translate`; `scene_style_sync`, `individual_transform_scroll_snap` |
| `scale` | applied | `none` or 1-2 numbers/percentages (a third value is 3D and rejected); same composition as `translate`; `scene_style_sync`, `individual_transform_scroll_snap` |
| `backdrop-filter` | applied | `paint_properties.cpp` `backdrop_filter_value` → glass sigma; `glass_paint` |
| `-webkit-backdrop-filter` | applied | Registry alias of `backdrop-filter` (one computed value); `glass_style` |
| `-webkit-mask-image` | applied | Registry alias of `mask-image` (one computed value), folded at the expand step so the two spellings cannot fight in the cascade (#617); behaves exactly as `mask-image` above |
| `-webkit-mask-size` | applied | Registry alias of `mask-size` (one computed value), folded at the expand step so the two spellings cannot fight in the cascade (#617); behaves exactly as `mask-size` above |
| `-webkit-mask-position` | applied | Registry alias of `mask-position` (one computed value), folded at the expand step so the two spellings cannot fight in the cascade (#617); behaves exactly as `mask-position` above |
| `-webkit-mask-repeat` | applied | Registry alias of `mask-repeat` (one computed value), folded at the expand step so the two spellings cannot fight in the cascade (#617); behaves exactly as `mask-repeat` above |
| `-webkit-mask-mode` | applied | Registry alias of `mask-mode` (one computed value), folded at the expand step so the two spellings cannot fight in the cascade (#617); behaves exactly as `mask-mode` above |
| `-webkit-mask-origin` | applied | Registry alias of `mask-origin` (one computed value), folded at the expand step so the two spellings cannot fight in the cascade (#617); behaves exactly as `mask-origin` above |
| `-webkit-mask-clip` | applied | Registry alias of `mask-clip` (one computed value), folded at the expand step so the two spellings cannot fight in the cascade (#617); behaves exactly as `mask-clip` above |
| `-webkit-mask-composite` | applied | Registry alias of `mask-composite` (one computed value), folded at the expand step so the two spellings cannot fight in the cascade (#617); behaves exactly as `mask-composite` above |
| `window-backdrop` | applied | `window_backdrop_request.cpp` reads the **root node's inline** declaration and hands it to the HAL. A stylesheet rule is not read: the window material is chosen before the host exists (glass-v1 section 6). `property_effects` |
| `outline-width` | applied | `thin`/`medium`/`thick` or a non-negative px length (em/rem are rejected, as painted lengths resolve no relative units); `outline_values.cpp` grammar, shared with `@supports` and the `outline` shorthand (`property_outline.cpp`, which resets the omitted components); `paint_outline.cpp` paints it as a ring that lies over the node's children, after them in paint order, snapped to whole device pixels like a border; `scene_style_sync.cpp` folds width plus offset into the paint outsets so damage and culling cover it; `outline_paint`, `ui_misc_style` |
| `outline-style` | applied | `none`, `auto` or a border line style except `hidden`; every drawing style paints one solid line (no dash primitive yet), and `auto` is a Tessera-defined solid ring in the text colour, not an OS focus ring; `paint_outline.cpp`; `outline_paint`, `ui_misc_style` |
| `outline-color` | applied | `currentColor` (initial) or a colour; `paint_outline.cpp`; `outline_paint` |
| `outline-offset` | applied | a px length, negative allowed: the gap between the border box and the ring (it follows a uniform `border-radius` plus gap plus line); not reset by the `outline` shorthand; `paint_outline.cpp`; `outline_paint` |
| `caret-color` | applied | `auto` (the text colour, inherited) or a colour; `paint_selection.cpp` `caret_fill` colours the editing caret, `transparent` hides it; `outline_paint` |
| `accent-color` | applied | `auto` (the initial) or a colour, inherited. `compute_style` publishes the engine-owned `--tessera-accent-color` custom property: a declared colour is carried as its computed token stream, `currentColor` is resolved against the element's own `color` (a child with its own `color` resolves it again, as CSS does for an inherited `currentColor`), and `auto` leaves it absent so a widget keeps its theme `--accent`; the library's Checkbox, Radio, Switch, Range and Progress accent parts read it as `var(--tessera-accent-color, var(--accent))`; `accent_color`, `ui_misc_style` |
| `object-fit` | applied | `fill`, `contain`, `cover`, `none` or `scale-down`; `paint_image.cpp` reads the computed property into `ImageDraw.fit` (it wins over the `Image fit=` prop), `image_fit.hpp` `image_fit_placement` resolves the dest box and sampled uv against the decoded extent (`scale-down` is `min(contain, none)`), and `paint_sinks.cpp` hands both to the renderer's textured quad; `ui_misc_style`, `image_fit`, `paint_image_sources` |
| `object-position` | applied | one to four position keywords or lengths (`left 10px top 5px`, `50% 25%`, `right bottom`; px and `%`, an `em` length keeps the centred initial); `paint_image.cpp` parses the declared value into `ImageDraw.position`, `image_fit.hpp` `image_fit_placement` offsets the `none`/`contain` dest box by `free space * fraction + px` and slides the `cover` sampling window the same way (kept inside the texture, so cover never shows a gap), `fill` ignores it, and the paint cache replays it with the fit; `image_fit`, `ui_misc_style` |

## 4. Typography

| Property | Status | Consumer / evidence |
|---|---|---|
| `font-size` | applied | `text_measure.cpp` `text_style_from`; `text_measure` |
| `font-weight` | applied | `text_measure.cpp`; `paint_text` |
| `font-style` | applied | `text_measure.cpp` sets `TextStyle::italic`; `property_effects` |
| `line-height` | applied | `text_measure.cpp`; `text_measure` |
| `letter-spacing` | applied | `text_measure.cpp`; `text_measure` |
| `word-spacing` | applied | `text_measure.cpp` (additive per painted ASCII space); `word_spacing` |
| `font-feature-settings` | applied | `text_measure.cpp` `text_style_from` -> `font_features.cpp` -> `TextStyle::features` -> `harfbuzz_shaper.cpp` hb_feature_t; per-span runs via `TextFeatureRunsId` (`text_feature_runs`); `font_features` |
| `font-variant-ligatures` | applied | same path (`none`, `[no-]common-ligatures`, `[no-]discretionary-ligatures`, `[no-]historical-ligatures`, `[no-]contextual`); `font_features` |
| `font-variant-numeric` | applied | same path (`lining-nums`, `oldstyle-nums`, `proportional-nums`, `tabular-nums`, fractions, `ordinal`, `slashed-zero`); `font_features` |
| `font-variant-caps` | applied | same path (`normal`, `small-caps` = `smcp`, `all-small-caps` = `smcp` + `c2sc`, `petite-caps` = `pcap`, `all-petite-caps` = `pcap` + `c2pc`, `unicase` = `unic`, `titling-caps` = `titl`); keyword grammar and tags in `font_variant.cpp`, invalid or conflicting values rejected whole; the `font-variant` shorthand expands to the six longhands in `property_font_variant.cpp`; no synthesis, so a face without the feature (the bundled fixture has `smcp`/`c2sc` only) leaves the run unchanged; `font_features` |
| `font-variant-east-asian` | applied | same path as `font-variant-caps`; `font_features` |
| `font-variant-position` | applied | same path as `font-variant-caps`; `font_features` |
| `font-variant-alternates` | applied | `font_variant_alternates.cpp` grammar (functions at most once; integer arguments or names resolved per family against `@font-feature-values` in `font_feature_values.cpp`, an unknown or other-family name selecting nothing; carried per span through `TextFeatureRunsId` and resolved through `StyleProvider::font_feature_values()` in paint, layout, list markers, field/caret geometry and static selection); `font_features`, `font_feature_values`, `text_feature_runs` |
| `font-kerning` | applied | `auto`, `normal` or `none`: `text_measure.cpp` passes it to `font_features.cpp` `parse_font_features`, which sets the OpenType `kern` feature (`none` off, `normal` on, `auto` leaves the shaper's default) before `font-feature-settings`, so a raw `kern` setting wins; inherited; `font_misc_style` |
| `font-optical-sizing` | parsed only | `auto` or `none`; the one committed face has no `opsz` axis to vary, so nothing reads it. Becomes applied with a variable font that carries one (`font-variation-settings` below); `font_misc_style` |
| `font-size-adjust` | parsed only | `none`, or a number or `from-font` optionally after a metric keyword (`ex-height`, `cap-height`, `ch-width`, `ic-width`, `ic-height`); the aspect-value scaling of the used font size is not built, so it computes only. Becomes applied when `text_style_from` scales `font-size` by the face's metric ratio; `font_misc_style` |
| `font-stretch` | parsed only | `normal`, a width keyword (`ultra-condensed` to `ultra-expanded`) or a non-negative percentage; the text seam selects one face and has no width axis or condensed cut, as for `font-family`; `font_misc_style` |
| `font-synthesis` | parsed only | `none` or one to four of `weight`, `style`, `small-caps`, `position`; the engine neither synthesizes nor refuses a synthetic bold or italic of the one face today. Becomes applied with the font-family fallback list (#1310); `font_misc_style` |
| `font-variation-settings` | parsed only | `normal` or a comma-separated list of `"tag" number` axis settings (tags are case-sensitive); the one committed face is not variable, so no axis exists to set. Becomes applied with a variable face reaching `hb_font_set_variations`; `font_misc_style` |
| `text-align` | applied | `paint_text.cpp` line start offset; `paint_text_decoration` |
| `text-align-last` | applied | `auto` (initial) keeps the last line at `text-align`; `start`/`end`/`left`/`right`/`center` move the last line only. Layout and line breaking are unchanged, so the caret and IME box follow the same offset (`paint_text.cpp`, `paint_text_flex.cpp`); `paint_text_wrap` |
| `text-transform` | applied | `text_measure.cpp` `parse_text_transform`; `text_transform` |
| `white-space` | applied | `text_measure.cpp` `parse_white_space`; `text_measure` |
| `white-space-collapse` | applied | `collapse` (initial) or `preserve`: `text_measure.cpp` `parse_text_flow` maps it into `TextStyle`, and the wrap and paint keep a collapsing mode's edge blanks literal under `preserve` (`text_wrap.cpp`, `text_wrap_segments.cpp`, `text_paint.cpp`); `breaks`/`preserve-breaks`/`preserve-spaces` compute as `collapse` in V1; `text_flow`, `text_layout`, `text_paint` |
| `text-overflow` | applied | `text_measure.cpp` `parse_text_overflow` → `paint_text_runs.cpp` emits the fitted prefix plus `…`; `property_effects` |
| `text-indent` | applied | one length (`px`/`em`/`rem`, negative hangs) in `text_measure.cpp` `parse_text_flow`, first line only in `text_wrap.cpp`; percentages, `hanging` and `each-line` are rejected; `text_flow` |
| `text-wrap` | applied | `nowrap` folds into `white-space`, `balance` re-wraps 2-6 line texts at the narrowest width (`text_wrap.cpp`); `pretty` and `stable` compute as `wrap`; `text_flow` |
| `line-clamp` | applied | `none` or an integer: layout keeps N lines and paint ends the last with `…` (`text_wrap.cpp`, `paint_text_runs.cpp`); no `-webkit-` alias, no block-ellipsis string; `text_flow` |
| `overflow-wrap` | applied | `normal` lets an over-long word overflow; `anywhere`/`break-word` split it, and only `anywhere` lowers a flex row item's min-content width. Initial value is `break-word`, not CSS `normal` (Tessera always split); `text_flow` |
| `word-break` | applied | `break-all` makes every code point a break unit (`text_wrap_segments.cpp`); `keep-all` computes as `normal`; `break-word` is `overflow-wrap: anywhere`; `text_flow` |
| `hyphens` | parsed only | `none`, `manual` or `auto` is validated; no hyphenation dictionary, so `auto` breaks as `manual`; becomes **applied** with hyphenation data; `text_flow` |
| `text-decoration-line` | applied | `text_measure.cpp` `text_style_from` -> `paint_text_rules.cpp` draws underline/overline/line-through rects after the glyph runs; `text_decoration` |
| `text-decoration-style` | applied | Only `solid` is accepted (other values are rejected with a diagnostic, never approximated); the rules are solid rects; `text_decoration` |
| `text-decoration-color` | applied | `paint_text_rules.cpp` `resolve_text_rules` (`currentColor` follows the text colour); `text_decoration` |
| `text-decoration-thickness` | applied | `text_measure.cpp` -> `paint_text_rules.cpp` (`auto`/`from-font` derive 1/16 em, min 1 px); `text_decoration` |
| `text-underline-offset` | applied | `auto` or a signed length: paint moves the underline rule (glyphs and line boxes unchanged), `auto` keeps the font-derived position (`text_decoration.cpp`, `text_measure.cpp`, `paint_text_rules.cpp`); `text_decoration` |
| `vertical-align` | applied | `text_measure.cpp` `baseline_shift` (`baseline`, `sub`, `super`, length) -> paint-time baseline shift of the run and its rules in `paint_text.cpp` / `paint_text_spans.cpp`; on a `display: table-cell` box `middle`/`bottom` place the cell's content in the row height (`layout_style.cpp`); `text_decoration`, `table_layout` |
| `list-style-type` | applied | `none`, `disc`, `circle`, `square`, `decimal`, `lower-alpha`/`lower-latin`, `upper-alpha`/`upper-latin`, `lower-roman`, `upper-roman`; other counter styles are rejected with a diagnostic. Inherited, initial `none` (the user-agent sheet gives `ul`/`ol` their type; `display: list-item` generates a marker but leaves the type at its initial `none`). Paint only: `paint_list_marker.cpp` draws the shape or counter text outside the item's border box. The `list-style` shorthand (`<type> || <position>`, `none`; `url()` sets `list-style-image`) expands in `property_list_style.cpp`; `list_style` |
| `content` | applied | `normal`, `none`, quoted strings and `counter()`/`counters()` on `::marker`; the resolver substitutes the scene's counters and paint draws the text instead of the type's glyph/shape ([`counters.md`](../design/counters.md)). On an ordinary element the value is computed and painted nothing (`::before`/`::after` boxes are deferred); `attr()`, `url()` and quote keywords are rejected. `counters` |
| `counter-reset` | applied | `none` or `<name> [<integer>]` pairs; creates a counter in the element's scope, visible to descendants and following siblings. Resolved once per style generation by `SceneStyleTree::build_counter_cache`, never per paint frame; a change reflows the `inside` marker box. `counters` |
| `counter-increment` | applied | Adds to the nearest in-scope counter (default 1), creating one when absent; same generation-time resolver and layout domain as `counter-reset`. `counters` |
| `counter-set` | applied | Sets the nearest in-scope counter (creating one when absent) at generation time; same resolver and domain as `counter-reset`. `counters` |
| `list-style-image` | applied | `none` or one `url()` naming an asset, drawn as a 1 em square marker outside the item or in the inside first-line box; falls back to the type when `PaintContext::marker_image_available` reports the asset unavailable. `image-set()` and gradients are rejected. Inherited, initial `none`; a layout property ([`list-style-image.md`](../design/list-style-image.md)). `list_style_image` |
| `list-style-position` | applied | `outside` (paint only) and `inside`: the item's first descendant Text reserves the marker's box at the start of its first line (`TextStyle::first_line_indent`, `list_marker_inside.cpp`) and draws the marker into it, so a change dirties layout ([`list-style-inside.md`](../design/list-style-inside.md)). `list_style` |
| `font-family` | applied | `WeightedShaper` picks the family among the loaded faces (then the weight inside it), for measuring, painting and every text cache; `monospace` matches a fixed-pitch family, and an inline span keeps the paragraph's family ([`text-font-family.md`](../design/text-font-family.md)). Inherited; a layout property. `font_family` |

## 5. Interaction and visibility

| Property | Status | Consumer / evidence |
|---|---|---|
| `pointer-events` | applied | `interaction_style.cpp` → `Node::set_pointer_events`, read by `hit_test_deep`; `interaction_style` |
| `user-select` | applied | `interaction_style.cpp` → `Node::set_user_select`, read by `text_selection_allowed`; `interaction_style` |
| `visibility` | applied | `interaction_style.cpp` → `Node::set_style_hidden`; `Node::rendered()` then gates `paint_pass.cpp`, `hit_test`/`hit_test_deep`, `a11y_tree.cpp` and the focus walks. The layout box is kept, so unlike `display: none` the parent does not reflow. A `visibility` transition keeps the node rendered until it finishes; `property_effects`, `visibility_transition` |
| `cursor` | applied | `cursor_value.cpp` is the shared keyword grammar; `interaction_style.cpp` → `Node::set_cursor` (inherited); the app maps the hovered node's kind with `app/window_cursor.cpp` `to_hal_cursor` and requests `hal::Window::set_cursor`, resolved by `src/platform/windows/window_cursor_win.*` (`WM_SETCURSOR`, stock cursors) and `src/platform/linux/window_cursor_x11.*` (`XCreateFontCursor`/`XDefineCursor`), reported as `WindowMetrics::cursor`. `url()` lists are `UnsupportedValue` and fall back to `auto`. Contract in [`window-chrome-v1.md`](window-chrome-v1.md) section 8.5; `window_cursor`, `window_cursor_fake`, `window_win32`, `window_x11` |
| `scrollbar-width` | applied | `auto` (8 px thumb, 24 px hit target), `thin` (4 px, 16 px) or `none` (no thumb, no hit target); the overlay scrollbar's thumb and its `scrollbar-gutter: stable` reservation both follow it, and it is a layout input (in the layout signature), so changing it reflows; `scrollbar.cpp` `scrollbar_thumb_width`, `scroll_style_sync.cpp` `scrollbar_look_value`, `layout_style.cpp` `scrollbar_gutter_width`; `scrollbar_look`, `ui_misc_style` |
| `scrollbar-color` | applied | `auto` or two colours (thumb, then track), inherited; the two-colour value paints the thumb and, when the track has alpha, a lane behind it; `scroll_style_sync.cpp` `scrollbar_look_value`, `paint_scrollbar.cpp` `thumb_color`; `scrollbar_look` |
| `will-change` | parsed only | `auto` or a comma-separated property list; layer promotion is decided by the engine's own policy (`layer_promotion.cpp`), which a hint must not override, so the hint is accepted and ignored; `ui_misc_style` |
| `resize` | parsed only | `none`, `both`, `horizontal`, `vertical`, `block` or `inline`; no node has a user resize handle; `ui_misc_style` |
| `appearance` | parsed only | `auto`, `none` or a CSS compat keyword; Tessera widgets are drawn by the engine, so every value looks the same (no OS-native control to switch off); `ui_misc_style` |
| `touch-action` | applied | `interaction_style.cpp` parses the computed keyword combination into a direction mask → `Node::set_touch_action`; the input pump (`input_pump.cpp` `effective_touch_action`) intersects the hit node and every ancestor when a Drag/Swipe starts, refusing a scroll pan the chain does not permit, and drops Pinch/Rotate delivery unless the chain includes `pinch-zoom`. `manipulation` is pan-x pan-y (no pinch). Not inherited; the chain walk is the effective value; `touch_action` |

## 6. Scrolling

| Property | Status | Consumer / evidence |
|---|---|---|
| `scroll-behavior` | applied | `scroll_controller` smooth-scroll target; `scroll_properties` |
| `overscroll-behavior` | applied | `scroll_controller` `allow_chain`; `scroll_properties` |
| `overscroll-effect` | applied | `scroll_controller` effect request; `scroll_properties` |
| `overflow-anchor` | applied | layout apply restores the anchor child's visual position when content above the scrollport changes size; `scroll_anchor_tests` |

## 7. Responsive and writing mode

| Property | Status | Consumer / evidence |
|---|---|---|
| `container-type` | applied | `scene_style.cpp` `AncestorContainers::push` decides which ancestors are query containers; the `container` shorthand (`<name> [/ <type>]`, `property_container.cpp`) expands to this and `container-name`, an omitted type resetting to `normal`; `property_effects`, `container_shorthand` |
| `container-name` | applied | `scene_style.cpp` matches a named `@container` prelude; also written by the `container` shorthand; `property_effects`, `container_shorthand` |
| `content-visibility` | applied | `dormancy.cpp` parks the children of a `hidden` node, and of an `auto` node outside its scrollport (ADR-087) |
| `contain-intrinsic-size` | applied | `dormancy.cpp` `shape_style` gives a parked node that was never measured its last length as a border-box `height` |
| `writing-mode` | parsed only | V1 is horizontal-only: layout has no writing-mode input, the text seam lays out left-to-right lines, and [`text.md`](../design/text.md) section 12 records vertical layout as out of scope. The property is inherited and `@supports`-visible so a stylesheet written for both modes parses. Becomes **applied** when vertical writing mode lands. |

## 8. Animation and transition

The registry accepts these names so the cascade stores them and `@supports` answers true (issue
#250); their grammars and expansion live in `src/ui/animation/`, not in the registry.

`FramePipeline::sync_style` runs `StyleBridge` on every style stage, which is what makes these
names real (issue #271): the transition diff starts `start_style_transitions` for the properties the
computed style changed, and the animation half calls `sync_style_animations`. Both are evidenced by
`transition_wiring` end to end. A node entering the rendered tree starts its transitions from its
`@starting-style` starting style when the sheet has one (issue #1313, `starting_style`). The animation half needs the compiled sheet's `@keyframes` table:
`AppHost` installs it with `FramePipeline::set_style_keyframes` (`src/app/host.cpp`, at construction
and after every cascade rebuild, because the pipeline borrows the vector), so both halves run in the
app; a pipeline built without that call runs the transition half only, which is what the
`transition_wiring` animation case constructs on purpose. `docs/design/animation-runtime/`
section 9 records the rules: which change starts a transition, what an interrupted transition does,
and the baseline/retention trade-offs.

| Property | Status | Consumer / evidence |
|---|---|---|
| `animation-name` | applied | `parse_style_animations` reads it and `sync_style_animations` starts the runtime animations; `FramePipeline::sync_style` drives that per node through `StyleBridge` (`style_bridge.cpp`) on every style stage; `animation_sync`, `transition_wiring` |
| `animation-duration` | applied | `parse_style_animations` → `parse_animation_longhands`; `FramePipeline::sync_style` → `StyleBridge`; `animation_sync`, `transition_wiring` |
| `animation-timing-function` | applied | `parse_style_animations` → `parse_animation_longhands` reads the comma list through `parse_easing` (linear, `ease*` presets, `step-start`/`step-end`, `cubic-bezier()`, every `steps()` jump position and `linear()`); `animation_sync`, `transition_wiring`, `easing` |
| `animation-composition` | applied | `parse_animation_longhands` reads the list (cycled over the names); the runtime composes an `add` or `accumulate` sample onto the property's underlying value (animation-runtime/ section 17); `animation_composition` |
| `animation-delay` | applied | `parse_style_animations` → `parse_animation_longhands`; `animation_sync`, `transition_wiring` |
| `animation-iteration-count` | applied | `parse_style_animations` → `parse_animation_longhands`; `animation_sync`, `transition_wiring` |
| `animation-direction` | applied | `parse_style_animations` → `parse_animation_longhands`; `animation_sync`, `transition_wiring` |
| `animation-fill-mode` | applied | `parse_style_animations` → `parse_animation_longhands`; `animation_sync`, `transition_wiring` |
| `animation-play-state` | applied | `parse_style_animations` → `parse_animation_longhands`; `ensure_style_animations` pauses/resumes the matching entries (reached through `StyleBridge`); `animation_sync`, `transition_wiring` |
| `animation-range` | applied (subset) | `parse_animation_range`: `normal` or `<start> <end>?`, each `normal`, `<percentage>`, `<px>` or a phase (`cover`, `contain`, `entry`, `exit`, `entry-crossing`, `exit-crossing`) with an optional offset; other units, `calc()` and the `-start`/`-end` longhands are not accepted; `animation_range` |
| `animation-timeline` | applied (subset) | `parse_animation_longhands` accepts `none`, `scroll()`, `scroll(x)`, `scroll(y)` against the frame pipeline's root scroller and `view()`, `view(x)`, `view(y)`, `view(block)`, `view(inline)` (cover range, per-subject) against the nearest scrollport (animation-runtime/ section 18); named timelines, `timeline-scope` and `scroll(block|inline)` reject the whole list; it applies on top of the `animation` shorthand, in either declaration order; `animation_longhand`, `scroll_css`, `view_timeline`, `view_css` |
| `animation` | applied | `parse_style_animations` falls back to the shorthand when `animation-name` is absent (the shorthand never carries a timeline); `animation_shorthand`, `transition_wiring` |
| `transition-property` | applied | `parse_style_transitions` reads it (falling back to the shorthand) and `FramePipeline::sync_style` calls `start_style_transitions` per node when the computed value changes; `transition_wiring` |
| `transition-duration` | applied | `parse_style_transitions` → `parse_transition_longhands`; the diff starts an entry only for a non-zero duration; `transition_wiring` |
| `transition-timing-function` | applied | `parse_style_transitions` → `parse_transition_longhands` reads the comma list through `parse_easing` (same grammar as `animation-timing-function`); `transition_wiring`, `easing` |
| `transition-behavior` | applied | `parse_style_transitions` applies the list (cycled over the transitions; also accepted as a word of the `transition` shorthand); a keyword-to-keyword change transitions only with `allow-discrete`; `transition_behavior` |
| `transition-delay` | applied | `parse_style_transitions` → `parse_transition_longhands`; `transition_wiring` |
| `interpolate-size` | applied | `numeric-only` (initial, inherited) or `allow-keywords`; with `allow-keywords`, `start_style_transitions` resolves an intrinsic sizing keyword endpoint of `width`/`height` against the node's used box from the last committed layout (content box, or border box under `box-sizing: border-box`) instead of treating the change as discrete. `calc-size()` is accepted only in its identity form `calc-size(<intrinsic-keyword>, size)`. `transition_interpolate_size`, `interpolate_size_golden` |
| `transition` | applied | `parse_style_transitions` falls back to `parse_transition_list` when `transition-property` is absent; `transition_wiring` |
| `layout-animation` | applied (subset) | `none \| position \| size \| all`, not inherited, initial `none` (element-transitions-v1.md section 3.7). `position` and `all` start a paint-only FLIP slide when the node's layout origin moves (`LayoutMotion::observe`, called by `FramePipeline::observe_layout_motion` after the frame's final layout round); `size` and the size half of `all` tween the used width and height with a bounded relayout each tick (`LayoutMotion::shape_style`, `layoutAnimationMaxNodes`); `layout_animation_position`, `layout_animation_size`, `layout_animation_signal`, `layout_animation_golden`, `app_window_layout_motion` |
| `view-transition-name` | applied | validated in `ui_misc_values.cpp`; read by shared-element capture (`shared_element_capture.cpp`) and lowered from the `viewTransitionName` attribute / `SharedElement`; `shared_element`, `lowering_shared_element` |
| `view-transition-fit` | applied | validated in `ui_misc_values.cpp`; read by shared-element capture and sampled by `shared_element_fit_rect`; `shared_element` |
| `view-transition-clip` | applied | validated in `ui_misc_values.cpp`; read by shared-element capture and resolved to a common-ancestor rectangle in `pair_shared_elements`; `shared_element` |

## 9. Animatable

Which properties a transition or a keyframe animation interpolates, read from the code and not from
CSS. The sampler (`interpolate_value` in `src/ui/animation/keyframes.cpp`) is value-driven: it
tries the property-specific interpolators (`box-shadow`, `text-shadow`, `transform`, `clip-path`,
`background-image`), then a colour parse, then a number with an identical unit, and otherwise returns
the nearer endpoint (a flip at 50% of the eased progress). Any registered property can therefore be
sampled; this table says what the result is.

| Value | Meaning |
|---|---|
| **interpolated** | A continuous value between the endpoints. The Kind column names the grammar the sampler handles, and the Test column names an existing unit test for it. |
| **discrete** | CSS defines the property as discrete, and Tessera flips the value at 50%, as CSS does. |
| **no** | Tessera does not interpolate it. Either CSS does not animate it (the `animation-*` and `transition-*` properties), or CSS interpolates it and Tessera flips it at 50% or re-baselines instead, which is a gap: each such row is a follow-up slice (issue #1317). |

`property_status_tests` checks that every registered property has exactly one row, that each
`interpolated` row names an existing unit test from the animation suites and a known Kind, and that
the Kind really interpolates in `sample_keyframes` (a mid-point differs from both endpoints) while a
`discrete` row's keyword flips at 50%.

| Property | Animatable | Kind | Rule | Test |
|---|---|---|---|---|
| `display` | no | - | discrete: with `transition-behavior: allow-discrete` a change to `none` keeps the node rendered and laid out until the run ends; a change from `none` shows at once (animation-runtime/ section 17); `visibility_transition`, `layout_animation_size` | - |
| `position` | discrete | - | CSS discrete: keyword flips at 50% | - |
| `box-sizing` | discrete | - | CSS discrete: keyword flips at 50% | - |
| `width` | interpolated | `length` | CSS `<length-percentage>`: same-unit values interpolate linearly; mixed units (`px` to `%`) or `auto`/`calc()` flip at 50% (CSS interpolates through `calc()`) | `animation_tests` |
| `height` | interpolated | `length` | CSS `<length-percentage>`: same-unit values interpolate linearly; mixed units (`px` to `%`) or `auto`/`calc()` flip at 50% (CSS interpolates through `calc()`) | `animation_tests` |
| `min-width` | interpolated | `length` | CSS `<length-percentage>`: same-unit values interpolate linearly; mixed units (`px` to `%`) or `auto`/`calc()` flip at 50% (CSS interpolates through `calc()`) | `animation_tests` |
| `min-height` | interpolated | `length` | CSS `<length-percentage>`: same-unit values interpolate linearly; mixed units (`px` to `%`) or `auto`/`calc()` flip at 50% (CSS interpolates through `calc()`) | `animation_tests` |
| `max-width` | interpolated | `length` | CSS `<length-percentage>`: same-unit values interpolate linearly; mixed units (`px` to `%`) or `auto`/`calc()` flip at 50% (CSS interpolates through `calc()`) | `animation_tests` |
| `max-height` | interpolated | `length` | CSS `<length-percentage>`: same-unit values interpolate linearly; mixed units (`px` to `%`) or `auto`/`calc()` flip at 50% (CSS interpolates through `calc()`) | `animation_tests` |
| `aspect-ratio` | no | - | CSS interpolates `<ratio>` (geometric); the `16 / 9` form is not a number-with-unit, so it flips at 50%. A single number would interpolate | - |
| `top` | interpolated | `length` | CSS `<length-percentage>`: same-unit values interpolate linearly; mixed units (`px` to `%`) or `auto`/`calc()` flip at 50% (CSS interpolates through `calc()`) | `animation_tests` |
| `right` | interpolated | `length` | CSS `<length-percentage>`: same-unit values interpolate linearly; mixed units (`px` to `%`) or `auto`/`calc()` flip at 50% (CSS interpolates through `calc()`) | `animation_tests` |
| `bottom` | interpolated | `length` | CSS `<length-percentage>`: same-unit values interpolate linearly; mixed units (`px` to `%`) or `auto`/`calc()` flip at 50% (CSS interpolates through `calc()`) | `animation_tests` |
| `left` | interpolated | `length` | CSS `<length-percentage>`: same-unit values interpolate linearly; mixed units (`px` to `%`) or `auto`/`calc()` flip at 50% (CSS interpolates through `calc()`) | `animation_tests` |
| `anchor-name` | discrete | - | CSS discrete: the ident list flips at 50% | - |
| `position-anchor` | discrete | - | CSS discrete: keyword/ident flips at 50% | - |
| `margin-top` | interpolated | `length` | CSS `<length-percentage>`: same-unit values interpolate linearly; mixed units (`px` to `%`) or `auto`/`calc()` flip at 50% (CSS interpolates through `calc()`) | `animation_tests` |
| `margin-right` | interpolated | `length` | CSS `<length-percentage>`: same-unit values interpolate linearly; mixed units (`px` to `%`) or `auto`/`calc()` flip at 50% (CSS interpolates through `calc()`) | `animation_tests` |
| `margin-bottom` | interpolated | `length` | CSS `<length-percentage>`: same-unit values interpolate linearly; mixed units (`px` to `%`) or `auto`/`calc()` flip at 50% (CSS interpolates through `calc()`) | `animation_tests` |
| `margin-left` | interpolated | `length` | CSS `<length-percentage>`: same-unit values interpolate linearly; mixed units (`px` to `%`) or `auto`/`calc()` flip at 50% (CSS interpolates through `calc()`) | `animation_tests` |
| `padding-top` | interpolated | `length` | CSS `<length-percentage>`: same-unit values interpolate linearly; mixed units (`px` to `%`) or `auto`/`calc()` flip at 50% (CSS interpolates through `calc()`) | `animation_tests` |
| `padding-right` | interpolated | `length` | CSS `<length-percentage>`: same-unit values interpolate linearly; mixed units (`px` to `%`) or `auto`/`calc()` flip at 50% (CSS interpolates through `calc()`) | `animation_tests` |
| `padding-bottom` | interpolated | `length` | CSS `<length-percentage>`: same-unit values interpolate linearly; mixed units (`px` to `%`) or `auto`/`calc()` flip at 50% (CSS interpolates through `calc()`) | `animation_tests` |
| `padding-left` | interpolated | `length` | CSS `<length-percentage>`: same-unit values interpolate linearly; mixed units (`px` to `%`) or `auto`/`calc()` flip at 50% (CSS interpolates through `calc()`) | `animation_tests` |
| `border-top-width` | interpolated | `length` | CSS `<length-percentage>`: same-unit values interpolate linearly; mixed units (`px` to `%`) or `auto`/`calc()` flip at 50% (CSS interpolates through `calc()`) | `animation_tests` |
| `border-right-width` | interpolated | `length` | CSS `<length-percentage>`: same-unit values interpolate linearly; mixed units (`px` to `%`) or `auto`/`calc()` flip at 50% (CSS interpolates through `calc()`) | `animation_tests` |
| `border-bottom-width` | interpolated | `length` | CSS `<length-percentage>`: same-unit values interpolate linearly; mixed units (`px` to `%`) or `auto`/`calc()` flip at 50% (CSS interpolates through `calc()`) | `animation_tests` |
| `border-left-width` | interpolated | `length` | CSS `<length-percentage>`: same-unit values interpolate linearly; mixed units (`px` to `%`) or `auto`/`calc()` flip at 50% (CSS interpolates through `calc()`) | `animation_tests` |
| `border-top-style` | discrete | - | CSS discrete: keyword flips at 50% | - |
| `border-right-style` | discrete | - | CSS discrete: keyword flips at 50% | - |
| `border-bottom-style` | discrete | - | CSS discrete: keyword flips at 50% | - |
| `border-left-style` | discrete | - | CSS discrete: keyword flips at 50% | - |
| `border-top-color` | interpolated | `color` | CSS `<color>`: two legacy colours blend in sRGB and any pair with a modern colour (`oklch()`, `color()`, `color-mix()` and so on) in `oklab`, as CSS Color 4 section 12 and Chromium do, premultiplied by alpha, in keyframes and transitions; a keyword such as `currentcolor` or `var()` that does not parse to a colour flips | `animation_tests` |
| `border-right-color` | interpolated | `color` | CSS `<color>`: two legacy colours blend in sRGB and any pair with a modern colour (`oklch()`, `color()`, `color-mix()` and so on) in `oklab`, as CSS Color 4 section 12 and Chromium do, premultiplied by alpha, in keyframes and transitions; a keyword such as `currentcolor` or `var()` that does not parse to a colour flips | `animation_tests` |
| `border-bottom-color` | interpolated | `color` | CSS `<color>`: two legacy colours blend in sRGB and any pair with a modern colour (`oklch()`, `color()`, `color-mix()` and so on) in `oklab`, as CSS Color 4 section 12 and Chromium do, premultiplied by alpha, in keyframes and transitions; a keyword such as `currentcolor` or `var()` that does not parse to a colour flips | `animation_tests` |
| `border-left-color` | interpolated | `color` | CSS `<color>`: two legacy colours blend in sRGB and any pair with a modern colour (`oklch()`, `color()`, `color-mix()` and so on) in `oklab`, as CSS Color 4 section 12 and Chromium do, premultiplied by alpha, in keyframes and transitions; a keyword such as `currentcolor` or `var()` that does not parse to a colour flips | `animation_tests` |
| `border-top-left-radius` | interpolated | `length` | CSS `<length-percentage>`: same-unit values interpolate linearly; mixed units (`px` to `%`) or `auto`/`calc()` flip at 50% (CSS interpolates through `calc()`); the two-value elliptical form flips | `animation_tests` |
| `border-top-right-radius` | interpolated | `length` | CSS `<length-percentage>`: same-unit values interpolate linearly; mixed units (`px` to `%`) or `auto`/`calc()` flip at 50% (CSS interpolates through `calc()`); the two-value elliptical form flips | `animation_tests` |
| `border-bottom-right-radius` | interpolated | `length` | CSS `<length-percentage>`: same-unit values interpolate linearly; mixed units (`px` to `%`) or `auto`/`calc()` flip at 50% (CSS interpolates through `calc()`); the two-value elliptical form flips | `animation_tests` |
| `border-bottom-left-radius` | interpolated | `length` | CSS `<length-percentage>`: same-unit values interpolate linearly; mixed units (`px` to `%`) or `auto`/`calc()` flip at 50% (CSS interpolates through `calc()`); the two-value elliptical form flips | `animation_tests` |
| `flex-direction` | discrete | - | CSS discrete: keyword flips at 50% | - |
| `flex-wrap` | discrete | - | CSS discrete: keyword flips at 50% | - |
| `flex-grow` | interpolated | `number` | CSS `<number>`: linear | `animation_tests` |
| `flex-shrink` | interpolated | `number` | CSS `<number>`: linear | `animation_tests` |
| `flex-basis` | interpolated | `length` | CSS `<length-percentage>`: same-unit values interpolate linearly; mixed units (`px` to `%`) or `auto`/`calc()` flip at 50% (CSS interpolates through `calc()`) | `animation_tests` |
| `align-items` | discrete | - | CSS discrete: keyword flips at 50% | - |
| `align-self` | discrete | - | CSS discrete: keyword flips at 50% | - |
| `align-content` | discrete | - | CSS discrete: keyword flips at 50% | - |
| `justify-content` | discrete | - | CSS discrete: keyword flips at 50% | - |
| `justify-items` | discrete | - | CSS discrete: keyword flips at 50% | - |
| `justify-self` | discrete | - | CSS discrete: keyword flips at 50% | - |
| `grid-template-columns` | no | - | CSS interpolates matching track lists; Tessera flips the whole list at 50% | - |
| `grid-template-rows` | no | - | CSS interpolates matching track lists; Tessera flips the whole list at 50% | - |
| `grid-column` | discrete | - | CSS discrete: keyword flips at 50% | - |
| `grid-row` | discrete | - | CSS discrete: keyword flips at 50% | - |
| `grid-auto-flow` | discrete | - | CSS discrete: keyword flips at 50% | - |
| `grid-auto-columns` | no | - | CSS interpolates matching track lists; Tessera flips the whole list at 50% | - |
| `grid-auto-rows` | no | - | CSS interpolates matching track lists; Tessera flips the whole list at 50% | - |
| `grid-template-areas` | discrete | - | CSS discrete: keyword flips at 50% | - |
| `border-collapse` | discrete | - | CSS discrete: keyword flips at 50% | - |
| `border-spacing` | no | - | CSS interpolates the one or two lengths; a two-value `2px 3px` fails the numeric parse and flips | - |
| `caption-side` | discrete | - | CSS discrete: keyword flips at 50% | - |
| `table-layout` | discrete | - | CSS discrete: keyword flips at 50% | - |
| `row-gap` | interpolated | `length` | CSS `<length-percentage>`: same-unit values interpolate linearly; mixed units (`px` to `%`) or `auto`/`calc()` flip at 50% (CSS interpolates through `calc()`) | `animation_tests` |
| `column-gap` | interpolated | `length` | CSS `<length-percentage>`: same-unit values interpolate linearly; mixed units (`px` to `%`) or `auto`/`calc()` flip at 50% (CSS interpolates through `calc()`) | `animation_tests` |
| `order` | no | - | CSS interpolates `<integer>` and rounds; same gap as `z-index` | - |
| `field-sizing` | discrete | - | CSS discrete: keyword flips at 50% | - |
| `overflow-x` | discrete | - | CSS discrete: keyword flips at 50% | - |
| `overflow-y` | discrete | - | CSS discrete: keyword flips at 50% | - |
| `scrollbar-gutter` | discrete | - | CSS discrete: keyword flips at 50% | - |
| `direction` | discrete | - | CSS discrete: keyword flips at 50% | - |
| `margin-inline-start` | interpolated | `length` | CSS `<length-percentage>`: same-unit values interpolate linearly; mixed units (`px` to `%`) or `auto`/`calc()` flip at 50% (CSS interpolates through `calc()`) | `animation_tests` |
| `margin-inline-end` | interpolated | `length` | CSS `<length-percentage>`: same-unit values interpolate linearly; mixed units (`px` to `%`) or `auto`/`calc()` flip at 50% (CSS interpolates through `calc()`) | `animation_tests` |
| `padding-inline-start` | interpolated | `length` | CSS `<length-percentage>`: same-unit values interpolate linearly; mixed units (`px` to `%`) or `auto`/`calc()` flip at 50% (CSS interpolates through `calc()`) | `animation_tests` |
| `padding-inline-end` | interpolated | `length` | CSS `<length-percentage>`: same-unit values interpolate linearly; mixed units (`px` to `%`) or `auto`/`calc()` flip at 50% (CSS interpolates through `calc()`) | `animation_tests` |
| `inset-inline-start` | interpolated | `length` | CSS `<length-percentage>`: same-unit values interpolate linearly; mixed units (`px` to `%`) or `auto`/`calc()` flip at 50% (CSS interpolates through `calc()`) | `animation_tests` |
| `inset-inline-end` | interpolated | `length` | CSS `<length-percentage>`: same-unit values interpolate linearly; mixed units (`px` to `%`) or `auto`/`calc()` flip at 50% (CSS interpolates through `calc()`) | `animation_tests` |
| `border-inline-start-width` | interpolated | `length` | CSS `<length-percentage>`: same-unit values interpolate linearly; mixed units (`px` to `%`) or `auto`/`calc()` flip at 50% (CSS interpolates through `calc()`) | `animation_tests` |
| `border-inline-start-style` | discrete | - | CSS discrete: keyword flips at 50% | - |
| `border-inline-start-color` | interpolated | `color` | CSS `<color>`: two legacy colours blend in sRGB and any pair with a modern colour (`oklch()`, `color()`, `color-mix()` and so on) in `oklab`, as CSS Color 4 section 12 and Chromium do, premultiplied by alpha, in keyframes and transitions; a keyword such as `currentcolor` or `var()` that does not parse to a colour flips | `animation_tests` |
| `border-inline-end-width` | interpolated | `length` | CSS `<length-percentage>`: same-unit values interpolate linearly; mixed units (`px` to `%`) or `auto`/`calc()` flip at 50% (CSS interpolates through `calc()`) | `animation_tests` |
| `border-inline-end-style` | discrete | - | CSS discrete: keyword flips at 50% | - |
| `border-inline-end-color` | interpolated | `color` | CSS `<color>`: two legacy colours blend in sRGB and any pair with a modern colour (`oklch()`, `color()`, `color-mix()` and so on) in `oklab`, as CSS Color 4 section 12 and Chromium do, premultiplied by alpha, in keyframes and transitions; a keyword such as `currentcolor` or `var()` that does not parse to a colour flips | `animation_tests` |
| `background-color` | interpolated | `color` | CSS `<color>`: two legacy colours blend in sRGB and any pair with a modern colour (`oklch()`, `color()`, `color-mix()` and so on) in `oklab`, as CSS Color 4 section 12 and Chromium do, premultiplied by alpha, in keyframes and transitions; a keyword such as `currentcolor` or `var()` that does not parse to a colour flips | `animation_tests` |
| `background-image` | interpolated | `gradient` | Tessera extension: two gradients of the same kind and stop count interpolate (`interpolate_gradient`); CSS treats `background-image` as discrete, `none` and `url()` flip | `gradient_interpolation_tests` |
| `background-size` | interpolated | `length-list` | CSS interpolates `<length-percentage>` pairs (and equal keywords); paired comma lists with the same layer and token counts whose tokens share a unit interpolate, anything else flips at 50% | `background_geometry_interpolation_tests` |
| `background-position` | interpolated | `length-list` | CSS interpolates position pairs (and matching keywords); same list/token rule as `background-size` | `background_geometry_interpolation_tests` |
| `background-repeat` | discrete | - | CSS discrete: keyword flips at 50% | - |
| `background-clip` | discrete | - | CSS discrete: keyword flips at 50% | - |
| `-webkit-background-clip` | discrete | - | CSS discrete: keyword flips at 50% | - |
| `fill` | interpolated | `color` | CSS `<color>`: `interpolate_color` in sRGB, non-premultiplied; `none` and `currentColor` flip | `animation_tests` |
| `stroke` | interpolated | `color` | CSS `<color>`: `interpolate_color` in sRGB, non-premultiplied; `none` and `currentColor` flip | `animation_tests` |
| `stroke-width` | interpolated | `length` | CSS `<length-percentage>`: same-unit values interpolate linearly; mixed units flip at 50% | `animation_tests` |
| `stroke-linecap` | discrete | - | CSS discrete: keyword flips at 50% | - |
| `stroke-dasharray` | interpolated | `length-list` | SVG 2 section 13.5.3: both lists repeat to the longer length and each entry blends; `none` to a list is discrete | `svg_animation_tests` |
| `stroke-dashoffset` | interpolated | `length` | A number or px length; the keyframe sampler blends the scalar and the overlay text stays parseable by the paint pass | `svg_animation_tests` |
| `d` | interpolated | `path` | CSS Masking 1 section 6.4: two values morph only when their command kinds and count match; a mismatch is rejected with `TESSERA_SVG_PATH_MORPH` and the `from` value is held, never a 50% flip. Equal-command morphs are typed at prepare and blended point by point | `svg_animation_tests` |
| `mask-image` | discrete | - | CSS discrete: gradients are not interpolated (only `background-image` is, see below); flips at 50% | - |
| `mask-size` | no | - | CSS interpolates `<length-percentage>` pairs; multi-value and multi-layer lists flip | - |
| `mask-position` | no | - | CSS interpolates position pairs; multi-value and multi-layer lists flip | - |
| `mask-repeat` | discrete | - | CSS discrete: keyword flips at 50% | - |
| `mask-mode` | discrete | - | CSS discrete: keyword flips at 50% | - |
| `mask-origin` | discrete | - | CSS discrete: keyword flips at 50% | - |
| `mask-clip` | discrete | - | CSS discrete: keyword flips at 50% | - |
| `mask-composite` | discrete | - | CSS discrete: keyword flips at 50% | - |
| `filter` | no | - | CSS interpolates matching `<filter-function-list>`; no filter parser is wired into the sampler, so the list flips at 50% | - |
| `color` | interpolated | `color` | CSS `<color>`: two legacy colours blend in sRGB and any pair with a modern colour (`oklch()`, `color()`, `color-mix()` and so on) in `oklab`, as CSS Color 4 section 12 and Chromium do, premultiplied by alpha, in keyframes and transitions; a keyword such as `currentcolor` or `var()` that does not parse to a colour flips | `animation_tests` |
| `color-scheme` | discrete | - | CSS discrete: keyword flips at 50% | - |
| `opacity` | interpolated | `number` | CSS `<number>`: linear; the value is clamped by the consumer | `animation_tests` |
| `mix-blend-mode` | discrete | - | CSS discrete: keyword flips at 50% | - |
| `box-shadow` | interpolated | `shadow` | CSS `<shadow-list>`: per-component, lists padded with transparent zero shadows, `inset` must match (`interpolate_box_shadow`) | `box_shadow_interpolation_tests` |
| `text-shadow` | interpolated | `shadow` | CSS `<shadow-list>` (`interpolate_text_shadow`) | `text_shadow_interpolation_tests` |
| `z-index` | interpolated | `integer` | CSS `<integer>`: linear, rounded to the nearest integer, halves towards +infinity; `auto` flips at 50% | `animation_overlay_tests` |
| `clip-path` | interpolated | `clip-path` | CSS basic shapes of the same kind (`interpolate_clip_path`); a different shape flips | `clip_path_interpolation_tests` |
| `transform` | interpolated | `transform` | CSS transform lists: matching function lists interpolate per function, others through matrix decomposition (`interpolate_transform`) | `transform_interpolation_tests` |
| `transform-origin` | no | - | CSS interpolates the position pair; `50% 50%` fails the numeric parse and flips | - |
| `translate` | interpolated | `translate` | CSS pair, component by component, `none` is `0px 0px`; a px/% pair with both sides non-zero flips | `transform_interpolation_tests` |
| `rotate` | interpolated | `rotate` | CSS `<angle>`: linear, `none` is `0deg` | `transform_interpolation_tests` |
| `scale` | interpolated | `scale` | CSS pair, component by component, `none` is `1 1` | `transform_interpolation_tests` |
| `scroll-margin-top` | no | - | CSS interpolates the length; a snap position is computed from the value at rest, so an interpolated value only changes where the next settle lands | - |
| `scroll-margin-right` | no | - | CSS interpolates the length; a snap position is computed from the value at rest, so an interpolated value only changes where the next settle lands | - |
| `scroll-margin-bottom` | no | - | CSS interpolates the length; a snap position is computed from the value at rest, so an interpolated value only changes where the next settle lands | - |
| `scroll-margin-left` | no | - | CSS interpolates the length; a snap position is computed from the value at rest, so an interpolated value only changes where the next settle lands | - |
| `scroll-padding-top` | no | - | CSS interpolates the length; a snap position is computed from the value at rest, so an interpolated value only changes where the next settle lands | - |
| `scroll-padding-right` | no | - | CSS interpolates the length; a snap position is computed from the value at rest, so an interpolated value only changes where the next settle lands | - |
| `scroll-padding-bottom` | no | - | CSS interpolates the length; a snap position is computed from the value at rest, so an interpolated value only changes where the next settle lands | - |
| `scroll-padding-left` | no | - | CSS interpolates the length; a snap position is computed from the value at rest, so an interpolated value only changes where the next settle lands | - |
| `scroll-snap-type` | discrete | - | CSS discrete: keyword flips at 50% | - |
| `scroll-snap-align` | discrete | - | CSS discrete: keyword flips at 50% | - |
| `scroll-snap-stop` | discrete | - | CSS discrete: keyword flips at 50% | - |
| `backdrop-filter` | no | - | CSS interpolates matching filter lists; flips at 50% (see `filter`) | - |
| `-webkit-backdrop-filter` | no | - | Alias of `backdrop-filter`; flips at 50% | - |
| `-webkit-mask-image` | discrete | - | CSS discrete: keyword flips at 50% | - |
| `-webkit-mask-size` | no | - | Alias of `mask-size`; CSS interpolates `<length-percentage>` pairs; multi-value and multi-layer lists flip | - |
| `-webkit-mask-position` | no | - | Alias of `mask-position`; CSS interpolates position pairs; multi-value and multi-layer lists flip | - |
| `-webkit-mask-repeat` | discrete | - | CSS discrete: keyword flips at 50% | - |
| `-webkit-mask-mode` | discrete | - | CSS discrete: keyword flips at 50% | - |
| `-webkit-mask-origin` | discrete | - | CSS discrete: keyword flips at 50% | - |
| `-webkit-mask-clip` | discrete | - | CSS discrete: keyword flips at 50% | - |
| `-webkit-mask-composite` | discrete | - | CSS discrete: keyword flips at 50% | - |
| `window-backdrop` | discrete | - | Tessera property, not in CSS: keyword flips at 50% | - |
| `font-size` | interpolated | `length` | CSS `<length-percentage>`: same-unit values interpolate linearly; mixed units (`px` to `%`) or `auto`/`calc()` flip at 50% (CSS interpolates through `calc()`) | `animation_tests` |
| `font-weight` | interpolated | `number` | CSS `<number>`: linear; keywords (`bold`) flip | `animation_tests` |
| `font-style` | discrete | - | CSS discrete: keyword flips at 50% | - |
| `line-height` | interpolated | `length` | CSS `<length-percentage>`: same-unit values interpolate linearly; mixed units (`px` to `%`) or `auto`/`calc()` flip at 50% (CSS interpolates through `calc()`); a unitless number interpolates as a number, `normal` flips | `animation_tests` |
| `letter-spacing` | interpolated | `length` | CSS `<length-percentage>`: same-unit values interpolate linearly; mixed units (`px` to `%`) or `auto`/`calc()` flip at 50% (CSS interpolates through `calc()`) | `animation_tests` |
| `word-spacing` | interpolated | `length` | CSS `<length-percentage>`: same-unit values interpolate linearly; mixed units (`px` to `%`) or `auto`/`calc()` flip at 50% (CSS interpolates through `calc()`) | `animation_tests` |
| `font-feature-settings` | discrete | - | CSS discrete: keyword flips at 50% | - |
| `font-kerning` | discrete | - | CSS discrete: keyword flips at 50% | - |
| `font-optical-sizing` | discrete | - | CSS discrete: keyword flips at 50% | - |
| `font-size-adjust` | no | - | CSS interpolates the number; the `none`/`from-font` keywords flip, and nothing reads the property yet | - |
| `font-stretch` | no | - | CSS interpolates the percentage; `normal` and the width keywords flip, and nothing reads the property yet | - |
| `font-synthesis` | discrete | - | CSS discrete: keyword flips at 50% | - |
| `font-variation-settings` | no | - | CSS interpolates per axis; the multi-token value fails the numeric parse and flips | - |
| `font-variant-ligatures` | discrete | - | CSS discrete: keyword flips at 50% | - |
| `font-variant-numeric` | discrete | - | CSS discrete: keyword flips at 50% | - |
| `font-variant-caps` | discrete | - | CSS discrete: keyword flips at 50% | - |
| `font-variant-east-asian` | discrete | - | CSS discrete: keyword flips at 50% | - |
| `font-variant-position` | discrete | - | CSS discrete: keyword flips at 50% | - |
| `font-variant-alternates` | discrete | - | CSS discrete: keyword flips at 50% | - |
| `text-align` | discrete | - | CSS discrete: keyword flips at 50% | - |
| `text-align-last` | discrete | - | CSS discrete: keyword flips at 50% | - |
| `text-transform` | discrete | - | CSS discrete: keyword flips at 50% | - |
| `white-space` | discrete | - | CSS discrete: keyword flips at 50% | - |
| `white-space-collapse` | discrete | - | CSS discrete: keyword flips at 50% | - |
| `text-overflow` | discrete | - | CSS discrete: keyword flips at 50% | - |
| `text-indent` | interpolated | `length` | CSS `<length-percentage>`: same-unit lengths interpolate; the indent re-wraps each frame | `animation_tests` |
| `text-wrap` | discrete | - | CSS discrete: keyword flips at 50% | - |
| `line-clamp` | discrete | - | CSS interpolates the integer; here it flips at 50% | - |
| `overflow-wrap` | discrete | - | CSS discrete: keyword flips at 50% | - |
| `word-break` | discrete | - | CSS discrete: keyword flips at 50% | - |
| `hyphens` | discrete | - | CSS discrete: keyword flips at 50% | - |
| `text-decoration-line` | discrete | - | CSS discrete: keyword flips at 50% | - |
| `text-decoration-style` | discrete | - | CSS discrete: keyword flips at 50% | - |
| `text-decoration-color` | interpolated | `color` | CSS `<color>`: two legacy colours blend in sRGB and any pair with a modern colour (`oklch()`, `color()`, `color-mix()` and so on) in `oklab`, as CSS Color 4 section 12 and Chromium do, premultiplied by alpha, in keyframes and transitions; a keyword such as `currentcolor` or `var()` that does not parse to a colour flips | `animation_tests` |
| `text-decoration-thickness` | interpolated | `length` | CSS `<length-percentage>`: same-unit values interpolate linearly; mixed units (`px` to `%`) or `auto`/`calc()` flip at 50% (CSS interpolates through `calc()`) | `animation_tests` |
| `text-underline-offset` | interpolated | `length` | CSS `<length-percentage>`: same-unit lengths interpolate; `auto` is discrete | `animation_tests` |
| `vertical-align` | no | - | CSS interpolates the length form; the keywords flip, and the value is only consumed as a keyword | - |
| `list-style-type` | discrete | - | CSS discrete: keyword flips at 50% | - |
| `list-style-position` | discrete | - | CSS discrete: keyword flips at 50% | - |
| `list-style-image` | discrete | - | CSS interpolates images by cross-fade; the engine flips at 50% | - |
| `content` | no | - | CSS `content` is not animatable; generated text is resolved once per style generation | - |
| `counter-reset` | no | - | Not animatable; counters resolve once per style generation | - |
| `counter-increment` | no | - | Not animatable; counters resolve once per style generation | - |
| `counter-set` | no | - | Not animatable; counters resolve once per style generation | - |
| `font-family` | discrete | - | CSS discrete: keyword flips at 50% | - |
| `pointer-events` | discrete | - | CSS discrete: keyword flips at 50% | - |
| `user-select` | discrete | - | CSS discrete: keyword flips at 50% | - |
| `visibility` | discrete | - | Keywords flip at 50%, except that a sample with `visible` at one end stays `visible` for the whole run, as CSS does. A transition keeps the node rendered until an exit finishes; `@keyframes` values do not change what is rendered | - |
| `cursor` | discrete | - | CSS discrete: keyword flips at 50% | - |
| `scroll-behavior` | discrete | - | CSS discrete: keyword flips at 50% | - |
| `overscroll-behavior` | discrete | - | CSS discrete: keyword flips at 50% | - |
| `overscroll-effect` | discrete | - | CSS discrete: keyword flips at 50% | - |
| `overflow-anchor` | discrete | - | CSS discrete: keyword flips at 50% | - |
| `container-type` | discrete | - | CSS discrete: keyword flips at 50% | - |
| `container-name` | discrete | - | CSS discrete: keyword flips at 50% | - |
| `content-visibility` | discrete | - | CSS discrete: keyword flips at 50% | - |
| `contain-intrinsic-size` | interpolated | `length` | CSS `<length-percentage>`: same-unit values interpolate linearly; mixed units (`px` to `%`) or `auto`/`calc()` flip at 50% (CSS interpolates through `calc()`) | `animation_tests` |
| `writing-mode` | discrete | - | CSS discrete: keyword flips at 50% | - |
| `animation-name` | no | - | Not animatable in CSS either: it configures the animation runtime | - |
| `animation-duration` | no | - | Not animatable in CSS either: it configures the animation runtime | - |
| `animation-timing-function` | no | - | Not animatable in CSS either: it configures the animation runtime | - |
| `animation-composition` | no | - | Not animatable in CSS either: it configures the animation runtime | - |
| `animation-delay` | no | - | Not animatable in CSS either: it configures the animation runtime | - |
| `animation-iteration-count` | no | - | Not animatable in CSS either: it configures the animation runtime | - |
| `animation-direction` | no | - | Not animatable in CSS either: it configures the animation runtime | - |
| `animation-fill-mode` | no | - | Not animatable in CSS either: it configures the animation runtime | - |
| `animation-play-state` | no | - | Not animatable in CSS either: it configures the animation runtime | - |
| `animation-range` | no | - | Not animatable in CSS either: it bounds the animation's time source | - |
| `animation-timeline` | no | - | Not animatable in CSS either: it selects the animation's time source | - |
| `animation` | no | - | Not animatable in CSS either: it configures the animation runtime | - |
| `transition-property` | no | - | Not animatable in CSS either: it configures the animation runtime | - |
| `transition-duration` | no | - | Not animatable in CSS either: it configures the animation runtime | - |
| `transition-timing-function` | no | - | Not animatable in CSS either: it configures the animation runtime | - |
| `transition-behavior` | no | - | Not animatable in CSS either: it configures the animation runtime | - |
| `interpolate-size` | discrete | - | CSS discrete: keyword flips at 50%; it configures how sizing endpoints resolve | - |
| `transition-delay` | no | - | Not animatable in CSS either: it configures the animation runtime | - |
| `transition` | no | - | Not animatable in CSS either: it configures the animation runtime | - |
| `view-transition-name` | no | - | Not animatable: it names the shared element before a transition starts | - |
| `view-transition-fit` | no | - | Not animatable: it selects how a snapshot fills its group | - |
| `view-transition-clip` | no | - | Not animatable: it selects the group clip rule | - |
| `outline-width` | interpolated | `length` | CSS `<length>`: same-unit values interpolate linearly; the paint outsets follow the value each frame | `animation_tests` |
| `outline-style` | discrete | - | CSS discrete: keyword flips at 50% | - |
| `outline-color` | interpolated | `color` | CSS `<color>`: `interpolate_color` in sRGB, non-premultiplied; `currentcolor` or `var()` flips | `animation_tests` |
| `outline-offset` | interpolated | `length` | CSS `<length>`: same-unit values interpolate linearly | `animation_tests` |
| `caret-color` | interpolated | `color` | CSS `<color>`: `interpolate_color` in sRGB; `auto` flips | `animation_tests` |
| `accent-color` | interpolated | `color` | CSS `<color>`: `interpolate_color` in sRGB; `auto` flips; the engine signal follows the computed value | `animation_tests` |
| `scrollbar-width` | discrete | - | CSS discrete: keyword flips at 50% | - |
| `scrollbar-color` | no | - | CSS interpolates the colour pair; the two-colour value fails the colour parse and flips | - |
| `will-change` | no | - | Not animatable in CSS either | - |
| `resize` | no | - | Not animatable in CSS either | - |
| `appearance` | discrete | - | CSS discrete: keyword flips at 50% | - |
| `touch-action` | discrete | - | CSS discrete: keyword flips at 50% | - |
| `object-fit` | discrete | - | CSS discrete: keyword flips at 50% | - |
| `object-position` | no | - | CSS interpolates the position pair; the multi-token value fails the numeric parse and flips | - |
| `layout-animation` | no | - | A mode selector, not a value: a change of the keyword takes effect at the next layout, it does not tween | - |

## 10. What the cross-check does not cover

The test proves that the *set* of registered properties and this table agree, and that every
`applied` row names a test. It cannot prove that the named test still observes the effect: that is
what the tests themselves are for, and the ones added for issue #213 (`order`, `visibility`,
`text-overflow`, `container-type`/`container-name`, `font-style`) go through the real path rather
than asserting that a computed value exists.

Not registered at all, by decision (issue #1311): `float` and `clear` (layout has no float layout, so
accepting them would promise a wrap the engine cannot do) and the multi-column family (`columns`,
`column-count`, `column-width`, `column-rule`, `column-span`, which need a fragmentation engine).
`@supports (float: left)` is therefore false, which is the truthful answer.

The `all` shorthand (issue #1311) is not a longhand and has no row: it carries one of the five CSS-wide keywords and expands to that keyword on every registered longhand except `direction`, leaving custom properties alone (`property_all.cpp`; `all_shorthand`).
