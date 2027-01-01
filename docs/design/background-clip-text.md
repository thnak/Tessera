# Image backgrounds and `background-clip: text`

Normative behaviour is in the
[property status table](../specs/stylesheet-property-status-v1.md). This note records why the
feature has its shape. Paint context: [paint-pass.md](paint-pass.md),
[gpu/offscreen-layers.md](gpu/offscreen-layers.md) section 5.2.

## 1. What an app writes

```css
.headline {
  background-image: url(photos/banff.jpg);
  background-size: cover;
  background-position: center;
  background-clip: text;
  color: transparent;
}
```

A gradient or a `background-color` works in the same place. `-webkit-background-clip` is an alias.

## 2. Route

The layer mask of `mask-image` already multiplies a layer by the alpha of whatever is drawn into
the mask target. So no new renderer or shader work is needed: the paint pass opens a layer, paints
the background, draws the node's own text in opaque white as the mask, and closes the layer. The
borders, shadows, visible text and children follow as for any node
(`paint_background_clip.cpp`).

The glyphs come from the same emission as the visible text, so wrapping, alignment, ellipsis and
inline spans cannot differ between the two. Only the glyph runs reach the mask; decoration rules,
selection and span backgrounds are dropped.

## 3. `url()` backgrounds

A `url()` is one image draw with the existing image path (decode, cache, off-thread decode), not a
new layer kind in the gradient list. That is why it cannot be mixed with gradients and why `auto`
does not tile: paint does not know an asset's size.

## 4. Limits

- The shape is the node's own text only. Text of child elements is not part of it, unlike CSS.
- `mask-image: url()` is one alpha mask drawn the same way as a `url()` background (section 5).
- The `background` shorthand accepts neither `url()` nor `text`, and does not reset
  `background-clip`.
- The two full-size layer targets are the cost `mask-image` has; do not put the property on
  hundreds of nodes.

## 5. `url()` masks

```css
.photo {
  -webkit-mask-image: url(masks/brush.png);
  mask-size: cover;
  mask-position: center;
  mask-repeat: no-repeat;
}
```

The paint pass already isolates a masked node and draws the mask into a second target, so a
`url()` mask is the `url()` background's image draw aimed at that target (`emit_url_image`). The
image's alpha is the mask; its colour is ignored. It shares the background's limits: one image,
not mixed with gradients, no SVG, and `auto`, `cover` and `contain` draw it once. Unlike CSS,
`mask-repeat: repeat` therefore does not tile an `auto` or `contain` image, and
`mask-mode: luminance` is not applied. A pending or missing image leaves the mask empty, as CSS
treats an image that fails to load.
