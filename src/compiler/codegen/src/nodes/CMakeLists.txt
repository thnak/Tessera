# SPDX-License-Identifier: MIT

# Emission of one IR node into build(): element kinds, attributes, behaviors, overlays, stages,
# flow figures, markdown, media, composition, slots and Suspense.
#
# Layering: an area includes and links only the areas listed before it in scripts/check_codegen_layering.py
# (AREAS); see docs/architecture/codegen-areas.md.

add_library(tessera_codegen_nodes STATIC
    emit_composition.cpp
    emit_flow_figure.cpp
    emit_flow_figure_emit.cpp
    emit_item_captures.cpp
    emit_markdown.cpp
    emit_media.cpp
    emit_node.cpp
    emit_node_attributes.cpp
    emit_node_behavior.cpp
    emit_node_support.cpp
    emit_overlay.cpp
    emit_slot_list.cpp
    emit_stage.cpp
    emit_suspense.cpp
    emit_template.cpp)

target_include_directories(tessera_codegen_nodes
    PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/..)
target_compile_features(tessera_codegen_nodes PUBLIC cxx_std_23)
target_link_libraries(tessera_codegen_nodes PUBLIC
    tessera_codegen_forms
    tessera_codegen_media
    tessera_codegen_props)
