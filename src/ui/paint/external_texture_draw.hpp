// SPDX-License-Identifier: MIT

#pragma once

#include "tessera/rendering/rhi/external_texture.hpp"
#include "tessera/rendering/rhi/geometry.hpp"
#include "tessera/ui/paint/external_texture_source.hpp"
#include "tessera/ui/paint/texture_draw.hpp"

namespace tessera::ui::paint::detail {

// Records the source's current picture through `push_external_texture` (issue #1302), then runs the
// fence handshake, once per recorded quad and only when the renderer took it. A renderer without
// that entry point records nothing. Returns whether a quad was recorded.
template<class Renderer>
bool push_external_texture(Renderer& renderer, const TextureDraw& draw,
                           const rendering::rhi::Color& tint) {
    rendering::rhi::ExternalTexture* const texture = draw.external->external_texture();
    if (texture == nullptr) {
        return false;
    }
    if constexpr (requires {
                      renderer.push_external_texture(draw.rect, *texture, draw.uv, tint, draw.turn);
                  }) {
        if (renderer.push_external_texture(draw.rect, *texture, draw.uv, tint, draw.turn)) {
            draw.external->external_texture_sampled();
            return true;
        }
    }
    return false;
}

} // namespace tessera::ui::paint::detail
