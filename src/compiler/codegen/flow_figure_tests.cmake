# SPDX-License-Identifier: MIT

# ADR-134: the compiled half of the `<FlowFigure>` test. `codegen_flow_figure_emit` compiles a tiny
# TSX sample through the real front end and writes FlowDemo.g.hpp; the runtime test compiles that
# header and exercises the compiled figure. Slice 1 has no golden-directory check: the emitted text
# is already pinned by tests/unit/codegen_flow_figure_tests.cpp, so only the runtime test is
# registered here.
add_executable(codegen_flow_figure_emit
    ${PROJECT_SOURCE_DIR}/tests/unit/codegen_flow_figure_emit.cpp)
target_link_libraries(codegen_flow_figure_emit PRIVATE
    tessera_codegen tessera_lowering tessera_jsx_frontend tessera_react_rules tessera_ir)
set(_tessera_flow_figure_dir ${CMAKE_CURRENT_BINARY_DIR}/codegen_flow_figure)
add_custom_command(
    OUTPUT ${_tessera_flow_figure_dir}/FlowDemo.g.hpp
    COMMAND ${CMAKE_COMMAND} -E make_directory ${_tessera_flow_figure_dir}
    COMMAND codegen_flow_figure_emit ${_tessera_flow_figure_dir}
    DEPENDS codegen_flow_figure_emit
    VERBATIM)

add_executable(codegen_flow_figure_runtime_tests
    ${PROJECT_SOURCE_DIR}/tests/unit/codegen_flow_figure_runtime_tests.cpp
    ${_tessera_flow_figure_dir}/FlowDemo.g.hpp)
target_include_directories(codegen_flow_figure_runtime_tests PRIVATE
    ${_tessera_flow_figure_dir}
    ${PROJECT_SOURCE_DIR}/tests/unit
    ${PROJECT_SOURCE_DIR}/tests/unit/codegen_flow_figure)
target_link_libraries(codegen_flow_figure_runtime_tests PRIVATE
    tessera_scene
    tessera_appfw_core
    tessera_flow_figure_host
    tessera_frame
    tessera_runtime
    tessera_paint)
target_compile_features(codegen_flow_figure_runtime_tests PRIVATE cxx_std_23)
add_test(NAME codegen_flow_figure_runtime COMMAND codegen_flow_figure_runtime_tests)
