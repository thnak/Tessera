// SPDX-License-Identifier: MIT
//
// One frame of library-owned texture content for a CanvasSurface (issue #1720, canvas mode
// (b), docs/design/canvas-seam.md section 2): the texture the embedding library rendered
// off-frame, plus the sub-rectangle and texel size the host needs to composite it over the
// node's border box. The texture is borrowed for exactly the duration of the paint that
// records it (see the lifetime hazards in canvas_surface.hpp); the library owns it.

#pragma once

#include "tessera/rendering/rhi/geometry.hpp"

namespace tessera::rendering::rhi {
class Texture;
}

namespace tessera::ui::canvas {

// The texture one paint of a mode-(b) surface composites (`PaintSink::draw_texture` over the
// node's border box, stretched when the texel size differs from the box size - filtering is
// the texture's own sampler's, exactly like a chart surface's raster).
struct CanvasTextureFrame {
    // The library-owned texture to sample. Null means "no texture this paint" (device loss,
    // not yet rendered, or a mode-(a) surface): the host draws nothing for the texture slot
    // and falls back to the surface's `draw` path, so null is the loss signal, never a crash.
    rendering::rhi::Texture* texture = nullptr;
    // The sampled sub-rectangle in [0, 1] texture space (the whole texture by default); a
    // library rendering into a padded atlas hands the host the live region here.
    rendering::rhi::Rect uv{0.0f, 0.0f, 1.0f, 1.0f};
    // The texture's texel extent in device pixels (0 = unknown: the host need not care, it
    // stretches `uv` over the box either way). Carried so an owner can compare its rendered
    // size against the box it was told about - the resize signal travels through
    // `CanvasSurface::on_bounds_changed`, and this is the size it re-renders at.
    float texel_width = 0.0f;
    float texel_height = 0.0f;
};

} // namespace tessera::ui::canvas
