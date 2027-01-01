# SPDX-License-Identifier: MIT

# ADR-103: an object literal (or an array of them) as a prop of a component reference, end to end.
# `codegen_record_prop_emit` compiles a two-file TSX project through the real front end and writes
# the generated headers at build time; `codegen_record_prop_runtime_tests` compiles them, builds the
# page and checks the values the child sees. A pure emit test (golden text of the guard forms) is
# `codegen_record_prop_tests`, which builds its module by hand.
add_executable(codegen_record_prop_emit
    ${PROJECT_SOURCE_DIR}/tests/unit/codegen_record_prop_emit.cpp)
target_link_libraries(codegen_record_prop_emit PRIVATE
    tessera_codegen tessera_lowering tessera_jsx_frontend tessera_react_rules tessera_ir)
set(_tessera_record_prop_dir ${CMAKE_CURRENT_BINARY_DIR}/codegen_record_prop)
add_custom_command(
    OUTPUT ${_tessera_record_prop_dir}/Dash.g.hpp
    COMMAND ${CMAKE_COMMAND} -E make_directory ${_tessera_record_prop_dir}
    COMMAND codegen_record_prop_emit ${_tessera_record_prop_dir}
    DEPENDS codegen_record_prop_emit
    VERBATIM)
add_custom_target(codegen_record_prop_headers DEPENDS ${_tessera_record_prop_dir}/Dash.g.hpp)

add_test(NAME codegen_record_prop_golden
    COMMAND codegen_record_prop_emit ${_tessera_record_prop_dir}/check --check
        ${PROJECT_SOURCE_DIR}/tests/golden/codegen/record_prop)
file(MAKE_DIRECTORY ${_tessera_record_prop_dir}/check)

# The first consumer: the real packages/tessera-ui/Chart.tsx with a typed `options` record prop.
add_executable(codegen_chart_record_emit
    ${PROJECT_SOURCE_DIR}/tests/unit/codegen_chart_record_emit.cpp)
target_compile_definitions(codegen_chart_record_emit PRIVATE
    TESSERA_CHART_TSX="${PROJECT_SOURCE_DIR}/packages/tessera-ui/Chart.tsx")
target_link_libraries(codegen_chart_record_emit PRIVATE
    tessera_codegen tessera_lowering tessera_jsx_frontend tessera_react_rules tessera_ir)
set(_tessera_chart_record_dir ${CMAKE_CURRENT_BINARY_DIR}/codegen_chart_record)
add_custom_command(
    OUTPUT ${_tessera_chart_record_dir}/ChartRecordPage.g.hpp
    COMMAND ${CMAKE_COMMAND} -E make_directory ${_tessera_chart_record_dir}
    COMMAND codegen_chart_record_emit ${_tessera_chart_record_dir}
    DEPENDS codegen_chart_record_emit ${PROJECT_SOURCE_DIR}/packages/tessera-ui/Chart.tsx
    VERBATIM)
add_test(NAME codegen_chart_record_golden
    COMMAND codegen_chart_record_emit ${_tessera_chart_record_dir}/check --check
        ${PROJECT_SOURCE_DIR}/tests/golden/codegen/chart_record)
file(MAKE_DIRECTORY ${_tessera_chart_record_dir}/check)
add_executable(codegen_chart_record_runtime_tests
    ${PROJECT_SOURCE_DIR}/tests/unit/codegen_chart_record_runtime_tests.cpp
    ${_tessera_chart_record_dir}/ChartRecordPage.g.hpp)
target_include_directories(codegen_chart_record_runtime_tests PRIVATE
    ${_tessera_chart_record_dir}
    ${PROJECT_SOURCE_DIR}/tests/unit/codegen_chart_record)
target_link_libraries(codegen_chart_record_runtime_tests PRIVATE
    tessera_scene tessera_appfw_core tessera_chart)
target_compile_features(codegen_chart_record_runtime_tests PRIVATE cxx_std_23)
add_test(NAME codegen_chart_record_runtime COMMAND codegen_chart_record_runtime_tests)

add_executable(codegen_record_prop_runtime_tests
    ${PROJECT_SOURCE_DIR}/tests/unit/codegen_record_prop_runtime_tests.cpp
    ${_tessera_record_prop_dir}/Dash.g.hpp)
target_include_directories(codegen_record_prop_runtime_tests PRIVATE
    ${_tessera_record_prop_dir}
    ${PROJECT_SOURCE_DIR}/tests/unit/codegen_record_prop)
# `tessera_virtual`: the mapped `BlockRow` child (issue #1701) makes Dash.g.hpp a windowed-list
# TU, which uses the virtual geometry (same precedent as codegen_list_callback_tests).
target_link_libraries(codegen_record_prop_runtime_tests PRIVATE
    tessera_scene tessera_appfw_core tessera_virtual)
target_compile_features(codegen_record_prop_runtime_tests PRIVATE cxx_std_23)
add_test(NAME codegen_record_prop_runtime COMMAND codegen_record_prop_runtime_tests)

# Issue #1533: reads of nullable values inside guards. `codegen_narrowing_emit` compiles the page at
# build time; the runtime test builds it and checks each form with the value present and absent.
add_executable(codegen_narrowing_emit
    ${PROJECT_SOURCE_DIR}/tests/unit/codegen_narrowing_emit.cpp)
target_link_libraries(codegen_narrowing_emit PRIVATE
    tessera_codegen tessera_lowering tessera_jsx_frontend tessera_react_rules tessera_ir)
set(_tessera_narrowing_dir ${CMAKE_CURRENT_BINARY_DIR}/codegen_narrowing)
add_custom_command(
    OUTPUT ${_tessera_narrowing_dir}/Live.g.hpp
    COMMAND ${CMAKE_COMMAND} -E make_directory ${_tessera_narrowing_dir}
    COMMAND codegen_narrowing_emit ${_tessera_narrowing_dir}
    DEPENDS codegen_narrowing_emit
    VERBATIM)
add_executable(codegen_narrowing_runtime_tests
    ${PROJECT_SOURCE_DIR}/tests/unit/codegen_narrowing_runtime_tests.cpp
    ${_tessera_narrowing_dir}/Live.g.hpp)
target_include_directories(codegen_narrowing_runtime_tests PRIVATE
    ${_tessera_narrowing_dir}
    ${PROJECT_SOURCE_DIR}/tests/unit/codegen_narrowing)
target_link_libraries(codegen_narrowing_runtime_tests PRIVATE
    tessera_scene tessera_appfw_core tessera_virtual)
target_compile_features(codegen_narrowing_runtime_tests PRIVATE cxx_std_23)
add_test(NAME codegen_narrowing_runtime COMMAND codegen_narrowing_runtime_tests)

# The map family's TSX records (ADR-117): the real Chart.tsx and the gallery's ChartMapsPage.tsx compiled
# at build time, built under TestApp, mapped with map_spec_from_records, hosted by real map surfaces on
# a null device and driven by the deterministic clock.
add_executable(codegen_chart_map_emit
    ${PROJECT_SOURCE_DIR}/tests/unit/codegen_chart_map_emit.cpp)
target_compile_definitions(codegen_chart_map_emit PRIVATE
    TESSERA_CHART_TSX="${PROJECT_SOURCE_DIR}/packages/tessera-ui/Chart.tsx"
    TESSERA_MAP_PAGE_TSX="${PROJECT_SOURCE_DIR}/samples/gallery/ChartMapsPage.tsx")
target_link_libraries(codegen_chart_map_emit PRIVATE
    tessera_codegen tessera_lowering tessera_jsx_frontend tessera_react_rules tessera_ir)
set(_tessera_chart_map_dir ${CMAKE_CURRENT_BINARY_DIR}/codegen_chart_map)
add_custom_command(
    OUTPUT ${_tessera_chart_map_dir}/ChartMapsPage.g.hpp
    COMMAND ${CMAKE_COMMAND} -E make_directory ${_tessera_chart_map_dir}
    COMMAND codegen_chart_map_emit ${_tessera_chart_map_dir}
    DEPENDS codegen_chart_map_emit ${PROJECT_SOURCE_DIR}/packages/tessera-ui/Chart.tsx
            ${PROJECT_SOURCE_DIR}/samples/gallery/ChartMapsPage.tsx
    VERBATIM)
add_executable(codegen_chart_map_runtime_tests
    ${PROJECT_SOURCE_DIR}/tests/unit/codegen_chart_map_runtime_tests.cpp
    ${_tessera_chart_map_dir}/ChartMapsPage.g.hpp)
target_include_directories(codegen_chart_map_runtime_tests PRIVATE
    ${_tessera_chart_map_dir}
    ${PROJECT_SOURCE_DIR}/tests/unit/codegen_chart_map)
target_link_libraries(codegen_chart_map_runtime_tests PRIVATE
    tessera_scene tessera_appfw_core tessera_chart tessera_chart_host tessera_rhi_null
    tessera_testing)
target_compile_features(codegen_chart_map_runtime_tests PRIVATE cxx_std_23)
add_test(NAME codegen_chart_map_runtime COMMAND codegen_chart_map_runtime_tests)

# The Map frame with its surface host: the real Map.tsx compiled at build time, mounted under
# TestApp and filled by MapSurfaceHost over app-supplied land rings.
add_executable(codegen_map_emit
    ${PROJECT_SOURCE_DIR}/tests/unit/codegen_map_emit.cpp)
target_compile_definitions(codegen_map_emit PRIVATE
    TESSERA_MAP_TSX="${PROJECT_SOURCE_DIR}/packages/tessera-ui/Map.tsx"
    TESSERA_MAP_PAGE_TSX="${PROJECT_SOURCE_DIR}/tests/unit/codegen_map/MapPage.tsx")
target_link_libraries(codegen_map_emit PRIVATE
    tessera_codegen tessera_lowering tessera_jsx_frontend tessera_react_rules tessera_ir)
set(_tessera_map_dir ${CMAKE_CURRENT_BINARY_DIR}/codegen_map)
add_custom_command(
    OUTPUT ${_tessera_map_dir}/MapPage.g.hpp
    COMMAND ${CMAKE_COMMAND} -E make_directory ${_tessera_map_dir}
    COMMAND codegen_map_emit ${_tessera_map_dir}
    DEPENDS codegen_map_emit ${PROJECT_SOURCE_DIR}/packages/tessera-ui/Map.tsx
            ${PROJECT_SOURCE_DIR}/tests/unit/codegen_map/MapPage.tsx
    VERBATIM)
add_executable(codegen_map_runtime_tests
    ${PROJECT_SOURCE_DIR}/tests/unit/codegen_map_runtime_tests.cpp
    ${_tessera_map_dir}/MapPage.g.hpp)
target_include_directories(codegen_map_runtime_tests PRIVATE
    ${_tessera_map_dir}
    ${PROJECT_SOURCE_DIR}/tests/unit/codegen_map)
target_link_libraries(codegen_map_runtime_tests PRIVATE
    tessera_scene tessera_appfw_core tessera_map_host tessera_rhi_null tessera_testing)
target_compile_definitions(codegen_map_runtime_tests PRIVATE
    TESSERA_MAP_CSS="${PROJECT_SOURCE_DIR}/packages/tessera-ui/map.css")
target_compile_features(codegen_map_runtime_tests PRIVATE cxx_std_23)
add_test(NAME codegen_map_runtime COMMAND codegen_map_runtime_tests)

# The Sankey records and the SankeyChart frame (issue #1614): the real Chart.tsx and SankeyChart.tsx
# compiled at build time, built under TestApp, mapped with sankey_spec_from_records and hosted by real
# Sankey surfaces on a null device.
add_executable(codegen_chart_sankey_emit
    ${PROJECT_SOURCE_DIR}/tests/unit/codegen_chart_sankey_emit.cpp)
target_compile_definitions(codegen_chart_sankey_emit PRIVATE
    TESSERA_CHART_TSX="${PROJECT_SOURCE_DIR}/packages/tessera-ui/Chart.tsx"
    TESSERA_SANKEY_TSX="${PROJECT_SOURCE_DIR}/packages/tessera-ui/SankeyChart.tsx")
target_link_libraries(codegen_chart_sankey_emit PRIVATE
    tessera_codegen tessera_lowering tessera_jsx_frontend tessera_react_rules tessera_ir)
set(_tessera_chart_sankey_dir ${CMAKE_CURRENT_BINARY_DIR}/codegen_chart_sankey)
add_custom_command(
    OUTPUT ${_tessera_chart_sankey_dir}/ChartSankeyPage.g.hpp
    COMMAND ${CMAKE_COMMAND} -E make_directory ${_tessera_chart_sankey_dir}
    COMMAND codegen_chart_sankey_emit ${_tessera_chart_sankey_dir}
    DEPENDS codegen_chart_sankey_emit ${PROJECT_SOURCE_DIR}/packages/tessera-ui/Chart.tsx
            ${PROJECT_SOURCE_DIR}/packages/tessera-ui/SankeyChart.tsx
    VERBATIM)
add_executable(codegen_chart_sankey_runtime_tests
    ${PROJECT_SOURCE_DIR}/tests/unit/codegen_chart_sankey_runtime_tests.cpp
    ${_tessera_chart_sankey_dir}/ChartSankeyPage.g.hpp)
target_include_directories(codegen_chart_sankey_runtime_tests PRIVATE
    ${_tessera_chart_sankey_dir}
    ${PROJECT_SOURCE_DIR}/tests/unit/codegen_chart_sankey)
target_link_libraries(codegen_chart_sankey_runtime_tests PRIVATE
    tessera_scene tessera_appfw_core tessera_chart tessera_chart_host tessera_rhi_null
    tessera_testing)
target_compile_features(codegen_chart_sankey_runtime_tests PRIVATE cxx_std_23)
add_test(NAME codegen_chart_sankey_runtime COMMAND codegen_chart_sankey_runtime_tests)
