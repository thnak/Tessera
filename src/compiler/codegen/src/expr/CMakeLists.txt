# SPDX-License-Identifier: MIT

# IR expression to C++ expression: the expression switch and its operand, call, message, list, map
# and initializer pieces, value typing and the expression hoister.
#
# Layering: an area includes and links only the areas listed before it in scripts/check_codegen_layering.py
# (AREAS); see docs/architecture/codegen-areas.md.

add_library(tessera_codegen_expr STATIC
    emit_expr.cpp
    emit_expr_calls.cpp
    emit_expr_operand.cpp
    emit_present.cpp
    emit_expr_tail.cpp
    emit_initializer.cpp
    emit_list_concat.cpp
    emit_list_sort.cpp
    emit_map_ops.cpp
    emit_message.cpp
    emit_mixed_concat.cpp
    expr_hoist.cpp
    text_type_declared.cpp
    value_expr_type.cpp
    value_ops.cpp)

target_include_directories(tessera_codegen_expr
    PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/..)
target_compile_features(tessera_codegen_expr PUBLIC cxx_std_23)
target_link_libraries(tessera_codegen_expr PUBLIC
    tessera_codegen_core)
