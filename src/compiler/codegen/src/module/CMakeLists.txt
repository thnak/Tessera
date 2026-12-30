# SPDX-License-Identifier: MIT

# The module-level entry points: generate(), scaffold(), the types header, the stylesheet, theme
# and vector-asset embeds.
#
# Layering: an area includes and links only the areas listed before it in scripts/check_codegen_layering.py
# (AREAS); see docs/architecture/codegen-areas.md.

add_library(tessera_codegen_module STATIC
    check_identifiers.cpp
    codegen.cpp
    emit_stylesheet_embed.cpp
    emit_theme_embed.cpp
    emit_state_codecs.cpp
    emit_types_header.cpp
    emit_vector_assets.cpp
    scaffold.cpp)

target_include_directories(tessera_codegen_module
    PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/..)
target_compile_features(tessera_codegen_module PUBLIC cxx_std_23)
target_link_libraries(tessera_codegen_module PUBLIC
    tessera_codegen_component)
