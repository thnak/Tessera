// SPDX-License-Identifier: MIT

#pragma once

#include "tessera/foundation/value/background_layers.hpp"
#include "tessera/foundation/value/layer_geometry.hpp"
#include "tessera/rendering/rhi/geometry.hpp"
#include "tessera/ui/paint/paint_pass.hpp"
#include "tessera/ui/paint/paint_sink.hpp"

#include <cstddef>

// Per-layer geometry of a background (`background-size`, `background-position`,
// `background-repeat`, issue #1883 slice 5). The three values are resolved independently, so
// the cascade can change one without restating the images; a shorter list repeats cyclically
// over the layer list at paint time. Not installed.
namespace tessera::ui::paint::detail {

struct BackgroundGeometry {
    style::LayerSizeList sizes;
    style::LayerPositionList positions;
    style::LayerRepeatList repeats;
};

// Reads the three longhands from `style`: the compiled aggregate when present, otherwise the raw
// text (a hand-built style, a test stub or an animation overlay). A resolved list is left empty
// when every entry is its CSS initial value, so the fast-path check is three count reads. An
// absent, unparsable or raw value stays initial, matching the registry's fallback.
[[nodiscard]] BackgroundGeometry resolve_background_geometry(const style::ComputedStyle& style);

// True when every resolved list is initial (`auto`, `0% 0%`, `repeat`), which lets paint keep the
// single full-box gradient fast path (no tiling, no per-layer rect).
[[nodiscard]] bool is_initial_background_geometry(const BackgroundGeometry& geometry) noexcept;

// Emits `list` with per-layer size, position and repeat. The border box is the positioning area
// (V1 deviation from CSS's padding-box, recorded in the property status table); gradient
// geometry resolves against each tile rect, and a tiling that extends outside the box is cut to
// the box's square clip while every draw keeps the rounded border clip. The shared mask tiler
// bounds the work at kMaxMaskTiles; a layer over the bound draws the first tiles and increments
// `PaintStats::background_layers_truncated`.
void emit_background_layers_tiled(const style::BackgroundLayerList& list,
                                  const BackgroundGeometry& geometry, const rhi::Rect& rect,
                                  const RoundedClip& clip, float opacity, PaintSink& sink,
                                  PaintStats& stats);

} // namespace tessera::ui::paint::detail
