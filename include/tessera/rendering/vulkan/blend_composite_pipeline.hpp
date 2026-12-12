// SPDX-License-Identifier: MIT

#pragma once

#include "tessera/rendering/rhi/types.hpp"

namespace tessera::rendering::vulkan {

// Pipeline identity for the `mix-blend-mode` composite (Compositing 1 section 5): the
// `blend_composite` program, a fullscreen triangle that reads the layer at binding 1 and the
// backdrop copy at binding 2 (both through `bind_sampled_target`, RHI 1.27) and writes the
// premultiplied isolated result with no blending, the frame target already holding the backdrop
// the pass replaces. Optional like the glass mask pipelines: a device that cannot create it
// composites blended layers as `normal` instead of failing the window.
[[nodiscard]] rhi::PipelineDesc
blend_composite_pipeline_desc(rhi::TextureFormat color_format = rhi::TextureFormat::R8G8B8A8Unorm);

} // namespace tessera::rendering::vulkan
