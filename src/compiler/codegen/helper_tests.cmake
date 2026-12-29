# SPDX-License-Identifier: MIT

# ADR-128: pure project helpers end to end. `codegen_helpers_emit` compiles a component that
# imports `utils/format.ts` through the real front end; `codegen_helpers_runtime_tests` compiles the
# generated header and checks the values the inlined helpers compute.
add_executable(codegen_helpers_emit
    ${PROJECT_SOURCE_DIR}/tests/unit/codegen_helpers_emit.cpp)
target_link_libraries(codegen_helpers_emit PRIVATE
    tessera_codegen tessera_lowering tessera_jsx_frontend tessera_react_rules tessera_ir)
set(_tessera_helpers_dir ${CMAKE_CURRENT_BINARY_DIR}/codegen_helpers)
add_custom_command(
    OUTPUT ${_tessera_helpers_dir}/Report.g.hpp
    COMMAND ${CMAKE_COMMAND} -E make_directory ${_tessera_helpers_dir}
    COMMAND codegen_helpers_emit ${_tessera_helpers_dir}
    DEPENDS codegen_helpers_emit $<TARGET_FILE:codegen_helpers_emit>
    VERBATIM)
tessera_add_test_executable(codegen_helpers_runtime_tests
    TEST codegen_helpers_runtime
    SOURCES ${PROJECT_SOURCE_DIR}/tests/unit/codegen_helpers_runtime_tests.cpp
            ${_tessera_helpers_dir}/Report.g.hpp
    LIBS tessera_scene tessera_appfw_core
    INCLUDES ${_tessera_helpers_dir} ${PROJECT_SOURCE_DIR}/tests/unit/codegen_base/helpers
    FEATURES cxx_std_23)
