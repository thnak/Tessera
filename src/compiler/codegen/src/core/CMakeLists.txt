# SPDX-License-Identifier: MIT

# The shared vocabulary of every emitter: the C++ writer, type and name spelling, literals, the
# '#line' map, the IR lookups and the small predicates the areas above all ask. Depends on the IR
# only.
#
# Layering: an area includes and links only the areas listed before it in scripts/check_codegen_layering.py
# (AREAS); see docs/architecture/codegen-areas.md.

add_library(tessera_codegen_core STATIC
    emit_common.cpp
    emit_expr_names.cpp
    emit_line_map.cpp
    emit_list_ops.cpp
    emit_locator_ids.cpp
    emit_prop_values.cpp
    emit_record_hash.cpp
    emit_writer.cpp)

target_include_directories(tessera_codegen_core
    PUBLIC $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/../../include>
    PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/..)
target_compile_features(tessera_codegen_core PUBLIC cxx_std_23)
target_link_libraries(tessera_codegen_core PUBLIC tessera_ir)
