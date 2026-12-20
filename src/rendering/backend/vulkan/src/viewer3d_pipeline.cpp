// SPDX-License-Identifier: MIT

#include "tessera/rendering/vulkan/viewer3d_pipeline.hpp"

#include <cstddef>
#include <cstdint>

namespace {

alignas(4) const std::uint32_t kUnlitVertSpv[] =
#include "viewer3d_unlit_vert_spv.h"
    ;

alignas(4) const std::uint32_t kUnlitFragSpv[] =
#include "viewer3d_unlit_frag_spv.h"
    ;

alignas(4) const std::uint32_t kPbrVertSpv[] =
#include "viewer3d_pbr_vert_spv.h"
    ;

alignas(4) const std::uint32_t kPbrFragSpv[] =
#include "viewer3d_pbr_frag_spv.h"
    ;

constexpr tessera::rendering::rhi::VertexAttribute kViewerAttributes[] = {
    tessera::rendering::rhi::VertexAttribute{0, 0, tessera::rendering::rhi::VertexFormat::Float3},
    tessera::rendering::rhi::VertexAttribute{1, 12, tessera::rendering::rhi::VertexFormat::Float3},
    tessera::rendering::rhi::VertexAttribute{2, 24, tessera::rendering::rhi::VertexFormat::Float2},
    tessera::rendering::rhi::VertexAttribute{3, 32, tessera::rendering::rhi::VertexFormat::UInt},
};

} // namespace

namespace tessera::rendering::vulkan {

namespace rhi = tessera::rendering::rhi;

namespace {

// The one program shape both viewer pipelines share: the slice-1 32B layout, a texture-array
// image set plus one read-only storage buffer of material records, depth test/write per the
// alpha mode (opaque writes, BLEND only tests), back-face culling of CCW fronts.
rhi::PipelineDesc viewer_pipeline_desc(const std::uint32_t* vert, std::size_t vert_size,
                                       const std::uint32_t* frag, std::size_t frag_size,
                                       std::string_view shader_id, rhi::TextureFormat color_format,
                                       std::uint32_t sample_count, bool depth_write) {
    rhi::PipelineDesc desc;
    desc.vertex_spirv = vert;
    desc.vertex_spirv_size = vert_size;
    desc.fragment_spirv = frag;
    desc.fragment_spirv_size = frag_size;
    desc.vertex_layout.stride = sizeof(float) * 8U + sizeof(std::uint32_t);
    desc.vertex_layout.attributes = kViewerAttributes;
    desc.vertex_layout.attribute_count = kViewer3dAttribCount;
    desc.color_format = color_format;
    desc.push_constant_size = static_cast<std::uint32_t>(kViewer3dPushConstantBytes);
    desc.sample_count = sample_count;
    desc.shader_id = shader_id;
    desc.texture_array = true;
    desc.storage_buffer = true;
    desc.depth = rhi::DepthState{true, depth_write, rhi::CompareOp::Less};
    desc.cull = rhi::CullMode::Back;
    desc.front_face = rhi::FrontFace::CounterClockwise;
    desc.topology = rhi::PrimitiveTopology::TriangleList;
    return desc;
}

} // namespace

rhi::PipelineDesc viewer3d_unlit_pipeline_desc(rhi::TextureFormat color_format,
                                               std::uint32_t sample_count, bool depth_write) {
    return viewer_pipeline_desc(kUnlitVertSpv, sizeof(kUnlitVertSpv), kUnlitFragSpv,
                                sizeof(kUnlitFragSpv), kViewer3dUnlitShaderId, color_format,
                                sample_count, depth_write);
}

rhi::PipelineDesc viewer3d_pbr_pipeline_desc(rhi::TextureFormat color_format,
                                             std::uint32_t sample_count, bool depth_write) {
    return viewer_pipeline_desc(kPbrVertSpv, sizeof(kPbrVertSpv), kPbrFragSpv, sizeof(kPbrFragSpv),
                                kViewer3dPbrShaderId, color_format, sample_count, depth_write);
}

} // namespace tessera::rendering::vulkan
