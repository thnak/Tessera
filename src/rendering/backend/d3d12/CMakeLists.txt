# SPDX-License-Identifier: MIT

# Native Direct3D 12 backend (docs/design/gpu/d3d12-backend.md). Windows only.
#
# Tier 3 in-tree (docs/guides/writing-a-backend.md section 2): OFF by default and in no preset.
# Shaders are DXIL built from ADR-049's cross-compile path: GLSL -> portable SPIR-V -> HLSL via
# SPIRV-Cross -> DXIL via a signing dxc. So the backend needs TESSERA_SHADER_CROSS=ON; a D3D12
# build with an empty shader table could create devices and draw nothing.

# The TESSERA_BUILD_D3D12 option is declared in the root CMakeLists.txt, because src/app (added
# before this directory) links the backend when it is on.
if (NOT TESSERA_BUILD_D3D12)
    return()
endif()

if (NOT WIN32)
    message(FATAL_ERROR "TESSERA_BUILD_D3D12=ON needs Windows (Direct3D 12 and DXGI).")
endif()
if (NOT TESSERA_SHADER_CROSS)
    message(FATAL_ERROR
        "TESSERA_BUILD_D3D12=ON needs -DTESSERA_SHADER_CROSS=ON: the DXIL shader table is built "
        "from the cross-compile path (docs/design/gpu/d3d12-backend.md).")
endif()

# D3D12 rejects unsigned DXIL, and dxc signs only when dxil.dll sits next to it. The Vulkan SDK's
# dxc ships without dxil.dll, so the Windows SDK's copy is the one to use. Override with
# -DTESSERA_D3D12_DXC=<path to a dxc.exe that has dxil.dll beside it>.
if (NOT TESSERA_D3D12_DXC)
    set(tessera_pf86 "$ENV{ProgramFiles\(x86\)}")
    file(GLOB tessera_dxc_candidates "${tessera_pf86}/Windows Kits/10/bin/*/x64/dxc.exe")
    list(SORT tessera_dxc_candidates COMPARE NATURAL ORDER DESCENDING)
    foreach (candidate IN LISTS tessera_dxc_candidates)
        get_filename_component(candidate_dir "${candidate}" DIRECTORY)
        if (EXISTS "${candidate_dir}/dxil.dll")
            set(TESSERA_D3D12_DXC "${candidate}" CACHE FILEPATH "dxc.exe used to build DXIL" FORCE)
            break()
        endif()
    endforeach()
endif()
if (NOT TESSERA_D3D12_DXC)
    message(FATAL_ERROR
        "TESSERA_BUILD_D3D12=ON needs a dxc.exe with dxil.dll beside it (the Windows SDK has one "
        "under Windows Kits/10/bin/<version>/x64); set -DTESSERA_D3D12_DXC=<path>.")
endif()
message(STATUS "D3D12: dxc = ${TESSERA_D3D12_DXC}")

set(TESSERA_D3D12_CROSS_DIR ${PROJECT_BINARY_DIR}/shaders/cross)
set(TESSERA_D3D12_GEN_DIR ${CMAKE_CURRENT_BINARY_DIR}/generated)
file(MAKE_DIRECTORY ${TESSERA_D3D12_GEN_DIR})

# HLSL (build artifact of the cross step) -> signed DXIL -> an embedded byte array.
function(tessera_embed_dxil shader_id stage profile symbol out_var)
    set(hlsl ${TESSERA_D3D12_CROSS_DIR}/${shader_id}/${shader_id}.${stage}.hlsl)
    set(dxil ${TESSERA_D3D12_GEN_DIR}/${shader_id}_${stage}.dxil)
    set(output ${TESSERA_D3D12_GEN_DIR}/${shader_id}_${stage}_dxil.inc)
    add_custom_command(
        OUTPUT ${output}
        COMMAND ${TESSERA_D3D12_DXC} -nologo -T ${profile} -E main -Fo ${dxil} ${hlsl}
        COMMAND ${CMAKE_COMMAND}
                -DBIN_SOURCE=${dxil}
                -DBIN_OUTPUT=${output}
                -DBIN_SYMBOL=${symbol}
                -P ${CMAKE_CURRENT_SOURCE_DIR}/cmake/embed_bytes.cmake
        DEPENDS ${hlsl} tessera_shader_cross_${shader_id}
        COMMENT "dxc ${shader_id}.${stage} -> DXIL"
        VERBATIM)
    set(${out_var} ${output} PARENT_SCOPE)
endfunction()

tessera_embed_dxil(batched2d vert vs_6_0 kBatched2dVert TESSERA_DXIL_BATCHED2D_VERT)
tessera_embed_dxil(batched2d frag ps_6_0 kBatched2dFrag TESSERA_DXIL_BATCHED2D_FRAG)
tessera_embed_dxil(batched2d_nv12 vert vs_6_0 kBatched2dNv12Vert TESSERA_DXIL_BATCHED2D_NV12_VERT)
tessera_embed_dxil(batched2d_nv12 frag ps_6_0 kBatched2dNv12Frag TESSERA_DXIL_BATCHED2D_NV12_FRAG)
tessera_embed_dxil(glass_blur vert vs_6_0 kGlassBlurVert TESSERA_DXIL_GLASS_BLUR_VERT)
tessera_embed_dxil(glass_blur frag ps_6_0 kGlassBlurFrag TESSERA_DXIL_GLASS_BLUR_FRAG)
tessera_embed_dxil(storage_probe vert vs_6_0 kStorageProbeVert TESSERA_DXIL_STORAGE_PROBE_VERT)
tessera_embed_dxil(storage_probe frag ps_6_0 kStorageProbeFrag TESSERA_DXIL_STORAGE_PROBE_FRAG)

add_library(tessera_rhi_d3d12 STATIC
    src/d3d12_buffer_texture.cpp
    src/d3d12_command_list.cpp
    src/d3d12_command_list_copy.cpp
    src/d3d12_resource_state.cpp
    src/d3d12_device.cpp
    src/d3d12_device_bindings.cpp
    src/d3d12_external_texture.cpp
    src/d3d12_device_memory.cpp
    src/d3d12_pipeline_cache.cpp
    src/d3d12_shader_registry.cpp
    src/d3d12_swapchain.cpp
    src/d3d12_target_pipeline.cpp
    ${TESSERA_DXIL_BATCHED2D_VERT}
    ${TESSERA_DXIL_BATCHED2D_FRAG}
    ${TESSERA_DXIL_BATCHED2D_NV12_VERT}
    ${TESSERA_DXIL_BATCHED2D_NV12_FRAG}
    ${TESSERA_DXIL_GLASS_BLUR_VERT}
    ${TESSERA_DXIL_GLASS_BLUR_FRAG}
    ${TESSERA_DXIL_STORAGE_PROBE_VERT}
    ${TESSERA_DXIL_STORAGE_PROBE_FRAG})

target_include_directories(tessera_rhi_d3d12
    PUBLIC $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
    PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/src ${TESSERA_D3D12_GEN_DIR})
target_link_libraries(tessera_rhi_d3d12 PUBLIC tessera_rhi PRIVATE d3d12 dxgi dxguid tessera_rhi_shared)
target_compile_features(tessera_rhi_d3d12 PUBLIC cxx_std_23)
target_compile_definitions(tessera_rhi_d3d12 PRIVATE TESSERA_D3D12_HAS_DXIL=1)
add_dependencies(tessera_rhi_d3d12
    tessera_shader_cross_batched2d
    tessera_shader_cross_batched2d_nv12
    tessera_shader_cross_glass_blur
    tessera_shader_cross_storage_probe)
