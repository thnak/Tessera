# SPDX-License-Identifier: MIT
#
# The media provider of the platform (issue #1303): Media Foundation on Windows, GStreamer on Linux,
# none elsewhere yet. The capability tables are pure and built everywhere, so every lane tests them.
#
# Media Foundation, Direct3D 11 and DXGI are loaded by name (mf_api.hpp), so an application that
# links this imports none of them and starts on a Windows without Media Foundation. `mfuuid` holds
# only the interface and format identifiers.
set(_tessera_mf_dir ${PROJECT_SOURCE_DIR}/src/platform/windows/media)
set(_tessera_gst_dir ${PROJECT_SOURCE_DIR}/src/platform/linux/media)
add_library(tessera_media_platform STATIC
    ${_tessera_mf_dir}/mf_capabilities.cpp
    ${_tessera_gst_dir}/gst_capabilities.cpp)

# GStreamer is LGPL: its headers give the types at build time and the libraries are loaded at run
# time, never linked (ADR-138 section 3, ADR-012). Without the headers there is no Linux provider.
option(TESSERA_ENABLE_GSTREAMER "Build the Linux GStreamer media provider when its headers exist" ON)
set(TESSERA_GSTREAMER_FOUND OFF)
if (TESSERA_ENABLE_GSTREAMER AND CMAKE_SYSTEM_NAME STREQUAL "Linux")
    find_package(PkgConfig QUIET)
    if (PkgConfig_FOUND)
        pkg_check_modules(TESSERA_GSTREAMER QUIET gstreamer-1.0 gstreamer-app-1.0)
    endif ()
endif ()
set_property(GLOBAL PROPERTY TESSERA_HAS_GSTREAMER "${TESSERA_GSTREAMER_FOUND}")
set_property(GLOBAL PROPERTY TESSERA_GSTREAMER_INCLUDES "${TESSERA_GSTREAMER_INCLUDE_DIRS}")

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
elseif (TESSERA_GSTREAMER_FOUND)
    target_sources(tessera_media_platform PRIVATE
        ${_tessera_gst_dir}/gst_api.cpp
        ${_tessera_gst_dir}/gst_decode_loop.cpp
        ${_tessera_gst_dir}/gst_decode_loop_open.cpp
        ${_tessera_gst_dir}/gst_network.cpp
        ${_tessera_gst_dir}/gst_pipeline.cpp
        ${_tessera_gst_dir}/gst_pipeline_build.cpp
        ${_tessera_gst_dir}/gst_provider.cpp
        ${_tessera_gst_dir}/gst_runtime.cpp
        ${_tessera_gst_dir}/gst_session.cpp)
    # Includes only: no GStreamer or GLib library is named to the linker.
    target_include_directories(tessera_media_platform SYSTEM PRIVATE ${TESSERA_GSTREAMER_INCLUDE_DIRS})
    target_link_libraries(tessera_media_platform PRIVATE ${CMAKE_DL_LIBS})
else ()
    target_sources(tessera_media_platform PRIVATE platform_media_none.cpp)
endif ()

target_include_directories(tessera_media_platform PUBLIC
    ${PROJECT_SOURCE_DIR}/include)

target_compile_features(tessera_media_platform PUBLIC cxx_std_23)

target_link_libraries(tessera_media_platform
    PUBLIC tessera_media tessera_hal_audio)
