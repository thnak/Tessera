// SPDX-License-Identifier: MIT

#pragma once

#include "tessera/rendering/rhi/geometry.hpp"

namespace tessera::rendering::rhi {
class Texture;
} // namespace tessera::rendering::rhi

namespace tessera::ui::paint {

// One caller-owned RHI texture drawn as a quad (issue #1086: a chart surface's cached raster;
// issue #1720: canvas mode (b)'s library texture). `rect` is the border box in sink space
// (ADR-083: the sink scales it to device pixels like every other command), `uv` the sampled
// sub-rectangle in [0, 1], `tint` multiplies the texels (alpha folds in opacity). The texture
// is BORROWED for the duration of PaintSink::draw_texture; the sink never owns, uploads or
// caches it - but the paint-cache recorder stores this draw by value, borrowed pointer and
// all (#1112), so the owner keeps the texture alive until the next invalidate after
// replacing it (the hazard charts and canvas mode (b) both live by).
struct TextureDraw {
    rendering::rhi::Rect rect;
    rendering::rhi::Texture* texture = nullptr;
    rendering::rhi::Rect uv{0.0f, 0.0f, 1.0f, 1.0f};
    rendering::rhi::Color tint{1.0f, 1.0f, 1.0f, 1.0f};
};

} // namespace tessera::ui::paint
