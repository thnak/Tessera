# SPDX-License-Identifier: MIT

# Generated '<CustomElement>' mounting, prop bags and event/input sink dispatch.
#
# Layering: an area includes and links only the areas listed before it in scripts/check_codegen_layering.py
# (AREAS); see docs/architecture/codegen-areas.md.

add_library(tessera_codegen_elements STATIC
    emit_custom_elements.cpp
    emit_custom_elements_declarations.cpp
    emit_custom_elements_dispatch.cpp
    emit_custom_elements_dynamic.cpp
    emit_custom_elements_helpers.cpp
    emit_custom_elements_items.cpp
    emit_custom_elements_source.cpp)

target_include_directories(tessera_codegen_elements
    PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/..)
target_compile_features(tessera_codegen_elements PUBLIC cxx_std_23)
target_link_libraries(tessera_codegen_elements PUBLIC
    tessera_codegen_events)
