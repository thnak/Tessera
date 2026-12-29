# SPDX-License-Identifier: MIT

# Component instances and their props: prop application, record props, provider push and forwarded
# context.
#
# Layering: an area includes and links only the areas listed before it in scripts/check_codegen_layering.py
# (AREAS); see docs/architecture/codegen-areas.md.

add_library(tessera_codegen_props STATIC
    emit_callback_binding.cpp
    emit_collect_instances.cpp
    emit_composition_graph.cpp
    emit_constant_props.cpp
    emit_forwarded_context.cpp
    emit_item_context.cpp
    emit_item_props.cpp
    emit_props.cpp
    emit_provider_push.cpp
    emit_record_props.cpp
    emit_slot_hookup.cpp
    emit_slots.cpp)

target_include_directories(tessera_codegen_props
    PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/..)
target_compile_features(tessera_codegen_props PUBLIC cxx_std_23)
target_link_libraries(tessera_codegen_props PUBLIC
    tessera_codegen_hooks)
