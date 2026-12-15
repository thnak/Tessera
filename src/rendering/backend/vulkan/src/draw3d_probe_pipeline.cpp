// SPDX-License-Identifier: MIT

#include "tessera/rendering/vulkan/draw3d_probe_pipeline.hpp"

#include <cstddef>
#include <cstdint>

namespace {

alignas(4) const std::uint32_t kVertSpv[] =
#include "draw3d_probe_vert_spv.h"
    ;

alignas(4) const std::uint32_t kFragSpv[] =
#include "draw3d_probe_frag_spv.h"
    ;

constexpr tessera::rendering::rhi::VertexAttribute kAttributes[] = {
    tessera::rendering::rhi::VertexAttribute{0, 0, tessera::rendering::rhi::VertexFormat::Float3},
    tessera::rendering::rhi::VertexAttribute{1, 12, tessera::rendering::rhi::VertexFormat::Float4},
};

} // namespace

namespace tessera::rendering::vulkan {

rhi::PipelineDesc draw3d_probe_pipeline_desc(rhi::TextureFormat color_format,
                                             std::uint32_t sample_count) {
    rhi::PipelineDesc desc;
    desc.vertex_spirv = kVertSpv;
    desc.vertex_spirv_size = sizeof(kVertSpv);
    desc.fragment_spirv = kFragSpv;
    desc.fragment_spirv_size = sizeof(kFragSpv);
    desc.vertex_layout.stride = sizeof(float) * 7U;
    desc.vertex_layout.attributes = kAttributes;
    desc.vertex_layout.attribute_count = 2;
    desc.color_format = color_format;
    desc.blend = rhi::BlendMode::None;
    desc.push_constant_size = static_cast<std::uint32_t>(kDraw3dProbePushConstantBytes);
    desc.sample_count = sample_count;
    return desc;
}

} // namespace tessera::rendering::vulkan
