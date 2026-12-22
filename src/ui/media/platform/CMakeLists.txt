# SPDX-License-Identifier: MIT
#
# The media provider of the platform (issue #1303): Media Foundation on Windows, none elsewhere yet.
# The capability table is pure and built everywhere, so every lane tests it.
#
# Media Foundation, Direct3D 11 and DXGI are loaded by name (mf_api.hpp), so an application that
# links this imports none of them and starts on a Windows without Media Foundation. `mfuuid` holds
# only the interface and format identifiers.
set(_tessera_mf_dir ${PROJECT_SOURCE_DIR}/src/platform/windows/media)
add_library(tessera_media_platform STATIC
    ${_tessera_mf_dir}/mf_capabilities.cpp)

if (WIN32)
    target_sources(tessera_media_platform PRIVATE
        ${_tessera_mf_dir}/decode_device.cpp
        ${_tessera_mf_dir}/decode_loop.cpp
        ${_tessera_mf_dir}/decode_loop_open.cpp
        ${_tessera_mf_dir}/mf_api.cpp
        ${_tessera_mf_dir}/mf_byte_stream.cpp
        ${_tessera_mf_dir}/mf_color.cpp
        ${_tessera_mf_dir}/mf_error.cpp
        ${_tessera_mf_dir}/mf_provider.cpp
        ${_tessera_mf_dir}/mf_reader.cpp
        ${_tessera_mf_dir}/mf_session.cpp
        ${_tessera_mf_dir}/plane_splitter.cpp
        ${_tessera_mf_dir}/shared_pictures.cpp)
    target_link_libraries(tessera_media_platform PUBLIC mfuuid ole32)

    # The shader that splits a picture into its planes, HLSL -> DXBC -> an embedded byte array.
    include(${PROJECT_SOURCE_DIR}/cmake/TesseraFxc.cmake)
    if (TESSERA_D3D11_FXC)
        set(_tessera_split ${CMAKE_CURRENT_BINARY_DIR}/generated/plane_split)
        file(MAKE_DIRECTORY ${CMAKE_CURRENT_BINARY_DIR}/generated)
        add_custom_command(OUTPUT ${_tessera_split}_dxbc.inc
            COMMAND ${TESSERA_D3D11_FXC} -nologo -T cs_5_0 -E main -Fo ${_tessera_split}.dxbc
                    ${_tessera_mf_dir}/plane_split.hlsl
            COMMAND ${CMAKE_COMMAND} -DBIN_SOURCE=${_tessera_split}.dxbc
                    -DBIN_OUTPUT=${_tessera_split}_dxbc.inc -DBIN_SYMBOL=kPlaneSplit
                    -P ${TESSERA_EMBED_BYTES_SCRIPT}
            DEPENDS ${_tessera_mf_dir}/plane_split.hlsl
            COMMENT "fxc plane_split -> DXBC (shader model 5.0)"
            VERBATIM)
        target_sources(tessera_media_platform PRIVATE ${_tessera_split}_dxbc.inc)
        target_include_directories(tessera_media_platform PRIVATE
            ${CMAKE_CURRENT_BINARY_DIR}/generated)
        target_compile_definitions(tessera_media_platform PRIVATE TESSERA_HAS_PLANE_SPLIT=1)
    else ()
        message(WARNING "No fxc.exe found: video will not play in a Vulkan window on NVIDIA and "
            "Intel GPUs (set -DTESSERA_D3D11_FXC=)")
    endif ()
else ()
    target_sources(tessera_media_platform PRIVATE platform_media_none.cpp)
endif ()

target_include_directories(tessera_media_platform PUBLIC
    ${PROJECT_SOURCE_DIR}/include)

target_compile_features(tessera_media_platform PUBLIC cxx_std_23)

target_link_libraries(tessera_media_platform
    PUBLIC tessera_media tessera_hal_audio)
