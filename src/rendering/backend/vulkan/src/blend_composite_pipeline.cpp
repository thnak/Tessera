// SPDX-License-Identifier: MIT
//
// The `mix-blend-mode` composite pipeline (Compositing 1 section 5): `fullscreen.vert` plus
// `blend_composite.frag`, whose push-constant block is `gpu::BlendPushConstants`. The pipeline
// declares a second sampled set (`second_sampled`, RHI 1.27) because the blend reads the layer
// and the backdrop at once; the set keeps the glass pipelines' one-layout discipline (set 1 is
// the storage-buffer set, here unused but declared so a set-0 bind recorded against one pipeline
// stays valid under the other).

#include "tessera/rendering/gpu/blend_mode.hpp"
#include "tessera/rendering/gpu/glass_blur.hpp"
#include "tessera/rendering/gpu/shader_ids.hpp"
#include "tessera/rendering/gpu/vertex2d.hpp"
#include "tessera/rendering/vulkan/blend_composite_pipeline.hpp"

#include <algorithm>
#include <cstddef>
#include <cstdint>

namespace {

alignas(4) const std::uint32_t kVertSpv[] =
#include "fullscreen_vert_spv.h"
    ;

alignas(4) const std::uint32_t kFragSpv[] =
#include "blend_composite_frag_spv.h"
    ;

} // namespace

namespace tessera::rendering::vulkan {

rhi::PipelineDesc blend_composite_pipeline_desc(rhi::TextureFormat color_format) {
    rhi::PipelineDesc desc;
    desc.vertex_spirv = kVertSpv;
    desc.vertex_spirv_size = sizeof(kVertSpv);
    desc.fragment_spirv = kFragSpv;
    desc.fragment_spirv_size = sizeof(kFragSpv);
    // fullscreen.vert builds its triangle from gl_VertexIndex: no vertex buffer, no attributes.
    desc.vertex_layout = rhi::VertexBufferLayout{};
    desc.color_format = color_format;
    // No blending: the shader writes the premultiplied isolated result, and the frame target it
    // draws into already holds the backdrop the result replaces.
    desc.blend = rhi::BlendMode::None;
    // The push-constant range is the frame pipeline's, not the blend block's: layouts must be
    // fully compatible for the set-2 bind the blend pipeline records outside the pass to stay
    // valid after the reopen rebinds the frame pipeline (batched2d_pipeline_desc), and the
    // push-constant range is part of that comparison. The blend shader reads only its own
    // 32 bytes, which fit inside the frame range exactly as the glass shader's 112 do.
    desc.push_constant_size = static_cast<std::uint32_t>(
        std::max(sizeof(gpu::BlendPushConstants),
                 std::max(sizeof(gpu::Batched2DPushConstants), sizeof(gpu::GlassPushConstants))));
    desc.shader_id = gpu::kBlendCompositeShaderId;
    desc.storage_buffer = true;
    desc.second_sampled = true;
    return desc;
}

} // namespace tessera::rendering::vulkan
