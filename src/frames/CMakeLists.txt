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
    convert_plan.cpp
    frame_converter.cpp
    streaming_uploader.cpp
    texture_sink.cpp)
target_link_libraries(tessera_frames_upload PUBLIC tessera_frames tessera_rhi tessera_frame_graph)

# The conversion kernel (issue #1836), compiled to SPIR-V at build time. Without glslc, and on the
# web where no backend takes SPIR-V, the capability query answers NoKernel.
if (NOT EMSCRIPTEN)
    find_program(TESSERA_FRAMES_GLSLC NAMES glslc HINTS "$ENV{VULKAN_SDK}/Bin" "$ENV{VULKAN_SDK}/bin")
endif()
if (TESSERA_FRAMES_GLSLC)
    set(frame_convert_header ${CMAKE_CURRENT_BINARY_DIR}/generated/frame_convert_comp_spv.h)
    add_custom_command(
        OUTPUT ${frame_convert_header}
        COMMAND ${CMAKE_COMMAND} -E make_directory ${CMAKE_CURRENT_BINARY_DIR}/generated
        COMMAND ${TESSERA_FRAMES_GLSLC} -mfmt=c --target-env=vulkan1.3
                ${CMAKE_CURRENT_SOURCE_DIR}/shaders/frame_convert.comp -o ${frame_convert_header}
        DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/shaders/frame_convert.comp
        COMMENT "glslc frame_convert.comp"
        VERBATIM)
    target_sources(tessera_frames_upload PRIVATE ${frame_convert_header})
    target_include_directories(tessera_frames_upload PRIVATE ${CMAKE_CURRENT_BINARY_DIR}/generated)
    target_compile_definitions(tessera_frames_upload PRIVATE TESSERA_FRAMES_HAS_KERNEL)
endif()
