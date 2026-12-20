// SPDX-License-Identifier: MIT

#pragma once

#include <cstddef>
#include <string_view>
#include <vector>

namespace tessera::rendering::d3d11 {

// The DXBC shader table. D3D11 consumes shader model 5.0 bytecode, so a pipeline created with
// PipelineDesc::shader_id resolves the id here instead of reading SPIR-V. The bytecode is built by
// CMake from ADR-049's cross-compile path (GLSL -> portable SPIR-V -> HLSL via SPIRV-Cross at
// shader model 5.0 -> DXBC via fxc) and embedded as bytes, so production compiles no shader at run
// time.
struct DxbcProgram {
    const unsigned char* vertex = nullptr;
    std::size_t vertex_size = 0;
    const unsigned char* pixel = nullptr;
    std::size_t pixel_size = 0;
    // The pixel stage reads the sampled image at t1 and the sampler at s2.
    bool texture = false;
    // The pixel stage reads the read-only record buffer (a ByteAddressBuffer) at t0.
    bool storage = false;
};

// Null for an id this build has no DXBC for.
[[nodiscard]] const DxbcProgram* find_dxbc_program(std::string_view shader_id);

// The ids this build has DXBC for; empty when configured without TESSERA_SHADER_CROSS.
[[nodiscard]] std::vector<std::string_view> dxbc_shader_ids();

} // namespace tessera::rendering::d3d11
