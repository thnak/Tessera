// SPDX-License-Identifier: MIT
//
// Viewer program descriptors (ADR-099 slice 4): the two production programs of the 3D viewer —
// `viewer3d_unlit` (albedo, optionally textured) and `viewer3d_pbr` (PBR-lite with the fixed rig).
// Both share the slice-1 32B vertex layout plus a texture-array image set and one read-only
// storage buffer of material records, driven by two push-constant matrices and a material index.
// `shader_id` values below are the ids the TSX surface (slice 6) will resolve.

#pragma once

#include "tessera/rendering/rhi/types.hpp"

#include <cstddef>
#include <cstdint>
#include <string_view>

namespace tessera::rendering::vulkan {

inline constexpr std::string_view kViewer3dUnlitShaderId = "viewer3d_unlit";
inline constexpr std::string_view kViewer3dPbrShaderId = "viewer3d_pbr";

// One draw's push constants: composed view-projection + draw world matrix = 128 bytes, the
// manifest limit. The material record index rides a per-vertex UInt attribute (location 3, the
// same value for every vertex of a draw) rather than push constants.
inline constexpr std::size_t kViewer3dPushConstantBytes = 128;

// Vertex attribute locations shared by both programs: slice-1 position/normal/uv plus the
// material index the upload stamps per draw (location 3).
inline constexpr std::uint32_t kViewer3dAttribCount = 4;

[[nodiscard]] rhi::PipelineDesc viewer3d_unlit_pipeline_desc(rhi::TextureFormat color_format,
                                                             std::uint32_t sample_count,
                                                             bool depth_write);

[[nodiscard]] rhi::PipelineDesc viewer3d_pbr_pipeline_desc(rhi::TextureFormat color_format,
                                                           std::uint32_t sample_count,
                                                           bool depth_write);

} // namespace tessera::rendering::vulkan
