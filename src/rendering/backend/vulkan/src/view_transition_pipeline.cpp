// SPDX-License-Identifier: MIT
//
// The view-transition clip-path SDF composite pipeline (docs/specs/view-transitions-v1.md sections
// 5-6, issue #1810): `fullscreen.vert` plus `view_transition.frag`, whose push-constant block is
// `gpu::ViewTransitionShaderPushConstants`. Like blend_composite the pipeline declares the second
// sampled set (RHI 1.27), since the composite reads the old and new root images at once, and keeps
// the shared layout discipline (set 1 is the storage-buffer set, unused but declared).

#include "tessera/rendering/gpu/glass_blur.hpp"
#include "tessera/rendering/gpu/shader_ids.hpp"
#include "tessera/rendering/gpu/vertex2d.hpp"
#include "tessera/rendering/gpu/view_transition_compose.hpp"
#include "tessera/rendering/vulkan/view_transition_pipeline.hpp"

#include <algorithm>
#include <cstddef>
#include <cstdint>

namespace {

alignas(4) const std::uint32_t kVertSpv[] =
#include "fullscreen_vert_spv.h"
    ;

alignas(4) const std::uint32_t kFragSpv[] =
#include "view_transition_frag_spv.h"
    ;

} // namespace

namespace tessera::rendering::vulkan {

rhi::PipelineDesc view_transition_pipeline_desc(rhi::TextureFormat color_format) {
    rhi::PipelineDesc desc;
    desc.vertex_spirv = kVertSpv;
    desc.vertex_spirv_size = sizeof(kVertSpv);
    desc.fragment_spirv = kFragSpv;
    desc.fragment_spirv_size = sizeof(kFragSpv);
    // fullscreen.vert builds its triangle from gl_VertexIndex: no vertex buffer, no attributes.
    desc.vertex_layout = rhi::VertexBufferLayout{};
    desc.color_format = color_format;
    // No blending: the shader writes the composed window image over the destination.
    desc.blend = rhi::BlendMode::None;
    // The push-constant range is the frame pipeline's, not the shader block's: layouts must be
    // fully compatible for the set-2 bind recorded outside the pass to stay valid after the reopen
    // rebinds the frame pipeline, and the push-constant range is part of that comparison. The
    // shader reads its own 112 bytes, which fit inside the frame range like the glass block.
    desc.push_constant_size = static_cast<std::uint32_t>(
        std::max(sizeof(gpu::ViewTransitionShaderPushConstants),
                 std::max(sizeof(gpu::Batched2DPushConstants), sizeof(gpu::GlassPushConstants))));
    desc.shader_id = gpu::kViewTransitionShaderId;
    desc.storage_buffer = true;
    desc.second_sampled = true;
    return desc;
}

} // namespace tessera::rendering::vulkan
