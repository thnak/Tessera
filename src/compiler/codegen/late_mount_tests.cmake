# SPDX-License-Identifier: MIT

# A component tree mounted late (route, conditional, slot content, list item) keeps the values it
# hands to its grandchildren: the TSX fixture is compiled through the real front end at build time
# and the runtime test mounts it over a real router service.
add_executable(codegen_late_mount_emit ${PROJECT_SOURCE_DIR}/tests/unit/codegen_late_mount_emit.cpp)
target_link_libraries(codegen_late_mount_emit PRIVATE
    tessera_codegen tessera_lowering tessera_jsx_frontend tessera_react_rules
    tessera_ir tessera_services_types)
set(_tessera_late_mount_dir ${CMAKE_CURRENT_BINARY_DIR}/codegen_late_mount)
set(_tessera_late_mount_tsx ${PROJECT_SOURCE_DIR}/tests/unit/codegen_base/late_mount/App.tsx)
set(_tessera_late_mount_headers)
foreach(_component Leaf Mid Deep Page Late Nest Box Routed Fixed Branches Rows PageRows)
    list(APPEND _tessera_late_mount_headers ${_tessera_late_mount_dir}/${_component}.g.hpp)
endforeach()
add_custom_command(
    OUTPUT ${_tessera_late_mount_headers}
    COMMAND ${CMAKE_COMMAND} -E make_directory ${_tessera_late_mount_dir}
    COMMAND codegen_late_mount_emit ${_tessera_late_mount_tsx} ${_tessera_late_mount_dir}
    DEPENDS codegen_late_mount_emit ${_tessera_late_mount_tsx}
    VERBATIM)
tessera_add_test_executable(codegen_late_mount_runtime_tests
    TEST codegen_late_mount_runtime
    SOURCES ${PROJECT_SOURCE_DIR}/tests/unit/codegen_late_mount_runtime_tests.cpp
            ${_tessera_late_mount_headers}
    LIBS tessera_scene tessera_virtual tessera_appfw_core tessera_appfw_navigation
    INCLUDES ${_tessera_late_mount_dir} ${PROJECT_SOURCE_DIR}/tests/unit/codegen_base/late_mount
    FEATURES cxx_std_23)
