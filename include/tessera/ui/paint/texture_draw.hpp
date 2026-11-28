// SPDX-License-Identifier: MIT

#pragma once

#include "tessera/rendering/rhi/types.hpp"

namespace tessera::rendering::rhi {
class Texture;
} // namespace tessera::rendering::rhi

namespace tessera::ui::paint {

// One caller-owned RHI texture drawn as a quad (issue #1086: a chart surface's cached raster).
// `rect` is absolute device pixels, `uv` the sampled sub-rectangle in [0, 1], `tint` multiplies the
// texels (alpha folds in opacity). The texture is BORROWED for the duration of
// PaintSink::draw_texture and the sink never owns, uploads or caches it, so a texture draw is not
// recorded into the paint cache.
struct TextureDraw {
    rendering::rhi::Rect rect;
    rendering::rhi::Texture* texture = nullptr;
    rendering::rhi::Rect uv{0.0f, 0.0f, 1.0f, 1.0f};
    rendering::rhi::Color tint{1.0f, 1.0f, 1.0f, 1.0f};
};

} // namespace tessera::ui::paint
