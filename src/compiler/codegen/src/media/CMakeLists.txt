# SPDX-License-Identifier: MIT

# Images, vector paths, gradients, strokes and canvases.
#
# Layering: an area includes and links only the areas listed before it in scripts/check_codegen_layering.py
# (AREAS); see docs/architecture/codegen-areas.md.

add_library(tessera_codegen_media STATIC
    emit_canvas.cpp
    emit_image.cpp
    emit_image_asset.cpp
    emit_image_load.cpp
    emit_image_remote.cpp
    emit_vector.cpp
    emit_vector_gradient.cpp
    emit_vector_stroke.cpp
    emit_vector_hint.cpp)

target_include_directories(tessera_codegen_media
    PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/..)
target_compile_features(tessera_codegen_media PUBLIC cxx_std_23)
target_link_libraries(tessera_codegen_media PUBLIC
    tessera_codegen_events)