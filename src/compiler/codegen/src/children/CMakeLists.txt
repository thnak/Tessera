# SPDX-License-Identifier: MIT

# The dynamic child sets of a node and the generated apply_state(): conditionals, lists, presence,
# virtual and windowed lists, per-item content.
#
# Layering: an area includes and links only the areas listed before it in scripts/check_codegen_layering.py
# (AREAS); see docs/architecture/codegen-areas.md.

add_library(tessera_codegen_children STATIC
    emit_conditional.cpp
    emit_dynamic_header.cpp
    emit_dynamic_helpers.cpp
    emit_item_content.cpp
    emit_lazy_branches.cpp
    emit_list.cpp
    emit_presence.cpp
    emit_presence_conditional.cpp
    emit_presence_list.cpp
    emit_presence_list_tick.cpp
    emit_virtual.cpp
    emit_virtual_anchor.cpp
    emit_virtual_scroll.cpp
    emit_window.cpp
    interpolation.cpp
    interpolation_format.cpp)

target_include_directories(tessera_codegen_children
    PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/..)
target_compile_features(tessera_codegen_children PUBLIC cxx_std_23)
target_link_libraries(tessera_codegen_children PUBLIC
    tessera_codegen_nodes)
