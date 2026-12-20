# SPDX-License-Identifier: MIT

# Native Direct3D 11 backend (ADR-150): the reduced-feature old-device backend, feature level 11_0.
# Windows only. Tier 3 in-tree, OFF by default and in no preset. Slice 1 (device, buffers, textures)
# needs no shaders, so unlike D3D12 it does not require TESSERA_SHADER_CROSS yet.
if (NOT TESSERA_BUILD_D3D11)
    return()
endif()

if (NOT WIN32)
    message(FATAL_ERROR "TESSERA_BUILD_D3D11=ON needs Windows (Direct3D 11 and DXGI).")
endif()

add_library(tessera_rhi_d3d11 STATIC
    src/d3d11_command_list.cpp
    src/d3d11_device.cpp
    src/d3d11_resources.cpp
    src/d3d11_targets.cpp)

target_include_directories(tessera_rhi_d3d11
    PUBLIC $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
    PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/src)
target_link_libraries(tessera_rhi_d3d11 PUBLIC tessera_rhi PRIVATE d3d11 dxgi dxguid)
target_compile_features(tessera_rhi_d3d11 PUBLIC cxx_std_23)
