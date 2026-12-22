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
        ${_tessera_mf_dir}/shared_pictures.cpp)
    target_link_libraries(tessera_media_platform PUBLIC mfuuid ole32)
else ()
    target_sources(tessera_media_platform PRIVATE platform_media_none.cpp)
endif ()

target_include_directories(tessera_media_platform PUBLIC
    ${PROJECT_SOURCE_DIR}/include)

target_compile_features(tessera_media_platform PUBLIC cxx_std_23)

target_link_libraries(tessera_media_platform
    PUBLIC tessera_media tessera_hal_audio)
