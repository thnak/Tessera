// SPDX-License-Identifier: MIT

#pragma once

#include "tessera/rendering/rhi/types.hpp"

namespace tessera::rendering::vulkan {

// Pipeline identity for a shared-element group composite (element-transitions-v1 section 4.4,
// issue #1811): the `shared_element_group` program, a fullscreen triangle reading the group's
// old and new snapshot targets through the primary and second sampled sets (RHI 1.27) and
// writing straight alpha with the frame pipeline's Alpha blend. Optional like the blend
// composite: a device that cannot create it captures and composes the root pair only.
[[nodiscard]] rhi::PipelineDesc shared_element_group_pipeline_desc(
    rhi::TextureFormat color_format = rhi::TextureFormat::R8G8B8A8Unorm);

} // namespace tessera::rendering::vulkan
