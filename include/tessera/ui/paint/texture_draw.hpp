// SPDX-License-Identifier: MIT

#pragma once

#include "tessera/rendering/gpu/quarter_turn.hpp"
#include "tessera/rendering/rhi/geometry.hpp"

namespace tessera::rendering::rhi {
class Texture;
} // namespace tessera::rendering::rhi

namespace tessera::ui::paint {

class ExternalTextureSource;

// One caller-owned RHI texture drawn as a quad (issue #1086: a chart surface's cached raster;
// issue #1720: canvas mode (b)'s library texture). `rect` is the border box in sink space
// (ADR-083: the sink scales it to device pixels like every other command), `uv` the sampled
// sub-rectangle in [0, 1], `tint` multiplies the texels (alpha folds in opacity). The texture
// is BORROWED for the duration of PaintSink::draw_texture; the sink never owns, uploads or
// caches it - but the paint-cache recorder stores this draw by value, borrowed pointer and
// all (#1112), so the owner keeps the texture alive until the next invalidate after
// replacing it (the hazard charts and canvas mode (b) both live by).
//
// `external` draws the current picture of a producer outside Tessera instead of `texture` (issue
// #1302, external_texture_source.hpp); the same borrowing rule holds for the source. `turn` rotates
// that picture inside `rect`: `uv` stays in the texture's own axes. Only `external` honors it.
struct TextureDraw {
    rendering::rhi::Rect rect;
    rendering::rhi::Texture* texture = nullptr;
    rendering::rhi::Rect uv{0.0f, 0.0f, 1.0f, 1.0f};
    rendering::rhi::Color tint{1.0f, 1.0f, 1.0f, 1.0f};
    ExternalTextureSource* external = nullptr;
    rendering::gpu::QuarterTurn turn = rendering::gpu::QuarterTurn::None;
};

} // namespace tessera::ui::paint
