# Background layer geometry: size, position, repeat (issue #1883)

Status: implemented (#1883 slice 5; `include/tessera/ui/style/values/layer_geometry.hpp`,
`src/ui/style/values/layer_geometry.cpp`, `src/ui/style/properties/property_background.cpp`,
`src/ui/paint/paint_background_geometry.cpp`, `src/ui/animation/layer_geometry_interpolation.cpp`).
Paint-pass context: [paint-pass.md](paint-pass.md) section 13; the layer model:
[background-layers.md](background-layers.md).

## 1. Value and storage

- The mask grammar and the background grammar are identical (CSS Backgrounds 3 sections 3.3-3.9;
  the mask spec reuses it), so `LayerLength`, `LayerSize`, `LayerPosition`, `LayerRepeat` and
  `LayerValueList<T>` live in shared `layer_geometry.{hpp,cpp}`. The mask header keeps its
  `MaskLength`/`MaskSize`/... aliases, and mask parsing behaviour is unchanged.
- `background-size`, `background-position` and `background-repeat` are three independent
  comma-separated longhands stored as typed aggregates (`AggregateKind::BackgroundSize`,
  `BackgroundPosition`, `BackgroundRepeat`; ADR-085). A node setting only `background-image`
  therefore stores no geometry entry, and the style-delta footprint is unchanged; a node setting
  the geometry stores only those entries.
- A shorter list repeats cyclically to the layer count through `LayerValueList::at_layer` at paint
  time, so the cascade can override one list without restating the images.
- Initial values are `auto`, `0% 0%` and `repeat`. With every resolved entry initial, paint keeps
  the single full-box gradient fast path (no tiling, no per-layer rect).
- The aggregate kinds were appended after `Scale`; the stylesheet blob engine schema version moved
  from 5 to 6 (`stylesheet_blob.hpp`), and the reader's `kMaxAggregateKind` covers the new kinds.

## 2. Why the mock needs it

`tools/reference/instrument-mock/src/components/meter.css` (`.tmeter-fill`) paints a gradient
fixed to the **column**, not to the fill that grows inside it:

```css
background: linear-gradient(0deg, var(--mat-signal) 0px, var(--mat-signal) var(--hot), ...);
background-size: 100% 66px;
background-position: bottom;
```

Without a layer size the gradient is stretched over the (variable-height) fill and the hot zone
moves. This is the one real use in the mock; `no-repeat`/`repeat` are the other common forms
(stripes, dot grids), so size, position and repeat landed together.

## 3. Longhands and shorthand

- Registered in `property_list.def` (non-inherited, paint-only), with rows in the property status
  table and `stylesheet-v1.properties.txt`; `@supports` uses the strict list parsers; invalid
  declarations drop with one diagnostic (`property_value_validation.cpp`).
- `expand_background_shorthand` accepts the layer grammar
  `<image> || <position> [/ <size>]? || <repeat-style> || <color>` (position/size/repeat in any
  order around the image); `background-origin`, `-clip` and `-attachment` keywords are still
  rejected with a diagnostic, and `background` emits all five longhands with their initial defaults
  when omitted.
- Animation: `background-size` and `background-position` interpolate as length lists
  (`layer_geometry_interpolation.cpp`, shared by the keyframe sampler and the frame-sample blend):
  paired comma lists with the same layer and token shapes interpolate same-unit numeric tokens and
  keep identical keywords; a shape, unit, keyword or `cover`/`contain` mismatch is discrete at
  50%. `background-repeat` is discrete. `property_dirty.cpp` maps all three to `Paint | Render`
  only, so a geometry animation never relayouts.

## 4. Paint

1. The **background positioning area is the border box**: V1 paints backgrounds in the border box
   today, so `background-origin`/`background-clip` (padding box) remain a follow-up and the
   deviation is recorded in the property status table.
2. A gradient has no intrinsic size, so `auto`, `cover` and `contain` all resolve to the full
   area, as in CSS Images 3 section 5.
3. Gradient geometry (`linear_line_length`, radial/conic centres in `resolve_value`) resolves
   against the **tile rect** via `emit_gradient_layer`; a full-box layer has the tile equal to the
   box, so the fast path is byte-identical.
4. Tiling reuses the shared `compute_mask_tiles` span logic (repeat/space/round/no-repeat per
   axis). A layer that needs more than `kMaxMaskTiles` (256) draws the first tiles row-major and
   increments `PaintStats::background_layers_truncated` once. Tiles reaching outside the box push
   the box's square clip; every gradient draw keeps the box's rounded border clip, so a tile is cut
   to both.
5. Resolved lists are read from the compiled aggregate or, for a hand-built style or animation
   overlay (`ComputedStyle::set`), parsed from raw text. Geometry is paint-only: a changed value
   marks the node `Paint | Render` (which misses the per-node paint cache), and the border box
   damage already covers every tile because tiling is clipped to the box. The frame interpolation
   view overlays `background-size`/`-position`/`-repeat` as raw text, which the paint resolver
   parses through the same text fallback.

## 5. Tests

- `tests/unit/background_geometry_tests.cpp`: every size/position/repeat form, 2/3/4-value and
  edge-offset positions, invalid lists, cyclic lists, `@supports`, aggregate parse, shorthand and
  deferred `var()`, footprint.
- `tests/unit/background_geometry_interpolation_tests.cpp`: length-list blending and discrete pairs
  through the keyframe sampler.
- `tests/unit/paint_background_geometry_tests.cpp`: the paint stream (initial fast path, the
  meter's 100% x 66px bottom tile, resizing the box without stretching the tile, repeat forms,
  layer cycling, tile cap and truncated counter, compiled aggregate and interpolation overlay) and
  the deterministic `CpuCanvas` pixels (a 25% x 25% tile grid, rounded-corner clipping, the meter
  ramp at a fixed tile height).
- `tests/unit/animation_pipeline_tests.cpp` and
  `tests/unit/frame_pipeline_interpolation_tests.cpp`: paint-only dirty mapping and capture/blend
  of the three geometry longhands. `stylesheet_blob_tests.cpp` carries a geometry corpus sheet.

## 6. Cost and decisions

The paint slice touches the sink stream only through gradient draws and clips already used by
masks, so there is no new shader work. Conservative readings recorded here: the border box is the
positioning area; percentage/px gradients resolve against the tile rather than the box; length-list
interpolation is token-pairwise with same-unit numeric tokens and identical keywords; `cover` and
`contain` resolve to the tile and cannot interpolate; lists that cannot be paired flip at 50%.
