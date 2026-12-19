# SPDX-License-Identifier: MIT

# Which cells and props each binding reads (the dependency masks) and the dirty-bit naming built
# on them.
#
# Layering: an area includes and links only the areas listed before it in scripts/check_codegen_layering.py
# (AREAS); see docs/architecture/codegen-areas.md.

add_library(tessera_codegen_reads STATIC
    binding_reads.cpp
    binding_reads_expr.cpp
    binding_reads_list.cpp
    emit_dirty.cpp)

target_include_directories(tessera_codegen_reads
    PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/..)
target_compile_features(tessera_codegen_reads PUBLIC cxx_std_23)
target_link_libraries(tessera_codegen_reads PUBLIC
    tessera_codegen_expr)
