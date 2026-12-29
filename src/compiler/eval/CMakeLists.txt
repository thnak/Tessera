# SPDX-License-Identifier: MIT

# Evaluator for IR expressions and action lists (docs/specs/ir-v1.md sections 4.1 and 4.2). It is
# the reference for what generated C++ must compute, so it links only the IR and nothing else from
# the project: no parser, no UI, no renderer.
add_library(tessera_ir_eval STATIC
    src/builtins.cpp
    src/builtins_map.cpp
    src/builtins_numeric.cpp
    src/builtins_ui.cpp
    src/evaluator.cpp
    src/evaluator_budget.cpp
    src/evaluator_flow.cpp
    src/evaluator_function.cpp
    src/evaluator_dynamic.cpp
    src/evaluator_list.cpp
    src/evaluator_message.cpp
    src/evaluator_meter.cpp
    src/evaluator_service.cpp
    src/evaluator_template.cpp
    src/evaluator_stdlib.cpp
    src/evaluator_stdlib_intl.cpp
    src/evaluator_stdlib_sequence.cpp
    src/evaluator_stdlib_collections.cpp
    src/number_text.cpp
    src/operators.cpp
    src/payload_use.cpp
    src/pending.cpp
    src/stdlib_array.cpp
    src/stdlib_date.cpp
    src/stdlib_dispatch.cpp
    src/stdlib_json.cpp
    src/stdlib_json_write.cpp
    src/stdlib_math.cpp
    src/stdlib_number.cpp
    src/stdlib_object.cpp
    src/stdlib_string.cpp
    src/task_runner.cpp
    src/value.cpp)

target_include_directories(tessera_ir_eval
    PUBLIC
        $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
        # ADR-067 spike #661: the pending-UI model (`tessera/ui/pending/`) is header-only and
        # shared with generated C++, so the evaluator includes it from the project include root
        # rather than growing a link edge to the scene.
        $<BUILD_INTERFACE:${PROJECT_SOURCE_DIR}/include>
    PRIVATE
        ${CMAKE_CURRENT_SOURCE_DIR}/src)

target_compile_features(tessera_ir_eval PUBLIC cxx_std_23)

target_link_libraries(tessera_ir_eval PUBLIC tessera_ir PRIVATE tessera_qr)
