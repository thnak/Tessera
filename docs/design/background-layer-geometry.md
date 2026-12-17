# Background layer geometry: size, position, repeat (issue #1883)

Status: **design note, not implemented.** Slice 5 of #1883 was gated on "the layer model already
carries per-layer size/position/repeat"; it does not, so nothing was started. This note lists what
the model needs so the slice can be scheduled as one piece. Today's model:
[background-layers.md](background-layers.md).

## 1. What exists today

- `BackgroundLayer` (`include/tessera/ui/style/background_layers.hpp`) is a kind tag plus a
  `GradientValue`. There is no geometry field at all.
- `background-size`, `background-position`, `background-repeat` (and `-origin`, `-clip`,
  `-attachment`) are **not registered**: they report `UnsupportedProperty`, and the `background`
  shorthand expands to `background-color` and `background-image` only
  (`property_background.cpp`).
- Paint (`paint_gradient.cpp`, `paint_gradient_layers.cpp`) resolves every layer against the
  **whole border box**: the gradient line, radial centre and conic centre come from that one rect,
  so a layer cannot be smaller than the box, offset inside it, or tiled.
- `BackgroundLayerList` is a fixed `std::array` of 8 layers (about 1.6 KB, cached per distinct
  value by `BackgroundLayerCache`), stored as a typed aggregate value (ADR-085).
- The mask side already models the same CSS: `mask_layers.hpp` has `MaskLength`, `MaskSize`
  (`cover`/`contain`/auto/length pairs), `MaskPosition` (edge-offset form), `MaskRepeat`
  (`repeat`/`space`/`round`/`no-repeat` per axis), parsed in `mask_layers.cpp` and tiled in
  `src/ui/paint/paint_mask_tiles.cpp` (CSS Backgrounds 3 sections 3.5 and 3.6, bounded by
  `kMaxMaskTiles`).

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
(stripes, dot grids), so size, position and repeat should land together.

## 3. What the model needs

### 3.1 Value type

Reuse the mask types rather than copy them. Rename-free option: move `MaskLength`, `MaskSize`,
`MaskPosition`, `MaskRepeat` and their parsers to a shared `layer_geometry.{hpp,cpp}` (the mask
header keeps aliases), then give each background layer a `LayerGeometry { size, position, repeat }`.
The grammar is identical for the two properties (CSS Backgrounds 3 sections 3.3 to 3.9; the mask
spec reuses it), so one parser and one tiler serve both and cannot drift.

### 3.2 Storage and the frugal rule

- The list is per distinct value, not per node, so a few extra bytes per layer cost little there,
  but the *typed aggregate* lives in the node's style delta. Add geometry as three aggregate-backed
  longhands (`background-size`, `background-position`, `background-repeat`) holding their own
  comma lists, **not** as fields inside `BackgroundLayer`. A node that sets only `background-image`
  then pays nothing, and the common case (no geometry) keeps today's footprint.
- Pairing: CSS repeats a shorter list cyclically to the length of `background-image`. Resolve that
  at paint time (index modulo list length), which keeps the three lists independent in the cascade,
  so `background-size` can be overridden without restating the images.
- Initial values: `auto`, `0% 0%`, `repeat`. With all three at initial, paint takes today's
  single-rect fast path unchanged (no tiling, no per-layer rect).

### 3.3 Longhands and shorthand

- Register the three longhands in `property_list.def` (sorted, non-inherited) and add them to the
  status table and `stylesheet-v1.properties.txt` (the matrix test enforces both).
- Extend `expand_background_shorthand`: the layer grammar becomes
  `<image> || <position> [/ <size>]? || <repeat-style>` (origin/clip/attachment stay out of V1 and
  are reported). Today's unsupported-component rejection moves to those three keywords only.
- `var()` inside the new longhands is judged at computed-value time like other typed values; inside
  the shorthand it already defers (`deferred_shorthand.cpp`), so no new machinery.

### 3.4 Paint

1. Resolve each layer's tile size from the **background positioning area** (padding box by default
   in CSS; V1 paints in the border box today, so keep the border box and record the deviation in
   the status table, or add `background-origin` as a follow-up).
2. Resolve `MaskLength`-style `auto` against the gradient's intrinsic size: a gradient has none,
   so `auto` is the full area, as in CSS.
3. Gradient geometry (`linear_line_length`, radial and conic centres in `resolve_value`) takes
   the **tile rect** instead of the box rect. This is the only change to existing gradient code.
4. Tile with the existing `paint_mask_tiles` span logic (repeat/space/round/no-repeat per axis),
   clipped to the box's rounded clip. The bound `kMaxMaskTiles` applies; over it, keep the first
   tiles and report once, as masks do.
5. Damage and the paint cache key must include the three new values (a changed size repaints), and
   the animation tables need rows: `background-size` and `background-position` interpolate as
   length lists (`property_dirty.cpp` maps them to paint-only), `background-repeat` is discrete.

## 4. Tests to write with it

- Parser: every size/position/repeat form, the 2-, 3- and 4-value position forms, invalid forms
  dropped whole with one diagnostic, list cycling.
- Shorthand: `<position> / <size>` ordering, mixed order, rejection of origin/clip/attachment.
- Paint (CPU canvas goldens through lavapipe-independent `CpuCanvas`): a 100% x 66px gradient at
  `bottom` in a taller box (the meter), `no-repeat` vs `repeat`, rounded-corner clip, a
  25% x 25% tile grid, one case where the box resizes and the tile does not.
- Footprint: a node with no geometry longhands has an identical style delta size before and after.

## 5. Cost estimate and ordering

One slice for the shared geometry type plus parsers (mask behaviour unchanged, covered by existing
mask tests), one for longhands plus shorthand plus docs, one for paint and tiling. The paint slice is
the only one touching Vulkan-path output, and only through `CpuCanvas`/batched quads already used
by masks, so no new shader work.
