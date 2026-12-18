// SPDX-License-Identifier: MIT

#pragma once

#include "tessera/rendering/rhi/types.hpp"

namespace tessera::rendering::vulkan {

// Pipeline identity for the window-wide view-transition composite's clip-path SDF pass
// (docs/specs/view-transitions-v1.md sections 5-6, issue #1810): `fullscreen.vert` plus
// `view_transition.frag`, whose push-constant block is `gpu::ViewTransitionShaderPushConstants`.
// The pipeline declares the second sampled set (`second_sampled`, RHI 1.27) because the composite
// reads the old and new root images at once, and the shared storage-buffer set so a set-0 bind
// recorded against another frame pipeline stays valid across the pass reopen.
//
// Optional like the blend pipeline: a device that cannot create it, or answers false from
// `supports_second_sampled_target()`, composes circle-reveal as a cross-fade instead.
[[nodiscard]] rhi::PipelineDesc
view_transition_pipeline_desc(rhi::TextureFormat color_format = rhi::TextureFormat::R8G8B8A8Unorm);

} // namespace tessera::rendering::vulkan
