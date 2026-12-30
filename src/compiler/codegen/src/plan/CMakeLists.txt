# SPDX-License-Identifier: MIT

# The dynamic plan: the data model of a component's conditional, list, presence and virtual child
# sets, the walk that builds it, its queries and the collectors of dynamic text and element
# metadata; build-time name tables.
#
# Layering: an area includes and links only the areas listed before it in scripts/check_codegen_layering.py
# (AREAS); see docs/architecture/codegen-areas.md.

add_library(tessera_codegen_plan STATIC
    emit_aria_constants.cpp
    emit_dynamic_collect.cpp
    emit_dynamic_plan.cpp
    emit_dynamic_plan_query.cpp
    emit_dynamic_plan_template.cpp
    emit_dynamic_plan_util.cpp
    emit_focus_group.cpp
    emit_metadata.cpp
    emit_multi_root.cpp
    emit_nested.cpp
    emit_static_names.cpp
    emit_virtual_geometry.cpp
    media_sites.cpp)

target_include_directories(tessera_codegen_plan
    PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/..)
target_compile_features(tessera_codegen_plan PUBLIC cxx_std_23)
target_link_libraries(tessera_codegen_plan PUBLIC
    tessera_codegen_reads)
