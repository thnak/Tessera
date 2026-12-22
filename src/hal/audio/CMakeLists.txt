# SPDX-License-Identifier: MIT
#
# The audio output seam (issue #1303). This target carries the deterministic device, the buffer and
# clock every device stream shares, and `create_audio_output()`: WASAPI on Windows, none elsewhere.
add_library(tessera_hal_audio STATIC
    audio_stream_queue.cpp
    manual_audio_output.cpp)

if (WIN32)
    target_sources(tessera_hal_audio PRIVATE
        ${PROJECT_SOURCE_DIR}/src/platform/windows/audio/wasapi_audio_output.cpp
        ${PROJECT_SOURCE_DIR}/src/platform/windows/audio/wasapi_client.cpp
        ${PROJECT_SOURCE_DIR}/src/platform/windows/audio/wasapi_stream.cpp)
    # COM only: the audio API has no import library of its own.
    target_link_libraries(tessera_hal_audio PUBLIC ole32)
else ()
    target_sources(tessera_hal_audio PRIVATE platform_audio_output_none.cpp)
endif ()

target_include_directories(tessera_hal_audio PUBLIC
    ${PROJECT_SOURCE_DIR}/include)

target_compile_features(tessera_hal_audio PUBLIC cxx_std_23)
