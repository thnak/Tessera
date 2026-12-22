// SPDX-License-Identifier: MIT
//
// The external-texture quads of one Batched2DRenderer frame (RHI 1.37, issue #1302). An external
// texture is not a `Texture`, so its quad cannot join the texture batches: each one is a batch of
// its own that names an entry here.

#pragma once

#include "tessera/rendering/gpu/quarter_turn.hpp"
#include "tessera/rendering/rhi/device.hpp"

#include <array>
#include <cstdint>
#include <vector>

namespace tessera::rendering::gpu {

inline constexpr std::uint32_t kNoExternalQuad = ~0U;

struct ExternalQuad {
    const rhi::ExternalTexture* texture = nullptr;
    std::array<float, 4> uv_bounds{}; // min u, min v, max u, max v
};

struct ExternalQuadState {
    // The program NV12 quads draw with; null means "no NV12". BGRA and RGBA use the frame pipeline.
    rhi::Pipeline* nv12_pipeline = nullptr;
    // This frame's quads, in emit order; a batch holds an index, so a flush keeps them valid.
    std::vector<ExternalQuad> quads;
    // The entry the quad being emitted belongs to.
    std::uint32_t emitting = kNoExternalQuad;
    // How many corners the texture coordinates of the quad being emitted move on, 0 to 3: a corner
    // of the rectangle shows the texture's corner that many places further.
    std::uint32_t corner_shift = 0;
};

} // namespace tessera::rendering::gpu
