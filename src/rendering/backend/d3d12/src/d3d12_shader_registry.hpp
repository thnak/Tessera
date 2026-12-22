// SPDX-License-Identifier: MIT

#pragma once

#include <cstddef>
#include <string_view>
#include <vector>

namespace tessera::rendering::d3d12 {

// The DXIL shader table. D3D12 consumes DXIL, so a pipeline created with PipelineDesc::shader_id
// resolves the id here instead of reading SPIR-V. The DXIL is built by CMake from ADR-049's
// cross-compile path (GLSL -> portable SPIR-V -> HLSL via SPIRV-Cross -> DXIL via dxc) and
// embedded as bytes, so production compiles no shader at run time.
struct DxilProgram {
    const unsigned char* vertex = nullptr;
    std::size_t vertex_size = 0;
    const unsigned char* pixel = nullptr;
    std::size_t pixel_size = 0;
    // The pixel stage reads the sampled image at t1 and the sampler at s2 (space 0).
    bool texture = false;
    // The pixel stage reads the read-only record buffer at t0 in space 1.
    bool storage = false;
    // The pixel stage reads an NV12 chroma plane at t3 (space 0, RHI 1.37).
    bool chroma = false;
};

// Null for an id this build has no DXIL for.
[[nodiscard]] const DxilProgram* find_dxil_program(std::string_view shader_id);

// The ids this build has DXIL for; empty when configured without TESSERA_SHADER_CROSS.
[[nodiscard]] std::vector<std::string_view> dxil_shader_ids();

} // namespace tessera::rendering::d3d12
