# SPDX-License-Identifier: MIT

# Shapes mapped from state inside an inline <svg>, end to end: the TSX fixture is compiled through
# the real front end at build time (the nested-list emit tool, which compiles any App.tsx) and the
# runtime test checks the vector draws.
set(_tessera_svg_map_dir ${CMAKE_CURRENT_BINARY_DIR}/codegen_svg_map)
set(_tessera_svg_map_tsx ${PROJECT_SOURCE_DIR}/tests/unit/codegen_base/svg_map/App.tsx)
add_custom_command(
    OUTPUT ${_tessera_svg_map_dir}/App.g.hpp
    COMMAND ${CMAKE_COMMAND} -E make_directory ${_tessera_svg_map_dir}
    COMMAND codegen_nested_list_emit ${_tessera_svg_map_tsx} ${_tessera_svg_map_dir}
    DEPENDS codegen_nested_list_emit ${_tessera_svg_map_tsx}
    VERBATIM)
tessera_add_test_executable(codegen_svg_map_runtime_tests
    TEST codegen_svg_map_runtime
    SOURCES ${PROJECT_SOURCE_DIR}/tests/unit/codegen_svg_map_runtime_tests.cpp
            ${_tessera_svg_map_dir}/App.g.hpp
    LIBS tessera_app tessera_scene
    INCLUDES ${_tessera_svg_map_dir} ${PROJECT_SOURCE_DIR}/tests/unit/codegen_base/svg_map
    FEATURES cxx_std_23)
