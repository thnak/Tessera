// SPDX-License-Identifier: MIT

#pragma once

#include "tessera/rendering/rhi/types.hpp"

#include <cstddef>
#include <cstdint>

namespace tessera::rendering::vulkan {

// Pipeline identity for the draw-3D probe (RHI 1.28, ADR-099 slice 3): a per-vertex-colour mesh
// program (position Float3 at location 0, colour Float4 at location 1, the view-projection matrix
// as the only push constant). It exists so indexed draws, depth ordering and culling are proven end
// to end on a real device (tests/gpu/vulkan/draw3d_vulkan_tests) instead of only structurally on
// the null backend. The caller sets the depth/cull/topology fields for the case it is proving.
[[nodiscard]] rhi::PipelineDesc
draw3d_probe_pipeline_desc(rhi::TextureFormat color_format = rhi::TextureFormat::R8G8B8A8Unorm,
                           std::uint32_t sample_count = 1);

// The probe's push.constant size: one mat4.
inline constexpr std::size_t kDraw3dProbePushConstantBytes = 64;

} // namespace tessera::rendering::vulkan
