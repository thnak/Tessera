// SPDX-License-Identifier: MIT

#pragma once

// The descriptors that build the batched 2D renderer's pipelines on Metal. The Vulkan equivalents
// (`vulkan::batched2d_pipeline_desc`) carry SPIR-V; Metal resolves the program by shader id from
// the MSL registry, so these are the same vertex layout and blend with an id and no SPIR-V.
//
// One difference is deliberate: the push-constant size is exactly the batched2d block. Vulkan sizes
// its range for the larger glass block so one layout serves both programs, but Metal checks a push
// against the pipeline's size and each program here has its own pipeline.

#include "tessera/rendering/gpu/shader_ids.hpp"
#include "tessera/rendering/gpu/vertex2d.hpp"
#include "tessera/rendering/rhi/types.hpp"

#include <cstdint>

namespace tessera::rendering::metal {

[[nodiscard]] inline rhi::PipelineDesc
batched2d_pipeline_desc(rhi::TextureFormat color_format = rhi::TextureFormat::R8G8B8A8Unorm,
                        std::uint32_t sample_count = 1, bool texture_array = false) {
    rhi::PipelineDesc desc;
    desc.shader_id = texture_array ? gpu::kBatched2dArrayShaderId : gpu::kBatched2dShaderId;
    desc.vertex_layout.stride = gpu::kVertex2DStride;
    desc.vertex_layout.attributes = gpu::kVertex2DAttributes;
    desc.vertex_layout.attribute_count = gpu::kVertex2DAttributeCount;
    desc.color_format = color_format;
    desc.sample_count = sample_count;
    desc.push_constant_size = sizeof(gpu::Batched2DPushConstants);
    // Every batched2d variant reads the clip-record buffer (ADR-068).
    desc.storage_buffer = true;
    desc.blend = rhi::BlendMode::Alpha;
    desc.texture_array = texture_array;
    return desc;
}

// The descriptor-indexing variant; `Device::texture_array_capacity()` is non-zero when it exists.
[[nodiscard]] inline rhi::PipelineDesc
batched2d_array_pipeline_desc(rhi::TextureFormat color_format = rhi::TextureFormat::R8G8B8A8Unorm,
                              std::uint32_t sample_count = 1) {
    return batched2d_pipeline_desc(color_format, sample_count, true);
}

} // namespace tessera::rendering::metal
