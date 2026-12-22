# SPDX-License-Identifier: MIT

# One component: the generated header and source, the base reshaping, lifecycle and snapshot.
#
# Layering: an area includes and links only the areas listed before it in scripts/check_codegen_layering.py
# (AREAS); see docs/architecture/codegen-areas.md.

add_library(tessera_codegen_component STATIC
    base_parts.cpp
    emit_base.cpp
    emit_base_accessors.cpp
    emit_component.cpp
    emit_core.cpp
    emit_effect_deps.cpp
    emit_header.cpp
    emit_header_members.cpp
    emit_lifecycle.cpp
    emit_snapshot.cpp
    emit_source.cpp)

target_include_directories(tessera_codegen_component
    PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/..)
target_compile_features(tessera_codegen_component PUBLIC cxx_std_23)
target_link_libraries(tessera_codegen_component PUBLIC
    tessera_codegen_children)
