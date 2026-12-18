// SPDX-License-Identifier: MIT
//
// The shared-element group composite pipeline (element-transitions-v1 section 4.4, issue #1811):
// `fullscreen.vert` plus `shared_element_group.frag`, whose push-constant block is
// `gpu::SharedElementGroupPushConstants`. Declares the second sampled set (RHI 1.27) for the
// group's old and new snapshots and the storage-buffer set (set 1) so a set-0 bind recorded
// against one pipeline stays valid under the other, like blend_composite.

#include "tessera/rendering/gpu/glass_blur.hpp"
#include "tessera/rendering/gpu/shader_ids.hpp"
#include "tessera/rendering/gpu/shared_element_compose.hpp"
#include "tessera/rendering/gpu/vertex2d.hpp"
#include "tessera/rendering/vulkan/shared_element_pipeline.hpp"

#include <algorithm>
#include <cstddef>
#include <cstdint>

namespace {

alignas(4) const std::uint32_t kVertSpv[] =
#include "fullscreen_vert_spv.h"
    ;

alignas(4) const std::uint32_t kFragSpv[] =
#include "shared_element_group_frag_spv.h"
    ;

} // namespace

namespace tessera::rendering::vulkan {

rhi::PipelineDesc shared_element_group_pipeline_desc(rhi::TextureFormat color_format) {
    rhi::PipelineDesc desc;
    desc.vertex_spirv = kVertSpv;
    desc.vertex_spirv_size = sizeof(kVertSpv);
    desc.fragment_spirv = kFragSpv;
    desc.fragment_spirv_size = sizeof(kFragSpv);
    // fullscreen.vert builds its triangle from gl_VertexIndex: no vertex buffer, no attributes.
    desc.vertex_layout = rhi::VertexBufferLayout{};
    desc.color_format = color_format;
    // The shader outputs straight alpha and source-over blends it onto the root composite and
    // earlier groups in the destination.
    desc.blend = rhi::BlendMode::Alpha;
    desc.push_constant_size = static_cast<std::uint32_t>(
        std::max(sizeof(gpu::SharedElementGroupPushConstants),
                 std::max(sizeof(gpu::Batched2DPushConstants), sizeof(gpu::GlassPushConstants))));
    desc.shader_id = gpu::kSharedElementGroupShaderId;
    desc.storage_buffer = true;
    desc.second_sampled = true;
    return desc;
}

} // namespace tessera::rendering::vulkan
