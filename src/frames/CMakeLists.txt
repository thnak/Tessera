# SPDX-License-Identifier: MIT
#
# Frame handles and sources (docs/design/frame-handles.md, ADR-102; issue #1837). Two targets so a
# service that only produces frames links no RHI.

add_library(tessera_frames STATIC
    frame_source.cpp
    image.cpp
    image_store.cpp)
target_include_directories(tessera_frames PUBLIC ${PROJECT_SOURCE_DIR}/include)
target_compile_features(tessera_frames PUBLIC cxx_std_23)

add_library(tessera_frames_upload STATIC
    streaming_uploader.cpp
    texture_sink.cpp)
target_link_libraries(tessera_frames_upload PUBLIC tessera_frames tessera_rhi)
