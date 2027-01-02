# SPDX-License-Identifier: MIT

# The codegen gaps of the Voyage port (V-50, V-53) end to end: `codegen_voyage_gaps_emit` compiles a
# component through the real front end; the runtime test compiles the generated header and checks
# the `Math` values and the `tabIndex` it applies.
add_executable(codegen_voyage_gaps_emit
    ${PROJECT_SOURCE_DIR}/tests/unit/codegen_voyage_gaps_emit.cpp)
target_link_libraries(codegen_voyage_gaps_emit PRIVATE
    tessera_codegen tessera_lowering tessera_jsx_frontend tessera_react_rules tessera_ir)
set(_tessera_voyage_gaps_dir ${CMAKE_CURRENT_BINARY_DIR}/codegen_voyage_gaps)
add_custom_command(
    OUTPUT ${_tessera_voyage_gaps_dir}/Gaps.g.hpp
    COMMAND ${CMAKE_COMMAND} -E make_directory ${_tessera_voyage_gaps_dir}
    COMMAND codegen_voyage_gaps_emit ${_tessera_voyage_gaps_dir}
    DEPENDS codegen_voyage_gaps_emit $<TARGET_FILE:codegen_voyage_gaps_emit>
    VERBATIM)
tessera_add_test_executable(codegen_voyage_gaps_runtime_tests
    TEST codegen_voyage_gaps_runtime
    SOURCES ${PROJECT_SOURCE_DIR}/tests/unit/codegen_voyage_gaps_runtime_tests.cpp
            ${_tessera_voyage_gaps_dir}/Gaps.g.hpp
    LIBS tessera_scene tessera_virtual tessera_appfw_core
    INCLUDES ${_tessera_voyage_gaps_dir} ${PROJECT_SOURCE_DIR}/tests/unit/codegen_base/voyage_gaps
    FEATURES cxx_std_23)
