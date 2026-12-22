// SPDX-License-Identifier: MIT

#pragma once

// Logical shader ids carried in `rhi::PipelineDesc::shader_id` (ADR-049). One id names one shader
// program across every backend: Vulkan compiles it from GLSL, WebGPU embeds its WGSL twin, and a
// cross-compiled backend registers translator output under the same id. The ids are manifest names
// (docs/specs/shader-manifest-v1.md), so never rename one without a manifest migration.

#include <string_view>

namespace tessera::rendering::gpu {

inline constexpr std::string_view kBatched2dShaderId = "batched2d";
// Glass backdrop blur (docs/specs/glass-v1.md section 5). Both passes share the one id; the pass
// (horizontal blur vs vertical blur + composite) is a push-constant mode, not a second program.
inline constexpr std::string_view kGlassBlurShaderId = "glass_blur";
// LCD subpixel variant of the batched2d program (issue #471 slice 1,
// docs/design/display-aware-rendering.md section 3.4). It is Vulkan-only by contract: the manifest
// entry has no WebGPU source because WGSL has no fragment output index, so no backend resolves this
// id against a WGSL program. The value is the manifest name, per docs/specs/shader-manifest-v1.md.
inline constexpr std::string_view kBatched2dLcdShaderId = "batched2d_lcd";
// Descriptor-indexing variant of the batched2d program (RHI 1.7, issue #480 part 2): the same
// vertex interface and push-constant block, a fragment program that samples an array of combined
// image samplers indexed by the per-vertex texture index. Vulkan-only by construction: WebGPU has
// no descriptor indexing, so no backend resolves this id against a WGSL program.
inline constexpr std::string_view kBatched2dArrayShaderId = "batched2d_array";
// NV12 variant of the batched2d program (RHI 1.37, issue #1302): the two planes of an external
// video texture, converted to RGB. Vulkan and D3D12; no other backend samples an NV12 import.
inline constexpr std::string_view kBatched2dNv12ShaderId = "batched2d_nv12";
// `mix-blend-mode` composite (Compositing 1 section 5): blends an isolated layer into a backdrop
// copy, reading two sampled targets. Vulkan-only by contract for now: the manifest entry has no
// WebGPU source because no other backend declares a second sampled set yet (RHI 1.27), so those
// backends composite blended layers as `normal`. The value is the manifest name.
inline constexpr std::string_view kBlendCompositeShaderId = "blend_composite";
// Window-wide view-transition composite (docs/specs/view-transitions-v1.md sections 5-6, issue
// #1810): reads the old and new root images through the second sampled target set and applies the
// clip-path SDF mask (circle-reveal) while compositing. Vulkan-only by contract like
// blend_composite: no other backend declares a second sampled set yet, so those backends degrade
// circle-reveal to a cross-fade (counted). The value is the manifest name.
inline constexpr std::string_view kViewTransitionShaderId = "view_transition";
// Shared-element group composite (element-transitions-v1 section 4.4, issue #1811): cross-fades
// one group's old and new snapshots through fit/clip and developer pseudo overrides. Vulkan-only
// by contract for now, like blend_composite (no WebGPU source in the manifest).
inline constexpr std::string_view kSharedElementGroupShaderId = "shared_element_group";

} // namespace tessera::rendering::gpu
