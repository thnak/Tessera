// SPDX-License-Identifier: MIT

#pragma once

#include "paint_frame.hpp"
#include "tessera/foundation/value/background_layers.hpp"
#include "tessera/ui/paint/background_layer_cache.hpp"
#include "tessera/ui/paint/paint_pass.hpp"

#include <optional>

namespace tessera::ui::paint::detail {

// Gradient background: emitted after the solid background and before borders/content, at the node
// box clipped by the node's own border radius. The gradient is the node's PaintData payload when it
// has one, otherwise the stylesheet's `background-image` (issues #457 and #613). Stops are clamped
// to [0,1] and stably sorted; equal offsets keep input order (the later stop wins at the duplicate
// point). Node opacity is folded into each stop's alpha here, so sinks never see the node opacity
// separately.
//
// One entry point for both shapes: the resolved value decides whether a `GradientDraw` or a
// `RadialGradientDraw` reaches the sink, so the paint pass has one call site and the two shapes
// cannot drift in their normalization, opacity fold or emission order.
//
// `cache` memoises the `background-image` parse per style (issue #733 item 2); null parses the
// authored value on every call, which is the pre-cache behaviour and byte-identical output.
//
// `frame` is the node's painted frame. A transformed node emits its gradient quad in its own local
// coordinates and the sink maps the quad through the frame, so the rounded clip must be mapped the
// same way (`device_clip`); otherwise the clip stays at the local origin and clips the whole
// gradient away. A frame that cannot represent a rounded rect falls back to an unrounded clip,
// painting the gradient with square corners rather than blanking it.
void paint_gradient(const Node& node, const style::ComputedStyle& style, const rhi::Rect& rect,
                    const Frame& frame, float opacity, PaintSink& sink, PaintStats& stats,
                    BackgroundLayerCache* cache = nullptr, bool square_corners = false);

// One already-resolved layer drawn into `tile` (the background geometry tiler passes one tile at
// a time). Exposed for `paint_background_geometry.cpp`; the gradient's own geometry resolves
// against the tile rect, matching a full-box layer where the tile is the box.
void emit_gradient_layer(const style::BackgroundLayer& layer, const rhi::Rect& tile,
                         const RoundedClip& clip, float opacity, bool luminance, PaintSink& sink,
                         PaintStats& stats);

// The layer list `node` paints, or null when it has none: its code-set payload gradient wins, else
// the stylesheet's `background-image`. A list is 1.6 KiB, so it is never copied on the way out: a
// cache hit returns the cache's own entry, and only a payload gradient or an uncached parse is
// built, into `storage` (empty on entry, owned by the caller). The pointer is valid until the next
// call that uses `cache` or `storage`.
const style::BackgroundLayerList*
resolve_layers(const Node& node, const style::ComputedStyle& style, const rhi::Rect& rect,
               BackgroundLayerCache* cache, std::optional<style::BackgroundLayerList>& storage);

// `mask-image` (issue #617): true when the style paints a mask at all (a layer list with at least
// one gradient; `none` and anything outside the `background-image` grammar do not). The verdict
// is resolved once per shared style through `cache` (the same text-keyed parse cache as
// `background-image`, audit P8-O2) and stored back in the style's derived block; a null cache
// parses directly and stores it, byte-identical to the pre-cache behaviour.
[[nodiscard]] bool has_mask_image(const style::ComputedStyle& style,
                                  BackgroundLayerCache* cache = nullptr);

// The `mask-image` layer list, or null when there is none: the cache's own entry when `cache` is
// given (valid until the next `get`/`clear` on it, consumed synchronously by the caller), else a
// parse into `storage` (empty on entry, owned by the caller). Shares `cache` with
// `background-image`: identical text is one entry.
const style::BackgroundLayerList* mask_layers(const style::ComputedStyle& style,
                                              BackgroundLayerCache* cache,
                                              std::optional<style::BackgroundLayerList>& storage);

// Emits the mask image of `rect` into `sink` as gradient fills whose alpha is the mask, between
// the sink's begin_layer_mask() and end_layer_mask(). Same grammar and draws as `background-image`
// (layers bottom to top), at the border box and unrounded, with no node opacity (the layer carries
// it). The layer list comes from `mask_layers` through `cache` (null parses per call).
void paint_mask_image(const Node& node, const style::ComputedStyle& style, const rhi::Rect& rect,
                      PaintSink& sink, PaintStats& stats, BackgroundLayerCache* cache = nullptr);

} // namespace tessera::ui::paint::detail
