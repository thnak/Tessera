# SPDX-License-Identifier: MIT

# A list inside a list, end to end: the TSX fixture is compiled through the real front end at build
# time and the runtime test reorders, inserts and removes rows at both levels of the mounted page.
add_executable(codegen_nested_list_emit ${PROJECT_SOURCE_DIR}/tests/unit/codegen_nested_list_emit.cpp)
target_link_libraries(codegen_nested_list_emit PRIVATE
    tessera_codegen tessera_lowering tessera_jsx_frontend tessera_react_rules
    tessera_ir tessera_services_types)
set(_tessera_nested_list_dir ${CMAKE_CURRENT_BINARY_DIR}/codegen_nested_list)
set(_tessera_nested_list_tsx ${PROJECT_SOURCE_DIR}/tests/unit/codegen_base/nested_list/App.tsx)
set(_tessera_nested_list_headers)
foreach(_component App Board Counter Grid Rows Fading)
    list(APPEND _tessera_nested_list_headers ${_tessera_nested_list_dir}/${_component}.g.hpp)
endforeach()
add_custom_command(
    OUTPUT ${_tessera_nested_list_headers}
    COMMAND ${CMAKE_COMMAND} -E make_directory ${_tessera_nested_list_dir}
    COMMAND codegen_nested_list_emit ${_tessera_nested_list_tsx} ${_tessera_nested_list_dir}
    DEPENDS codegen_nested_list_emit ${_tessera_nested_list_tsx}
    VERBATIM)
tessera_add_test_executable(codegen_nested_list_runtime_tests
    TEST codegen_nested_list_runtime
    SOURCES ${PROJECT_SOURCE_DIR}/tests/unit/codegen_nested_list_runtime_tests.cpp
            ${_tessera_nested_list_headers}
    LIBS tessera_scene tessera_virtual tessera_appfw_core
    INCLUDES ${_tessera_nested_list_dir} ${PROJECT_SOURCE_DIR}/tests/unit/codegen_base/nested_list
    FEATURES cxx_std_23)

tessera_add_test_executable(codegen_nested_list_diagnostics_tests
    TEST codegen_nested_list_diagnostics
    SOURCES ${PROJECT_SOURCE_DIR}/tests/unit/codegen_nested_list_diagnostics_tests.cpp
    LIBS tessera_codegen tessera_lowering tessera_jsx_frontend tessera_react_rules tessera_ir
         tessera_services_types
    FEATURES cxx_std_23)
