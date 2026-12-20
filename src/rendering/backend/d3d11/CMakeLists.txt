# SPDX-License-Identifier: MIT

# Native Direct3D 11 backend (ADR-150): the reduced-feature old-device backend, feature level 11_0.
# Windows only. Tier 3 in-tree, OFF by default and in no preset.
#
# Shaders are DXBC (shader model 5.0) built from ADR-049's cross-compile path: GLSL -> portable
# SPIR-V (tessera_shader_cross_<id>) -> HLSL via SPIRV-Cross at shader model 50 -> DXBC via fxc.
# Without TESSERA_SHADER_CROSS the device, buffers, textures, targets and copies still build; only
# pipeline creation then reports that no DXBC exists for the shader id.
if (NOT TESSERA_BUILD_D3D11)
    return()
endif()

if (NOT WIN32)
    message(FATAL_ERROR "TESSERA_BUILD_D3D11=ON needs Windows (Direct3D 11 and DXGI).")
endif()

set(TESSERA_D3D11_GEN_DIR ${CMAKE_CURRENT_BINARY_DIR}/generated)
file(MAKE_DIRECTORY ${TESSERA_D3D11_GEN_DIR})
set(tessera_d3d11_dxbc_sources)
set(tessera_d3d11_dxbc_targets)

# This directory is added before tools/shaders/cross, which is where TesseraShaderCross.cmake finds
# spirv-cross; find it here too (the same cache entry, so a later find is a no-op).
if (TESSERA_SHADER_CROSS)
    find_program(TESSERA_SPIRV_CROSS NAMES spirv-cross
        HINTS "$ENV{VULKAN_SDK}/Bin" "$ENV{VULKAN_SDK}/bin")
endif()

if (TESSERA_SHADER_CROSS AND TESSERA_SPIRV_CROSS)
    # fxc compiles HLSL to DXBC; it ships with the Windows SDK. Override with -DTESSERA_D3D11_FXC=.
    if (NOT TESSERA_D3D11_FXC)
        set(tessera_pf86 "$ENV{ProgramFiles\(x86\)}")
        file(GLOB tessera_fxc_candidates "${tessera_pf86}/Windows Kits/10/bin/*/x64/fxc.exe")
        list(SORT tessera_fxc_candidates COMPARE NATURAL ORDER DESCENDING)
        if (tessera_fxc_candidates)
            list(GET tessera_fxc_candidates 0 tessera_fxc_first)
            set(TESSERA_D3D11_FXC "${tessera_fxc_first}" CACHE FILEPATH "fxc.exe used to build DXBC" FORCE)
        endif()
    endif()
    if (NOT TESSERA_D3D11_FXC)
        message(STATUS "D3D11: no fxc.exe found; pipelines will have no DXBC (set -DTESSERA_D3D11_FXC=)")
    endif()
endif()

# Portable SPIR-V (built by the cross step) -> SM5 HLSL -> DXBC -> an embedded byte array.
function(tessera_embed_dxbc shader_id stage profile symbol out_var)
    set(portable ${PROJECT_BINARY_DIR}/shaders/cross/${shader_id}/${shader_id}.${stage}.portable.spv)
    set(hlsl ${TESSERA_D3D11_GEN_DIR}/${shader_id}_${stage}.sm5.hlsl)
    set(dxbc ${TESSERA_D3D11_GEN_DIR}/${shader_id}_${stage}.dxbc)
    set(output ${TESSERA_D3D11_GEN_DIR}/${shader_id}_${stage}_dxbc.inc)
    add_custom_command(
        OUTPUT ${output}
        COMMAND ${TESSERA_SPIRV_CROSS} ${portable} --hlsl --shader-model 50 --flip-vert-y
                --output ${hlsl}
        COMMAND ${TESSERA_D3D11_FXC} -nologo -T ${profile} -E main -Fo ${dxbc} ${hlsl}
        COMMAND ${CMAKE_COMMAND}
                -DBIN_SOURCE=${dxbc}
                -DBIN_OUTPUT=${output}
                -DBIN_SYMBOL=${symbol}
                -P ${CMAKE_CURRENT_SOURCE_DIR}/cmake/embed_bytes.cmake
        DEPENDS ${portable} tessera_shader_cross_${shader_id}
        COMMENT "fxc ${shader_id}.${stage} -> DXBC (shader model 5.0)"
        VERBATIM)
    set(${out_var} ${output} PARENT_SCOPE)
endfunction()

if (TESSERA_SHADER_CROSS AND TESSERA_SPIRV_CROSS AND TESSERA_D3D11_FXC)
    tessera_embed_dxbc(batched2d vert vs_5_0 kBatched2dVert out)
    list(APPEND tessera_d3d11_dxbc_sources ${out})
    tessera_embed_dxbc(batched2d frag ps_5_0 kBatched2dFrag out)
    list(APPEND tessera_d3d11_dxbc_sources ${out})
    tessera_embed_dxbc(glass_blur vert vs_5_0 kGlassBlurVert out)
    list(APPEND tessera_d3d11_dxbc_sources ${out})
    tessera_embed_dxbc(glass_blur frag ps_5_0 kGlassBlurFrag out)
    list(APPEND tessera_d3d11_dxbc_sources ${out})
    tessera_embed_dxbc(storage_probe vert vs_5_0 kStorageProbeVert out)
    list(APPEND tessera_d3d11_dxbc_sources ${out})
    tessera_embed_dxbc(storage_probe frag ps_5_0 kStorageProbeFrag out)
    list(APPEND tessera_d3d11_dxbc_sources ${out})
    set(tessera_d3d11_dxbc_targets tessera_shader_cross_batched2d tessera_shader_cross_glass_blur
        tessera_shader_cross_storage_probe)
endif()

add_library(tessera_rhi_d3d11 STATIC
    src/d3d11_command_list.cpp
    src/d3d11_device.cpp
    src/d3d11_pipeline.cpp
    src/d3d11_resources.cpp
    src/d3d11_shader_registry.cpp
    src/d3d11_swapchain.cpp
    src/d3d11_targets.cpp
    ${tessera_d3d11_dxbc_sources})

target_include_directories(tessera_rhi_d3d11
    PUBLIC $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
    PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/src ${TESSERA_D3D11_GEN_DIR})
target_link_libraries(tessera_rhi_d3d11 PUBLIC tessera_rhi PRIVATE d3d11 dxgi dxguid)
target_compile_features(tessera_rhi_d3d11 PUBLIC cxx_std_23)
if (tessera_d3d11_dxbc_sources)
    target_compile_definitions(tessera_rhi_d3d11 PRIVATE TESSERA_D3D11_HAS_DXBC=1)
    add_dependencies(tessera_rhi_d3d11 ${tessera_d3d11_dxbc_targets})
endif()
