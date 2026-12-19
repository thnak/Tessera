# Several background layers (issue #614)

Status: implemented (`include/tessera/ui/style/values/background_layers.hpp`,
`src/ui/style/values/background_layers.cpp`, `src/ui/style/properties/property_background.cpp`,
`src/ui/paint/paint_gradient.cpp`). Paint-pass context: [paint-pass.md](paint-pass.md) section 13;
the single-gradient grammar: [`stylesheet-v1.md`](../specs/stylesheet-v1.md) section 11.

## 1. The value

CSS Backgrounds 3 section 2.1 makes `background-image` a comma-separated list of images. V1
implements the list of `linear-gradient()` layers plus `none`:

```css
background-image: linear-gradient(180deg, rgba(239, 68, 68, 0.5), rgba(239, 68, 68, 0.5)),
                  linear-gradient(90deg, #22C55E, #FACC15);
```

- A `url()` layer is **not** in scope: images are not a `background-image` value the engine paints
  yet, so the whole declaration is rejected with one `UnsupportedValue` diagnostic rather than
  silently dropped. A radial/conic layer (#613, #617) is rejected the same way.
- The `background` shorthand puts the colour on the **final layer only**, as in CSS; a colour on any
  other layer is a bad value and rejects the declaration. The colour lands in `background-color`,
  which paints underneath every layer.
- At most `kMaxBackgroundLayers` (8) layers, so the value is fixed-size and parsing stays
  allocation-free.

## 2. The type

`BackgroundLayerList` is a list of `BackgroundLayer`, each with a `BackgroundLayerKind` tag and the
fields that kind uses. The tag is what makes a radial/conic or `url()` layer a new enumerator plus a
new field instead of a rewrite of the parse, the paint order and the interpolation contract.

`layers[0]` is the **topmost** layer and `layers[count - 1]` is painted first, which is the CSS
order: the value reads top to bottom and the paint runs bottom to top.

## 3. Paint order

`paint_linear_gradient` walks the list **backwards** and emits one `PaintSink::fill_linear_gradient`
per gradient layer. Every layer is a full-box fill, so a lower layer is visible only where the
layers above it are translucent. A `none` layer paints nothing but keeps its slot.

The node's effective opacity folds into every layer's stop alphas, not just the first. A
`PaintData::gradient` payload still wins over the stylesheet and is treated as a one-layer list, so
a scene that sets a gradient in code is unchanged.

Both sinks receive one `GradientDraw` per layer, so CPU and GPU agree by construction: the 64-band
emission and the shared encoded-space ramp are the same code on both sides.

## 4. Interpolation

`interpolate_background_layers` blends layer by layer, following CSS Images 4 section 3.1:

- The shorter list is padded at the **bottom** (the end of the list) with `none`, so a layer added
  on top of a shorter list fades in over the layers that already exist instead of shifting them.
- A `none` pairs with the **transparent form** of the other layer: the same stops and angle with
  every alpha at 0. That is what `none` denotes, so a layer fades in or out instead of snapping.
- Two gradients blend their angle along the shorter arc (350deg to 10deg goes through 0, not 180)
  and their stops pairwise. A stop-count mismatch repeats the shorter list's last stop, as CSS does.
- The colour blends premultiplied through `style::interpolate_color`, so a fade through
  `transparent` does not pass through dark grey.

A value outside the grammar returns `nullopt`, so the caller keeps its discrete 50 % switch.

## 4b. Where the parse happens (issue #733 item 2)

`paint_gradient` runs once per painted node per frame, and for a stylesheet value it used to call
`parse_background_layers` on the authored text each time -- a `split_commas` vector plus a `lower`
string per layer, thrown away when the call returned. `BackgroundLayerCache` memoises that parse.

The key is the **value text**. It was style identity first (`ComputedStyle::identity`, the
shared-entries block from issue #711), and that thrashed: a restyle gives every node its own entries
block, so 3,000 guibench rows holding a few distinct gradients needed ~550 entries, the 64-entry bound
evicted on every miss, and a cyclic scan over more nodes than the bound hits 0% (measured with the
`bg_layer_hit/miss/evict` counters: 378 hits, 549 misses, 549 evictions per frame). Keyed by text the
same scene does 0 misses and 0 evictions, and guibench main-thread CPU at 3,000 rows drops by 4-5% for
filter/sort (9.9-10.0 to 9.5 ms) and 15% for idle (2.90 to 2.48 ms); `page-messages` alternates between
about 8 and 12-13 ms from run to run with or without the cache, so no gain is claimed there. Keyed by text:

- A theme giving 5,000 nodes the same `background-image` parses it **once**, whatever their
  identities: the entry count is the number of distinct values, not nodes.
- A node that changes its value looks up other text, so a cached parse can never describe later
  text. That is why `invalidate_paint_cache` does not reset it.
- The cost is one hash of the value (tens of bytes) per lookup; the lookup takes a `string_view`
  and copies the text only on insert.

An invalid value is cached as "does not parse" too: it is the most stable and most expensive case to
re-parse.

The paint cache does not make this redundant: a paint-cache *hit* replays recorded ops and never
reaches `paint_gradient`, so this only serves the misses -- which is exactly where the parse was
paid. The two are complementary, not alternatives.

A null `PaintContext::background_layers` is the uncached path and parses per call, byte-identical to
before the cache existed.

## 5. Tests and baselines

| Test | What it proves |
|---|---|
| `background_layers` | unit: the grammar (including the `url()`/radial/trailing-comma/9-layer rejections), the printed form round-trips, the shorthand's final-layer colour rule, the interpolation (channel blend, bottom padding, `none` fade, shorter arc), and the paint order through a recording sink |
| `background_layer_cache` | unit: text keying (equal text in any buffer hits, different text does not), a changed value never serves a stale parse, 3,000 nodes over 4 values cost 4 parses and no eviction, a cached invalid value, LRU and byte budgets, the disabled bypass, and one parse per value across a whole paint rather than one per node |
| `paint_gradient_gpu` | real Vulkan readback: the bottom ramp shows through the translucent top layer, and the CPU sink agrees within 2/255 per channel |
| `cpu_wide_golden` `layers` | the committed CPU baseline `tests/golden/baseline/cpu_wide/layers.png`: a two-layer stack, a three-layer stack with a `none` in the middle, and a single opaque layer |

The CPU baseline is generated on the CPU path only, through the test's own write mode:

```bash
./build/<dir>/tests/gpu/cpu_wide_golden_tests --update-goldens   # layers.png
```

It is compared bit-exactly (tolerance 0, zero mismatched pixels), so it is bit-exact on Windows and
Linux: no GPU, lavapipe, wall clock, random id or system font is involved and no text is painted.
Regenerating it must not change a byte.

## 6. Deferrals

- Radial and conic layers (#613, #617): a new `BackgroundLayerKind` enumerator plus its field.
- `url()` layers: the same, once images are a `background-image` value the engine paints.
- Per-layer `background-position`/`-size`/`-repeat` landed with #1883 slice 5
  ([background-layer-geometry.md](background-layer-geometry.md)); `-origin`/`-clip`/`-attachment`
  stay rejected by the shorthand.
