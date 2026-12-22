# SPDX-License-Identifier: MIT

# Opt-in build-time shader cross-compilation (ADR-049, TESSERA_SHADER_CROSS).
#
# This stays in its own subdirectory so its ctest checks register after enable_testing(); the
# manifest checker target it runs before glslc is defined earlier in tools/shaders.
include(${PROJECT_SOURCE_DIR}/cmake/TesseraShaderCross.cmake)

tessera_cross_compile_shader(batched2d
    SOURCE_DIR ${PROJECT_SOURCE_DIR}/src/rendering/backend/vulkan/shaders
    VERTEX batched2d.vert
    FRAGMENT batched2d.frag
    AUTHORED_WGSL ${PROJECT_SOURCE_DIR}/src/rendering/backend/webgpu/shaders/batched2d.wgsl)

# The descriptor-indexing variant of batched2d (RHI 1.7): texture and sampler arrays indexed by the
# per-vertex slot, 16 long because a Metal stage binds at most 16 samplers. Only Metal consumes it (WebGPU has no descriptor indexing, D3D12 binds one texture
# per draw), so the cross step stops at MSL.
tessera_cross_compile_shader(batched2d_array
    SOURCE_DIR ${PROJECT_SOURCE_DIR}/src/rendering/backend/vulkan/shaders
    VERTEX batched2d.vert
    FRAGMENT batched2d.frag
    DEFINES TESSERA_TEXTURE_ARRAY=1 TESSERA_TEXTURE_ARRAY_SIZE=16
    MSL_ONLY)

# The NV12 external-video variant (RHI 1.37, issue #1302): chroma at binding 3. D3D12 consumes it.
tessera_cross_compile_shader(batched2d_nv12
    SOURCE_DIR ${PROJECT_SOURCE_DIR}/src/rendering/backend/vulkan/shaders
    VERTEX batched2d.vert
    FRAGMENT batched2d.frag
    DEFINES TESSERA_NV12=1)

# The storage-buffer conformance probe (RHI 1.12). Not a manifest program: its only consumer is the
# conformance suite on backends that cross-compile (Metal).
tessera_cross_compile_shader(storage_probe
    SOURCE_DIR ${PROJECT_SOURCE_DIR}/src/rendering/backend/vulkan/shaders
    VERTEX fullscreen.vert
    FRAGMENT storage_probe.frag)

tessera_cross_compile_shader(glass_blur
    SOURCE_DIR ${PROJECT_SOURCE_DIR}/src/rendering/backend/vulkan/shaders
    VERTEX fullscreen.vert
    FRAGMENT glass_blur.frag
    AUTHORED_WGSL ${PROJECT_SOURCE_DIR}/src/rendering/backend/webgpu/shaders/glass_blur.wgsl)
