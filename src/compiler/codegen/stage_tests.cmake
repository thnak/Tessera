# SPDX-License-Identifier: MIT

# ADR-126 slice 1: the compiled-versus-evaluated differential test of the `<Stage>` element.
# `codegen_stage_emit` compiles the shared TSX sample (tests/unit/stage_ir_sample.hpp) through the real
# front end, writes the generated header (the compiled side) and, from the same IR, builds and steps the
# scene through the evaluator hookup (the evaluated side, evaluated.txt). The runtime test compiles the
# header, runs it and compares its scene dumps with evaluated.txt.
add_executable(codegen_stage_emit
    ${PROJECT_SOURCE_DIR}/tests/unit/codegen_stage_emit.cpp)
target_link_libraries(codegen_stage_emit PRIVATE
    tessera_codegen tessera_lowering tessera_jsx_frontend tessera_react_rules tessera_ir
    tessera_ir_eval tessera_stage_eval tessera_stage)
set(_tessera_stage_dir ${CMAKE_CURRENT_BINARY_DIR}/codegen_stage)
add_custom_command(
    OUTPUT ${_tessera_stage_dir}/Turntable.g.hpp ${_tessera_stage_dir}/evaluated.txt
    COMMAND ${CMAKE_COMMAND} -E make_directory ${_tessera_stage_dir}
    COMMAND codegen_stage_emit ${_tessera_stage_dir}
    DEPENDS codegen_stage_emit
    VERBATIM)

add_test(NAME codegen_stage_golden
    COMMAND codegen_stage_emit ${_tessera_stage_dir}/check --check
        ${PROJECT_SOURCE_DIR}/tests/golden/codegen/stage)
file(MAKE_DIRECTORY ${_tessera_stage_dir}/check)

add_executable(codegen_stage_runtime_tests
    ${PROJECT_SOURCE_DIR}/tests/unit/codegen_stage_runtime_tests.cpp
    ${_tessera_stage_dir}/Turntable.g.hpp
    ${_tessera_stage_dir}/evaluated.txt)
target_include_directories(codegen_stage_runtime_tests PRIVATE
    ${_tessera_stage_dir}
    ${PROJECT_SOURCE_DIR}/tests/unit
    ${PROJECT_SOURCE_DIR}/tests/unit/codegen_stage)
target_compile_definitions(codegen_stage_runtime_tests PRIVATE
    TESSERA_STAGE_EVALUATED_FILE="${_tessera_stage_dir}/evaluated.txt")
target_link_libraries(codegen_stage_runtime_tests PRIVATE
    tessera_scene tessera_appfw_core tessera_stage)
target_compile_features(codegen_stage_runtime_tests PRIVATE cxx_std_23)
add_test(NAME codegen_stage_runtime COMMAND codegen_stage_runtime_tests)
